#include "ClientApp.h"
#include "Core/App.h"
#include "Core/Focus.h"
#include "ScreenCapture.h"
#include "VideoEncoder.h"
#include "View/Button.h"
#include "View/TextView.h"
#include <random>

using namespace rdproto;
using namespace std::chrono_literals;

namespace {
std::string formatCode(std::string code) {
    if (code.size() == 6) code.insert(3, " ");
    return code;
}

bool shareDesktop(std::stop_token stop, NetClient& net) {
    ScreenCapture screen;
    VideoEncoder encoder;
    if (!screen.init()) return false;
    std::vector<uint8_t> pixels;
    std::vector<std::vector<uint8_t>> packets;
    int64_t pts = 0;
    while (!stop.stop_requested() && net.connected()) {
        auto deadline = std::chrono::steady_clock::now() + 33ms;
        int w = 0, h = 0;
        if (!screen.captureBGRA(pixels, w, h)) {
            if (!screen.width()) return false;
            continue;
        }
        if ((encoder.width() != w || encoder.height() != h) && !encoder.init(w, h)) return false;
        packets.clear();
        if (!encoder.encodeBGRA(pixels.data(), pts, packets)) return false;
        for (auto& packet : packets) {
            if (stop.stop_requested()) return true;
            packet.insert(packet.begin(), sizeof(pts), 0);
            memcpy(packet.data(), &pts, sizeof(pts));
            if (!net.send(S2C_VIDEO, packet)) return false;
        }
        ++pts;
        std::this_thread::sleep_until(deadline);
    }
    return true;
}
}

void ClientApp::start(std::string server, int serverPort, std::string code, std::string pass) {
    host = std::move(server);
    port = serverPort;
    target = std::move(code);
    targetPass = std::move(pass);
    std::random_device random;
    myPass = std::to_string(std::uniform_int_distribution<int>(10000000, 99999999)(random));
    auto self = pinRef(this);
    win->showFps = false;
    win->setTitle("RemoteDeskClient");
    win->setSize(980, 610);
    win->moveToCenter();
    win->setRootView(root.get());
    win->onClosed = CLOSURE([self](Window*) { self->shutdown(); });
    timer = mkTimerInterval(CLOSURE([self] { self->tick(); }), 10);
    connectServer();
    win->show();
}

void ClientApp::connectServer() {
    if (state != State::offline) return;
    state = State::connecting;
    status = "正在连接服务器…";
    connecting = std::async(std::launch::async, [this] { return net.connectTo(host, port); });
    render();
}

void ClientApp::requestConnect() {
    if (state != State::idle) return;
    target = etCode->value;
    std::erase(target, ' ');
    if (target.size() != 6 || target.find_first_not_of("0123456789") != std::string::npos) {
        status = "请输入 6 位设备代码";
    } else if (etPass->value.empty() || etPass->value.size() > 256) {
        status = "请输入对方的临时密码";
    } else {
        auto data = credentials(target, etPass->value);
        net.send(C2S_CONNECT, data.data(), uint32_t(data.size()));
        state = State::pending;
        status = "正在连接 " + formatCode(target) + "…";
    }
    render();
}

void ClientApp::stopSession(std::string message, bool notify) {
    if (capture.joinable()) {
        capture.request_stop();
        capture.join();
    }
    inject.releaseAll();
    if (video) video->stopStream();
    video.reset();
    if (notify) net.send(C2S_DISCONNECT, nullptr, 0);
    state = net.connected() ? State::idle : State::offline;
    if (state == State::offline) myCode.clear();
    status = std::move(message);
    render();
}

void ClientApp::shutdown() {
    if (timer) timer->cancel();
    timer.reset();
    if (connecting.valid()) connecting.wait();
    capture.request_stop();
    net.disconnect();
    if (capture.joinable()) capture.join();
    inject.releaseAll();
    if (video) video->stopStream();
    state = State::offline;
}

void ClientApp::handle(NetClient::Message& message) {
    auto& data = message.payload;
    switch (message.type) {
    case S2C_REGISTERED:
        if (state != State::registering || data.size() != 7 || data.back() != 0) return;
        myCode.assign(data.begin(), data.end() - 1);
        printf("[client] registered code=%s\n", myCode.c_str());
        state = State::idle;
        status = "";
        if (!target.empty() && !targetPass.empty()) {
            targetPass.clear();
            requestConnect();
        } else render();
        break;
    case S2C_CONNECT_OK: {
        if (state != State::pending && state != State::idle) return;
        // The original relay sent an empty response to both peers.
        bool controller = state == State::pending;
        auto expected = controller ? Controller : Controlled;
        if (!data.empty() && (data.size() != 1 || data[0] != expected)) {
            stopSession("连接请求冲突", true);
            return;
        }
        insFocus()->blur();
        showPassword = false;
        state = controller ? State::controlling : State::sharing;
        status = controller ? "正在控制 " + formatCode(target) : "本机正在共享屏幕，远程控制已开启";
        render();
        if (controller) {
            video->startStream();
        } else {
            captureFailed = false;
            capture = std::jthread([this](std::stop_token stop) { captureFailed = !shareDesktop(stop, net); });
        }
        break;
    }
    case S2C_CONNECT_FAIL:
        if (state == State::pending) {
            state = State::idle;
            status = "连接失败：" + std::string(data.begin(), std::find(data.begin(), data.end(), 0));
            render();
        }
        break;
    case S2C_PEER_CLOSED:
        stopSession("对方已断开连接", false);
        break;
    case S2C_VIDEO:
        if (state == State::controlling && !video->feedPacket(std::move(data)))
            stopSession("视频数据异常", true);
        break;
    case C2S_INPUT:
        if (state != State::sharing || captureFailed) return;
        for (size_t pos = 0; pos + sizeof(InputEvent) <= data.size(); pos += sizeof(InputEvent)) {
            InputEvent e;
            memcpy(&e, data.data() + pos, sizeof(e));
            inject.handle(e);
        }
        break;
    }
}

void ClientApp::tick() {
    if (state == State::offline) return;
    if (state == State::connecting) {
        if (connecting.wait_for(0ms) != std::future_status::ready) return;
        if (!connecting.get()) {
            state = State::offline;
            status = "连接服务器失败";
            render();
            return;
        }
        state = State::registering;
        auto data = credentials("RemoteDeskClient", myPass);
        net.send(C2S_REGISTER, data.data(), uint32_t(data.size()));
    }
    if (!net.connected()) {
        stopSession("服务器连接已断开", false);
        return;
    }
    for (auto& message : net.takeMessages()) handle(message);
    if (state == State::sharing && captureFailed) stopSession("屏幕采集或编码失败", true);
    if (state != State::controlling) return;
    if (!video->tickFrame()) return stopSession("视频解码失败", true);
    auto events = video->takeEvents();
    for (size_t i = 0; i < events.size(); i += 256) {
        auto count = std::min<size_t>(256, events.size() - i);
        net.send(C2S_INPUT, events.data() + i, uint32_t(count * sizeof(InputEvent)));
    }
}

void ClientApp::render() {
    constexpr int blue = 0xff176ee8, muted = 0xff586779, text = 0xff17263a;
    auto self = pinRef(this);
    bool session = state == State::controlling || state == State::sharing;
    RINS(root.get()) {
        o.column().aiStretch();
        o.backgroundColor = 0xffffffff;
        RN(LayoutLinear, "topbar") {
            o.row().aic();
            o.height = 68;
            o.padding.setAxis(0, 32);
            RN(TextView) { o.setText("RemoteDesk"); o.fontSize = 21; o.color = blue; } REND;
            RN(LayoutLinear) { RN(LayoutLinearCell) { o.grow = 1; } REND; } REND;
            RN(TextView) {
                o.setText(host + ":" + std::to_string(port));
                o.fontSize = 13; o.color = muted;
            } REND;
            RN(TextView) {
                o.margin.left = 18;
                o.setText(state == State::offline ? "离线" : myCode.empty() ? "连接中" : "已连接");
                o.color = myCode.empty() ? muted : 0xff087c59;
            } REND;
        } REND;
        if (!session) {
            RN(LayoutLinear, "devices") {
                RN(LayoutLinearCell) { o.grow = 1; } REND;
                o.row().aiStretch();
                RN(LayoutLinear, "mine") {
                    RN(LayoutLinearCell) { o.grow = 1; } REND;
                    o.column().ais().jcc();
                    o.padding.setAxis(18, 52);
                    o.backgroundColor = 0xfff2f6fc;
                    RN(TextView) { o.setText("允许控制本设备"); o.fontSize = 20; o.color = text; } REND;
                    RN(TextView) { o.setText("设备代码"); o.color = muted; o.margin.top = 34; } REND;
                    RN(TextView) {
                        o.setText(myCode.empty() ? "--- ---" : formatCode(myCode));
                        o.fontSize = 35; o.color = text; o.margin.top = 6;
                    } REND;
                    RN(TextView) { o.setText("本机临时密码"); o.color = muted; o.margin.top = 24; } REND;
                    RN(TextView) {
                        o.setText(showPassword ? myPass : "••••••••");
                        o.fontSize = 30; o.color = text; o.margin.top = 6;
                    } REND;
                    RN(Button) {
                        o.setLabel(showPassword ? "隐藏密码" : "显示密码");
                        o.margin.top = 24; o.height = 40; o.width = 112;
                        o.labelColor = blue; o.normalBg = 0xffe1edff; o.hoverBg = 0xffd4e6ff;
                        o.onClick = CLOSURE([self](MouseEvent*) {
                            self->showPassword = !self->showPassword;
                            self->render();
                        });
                    } REND;
                } REND;
                RN(LayoutLinear, "peer") {
                    RN(LayoutLinearCell) { o.grow = 1; } REND;
                    o.column().aiStretch().jcc();
                    o.padding.setAxis(18, 52);
                    RN(TextView) { o.setText("远程控制设备"); o.fontSize = 20; o.color = text; } REND;
                    RN(TextView) { o.setText("连接代码"); o.color = muted; o.margin.top = 34; } REND;
                    RN(EditText, "code") {
                        etCode = pinRef(&o);
                        if (o.created) o.setValue(formatCode(target));
                        o.placeholder = "000 000"; o.font_size = 20; o.color = text;
                        o.height = 46; o.margin.top = 6; o.backgroundColor = 0xfff2f5f9; o.radius.setAll(6);
                    } REND;
                    RN(TextView) { o.setText("对方临时密码"); o.color = muted; o.margin.top = 24; } REND;
                    RN(EditText, "pass") {
                        etPass = pinRef(&o);
                        if (o.created) o.setValue(targetPass);
                        o.placeholder = "请输入临时密码"; o.font_size = 16; o.color = text;
                        o.height = 46; o.margin.top = 6; o.backgroundColor = 0xfff2f5f9; o.radius.setAll(6);
                    } REND;
                    RN(Button, "connect") {
                        bool offline = state == State::offline;
                        bool ready = offline || state == State::idle;
                        o.setLabel(offline ? "重新连接服务器" : ready ? "连接" : "连接中…");
                        o.normalBg = ready ? blue : 0xff839abb;
                        o.hoverBg = ready ? 0xff125fc9 : o.normalBg;
                        o.margin.top = 24; o.height = 44;
                        o.onClick = CLOSURE([self](MouseEvent*) {
                            if (self->state == State::offline) self->connectServer();
                            else self->requestConnect();
                        });
                    } REND;
                } REND;
            } REND;
        } else {
            etCode.reset();
            etPass.reset();
            if (state == State::controlling) {
                RN(RemoteVideoView, "remoteVideo") {
                    RN(LayoutLinearCell) { o.grow = 1; } REND;
                    o.backgroundColor = 0xff101318;
                    video = pinRef(&o);
                } REND;
            } else {
                RN(LayoutLinear, "sharing") {
                    RN(LayoutLinearCell) { o.grow = 1; } REND;
                    o.column().aic().jcc(); o.backgroundColor = 0xfff2f6fc;
                    RN(TextView) { o.setText("正在共享本机桌面"); o.fontSize = 24; o.color = text; } REND;
                    RN(TextView) { o.setText(formatCode(myCode)); o.fontSize = 32; o.color = blue; o.margin.top = 14; } REND;
                } REND;
            }
        }
        RN(LayoutLinear, "status") {
            o.row().aic().jcsb(); o.height = 58; o.padding.setAxis(0, 32);
            RN(TextView) { o.setText(status); o.color = muted; } REND;
            if (session) {
                RN(Button, "disconnect") {
                    o.setLabel("断开连接"); o.width = 112; o.height = 36;
                    o.normalBg = 0xffdc3545; o.hoverBg = 0xffbf2638;
                    o.onClick = CLOSURE([self](MouseEvent*) { self->stopSession("已断开连接", true); });
                } REND;
            }
        } REND;
    } REND;
    root->invalidLayout();
    App_use()->invalidDraw();
}
