#include "ClientApp.h"
#include "VideoEncoder.h"
#include "Core/App.h"
#include "Core/Mouse.h"
#include "Core/Keyboard.h"
#include <iostream>

using namespace rdproto;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

template<class F>
static void waitFor(const char* what, F done) {
    auto timeout = std::chrono::steady_clock::now() + 6s;
    while (!done()) {
        if (std::chrono::steady_clock::now() > timeout) throw std::runtime_error(what);
        App_use()->processMessageList();
        std::this_thread::sleep_for(5ms);
    }
}

static NetClient::Message receive(NetClient& client, uint8_t type) {
    std::deque<NetClient::Message> messages;
    waitFor("waiting for relay", [&] {
        messages = client.takeMessages();
        return !messages.empty();
    });
    CHECK(messages.size() == 1 && messages.front().type == type);
    return std::move(messages.front());
}

static std::string registerPeer(NetClient& client, int port) {
    CHECK(client.connectTo("127.0.0.1", port));
    auto data = credentials("test", "session-test");
    CHECK(client.send(C2S_REGISTER, data.data(), uint32_t(data.size())));
    auto reply = receive(client, S2C_REGISTERED);
    CHECK(reply.payload.size() == 7 && reply.payload.back() == 0);
    return std::string(reply.payload.begin(), reply.payload.end() - 1);
}

static void streamSample(NetClient& peer) {
    VideoEncoder encoder;
    CHECK(encoder.init(320, 180));
    std::vector<uint8_t> pixels(320 * 180 * 4, 128);
    std::vector<std::vector<uint8_t>> packets;
    for (int i = 0; i < 8; ++i) CHECK(encoder.encodeBGRA(pixels.data(), i, packets));
    encoder.flush(packets);
    CHECK(!packets.empty());
    for (auto& packet : packets) {
        packet.insert(packet.begin(), 8, 0);
        CHECK(peer.send(S2C_VIDEO, packet));
    }
}

static void exercise(ClientApp& app, int port) {
    NetClient peer, other;
    auto code = registerPeer(peer, port);
    CHECK(registerPeer(other, port) != code);
    auto wrong = credentials(code, "wrong");
    CHECK(other.send(C2S_CONNECT, wrong.data(), uint32_t(wrong.size())));
    receive(other, S2C_CONNECT_FAIL);
    app.start("127.0.0.1", port, code, "session-test");
    auto connected = receive(peer, S2C_CONNECT_OK);
    CHECK(connected.payload.size() == 1 && connected.payload[0] == Controlled);
    waitFor("waiting for video view", [&] { return bool(app.video); });
    app.win->layoutAndDraw();

    std::async(std::launch::async, streamSample, std::ref(peer)).get();
    waitFor("H.264 frame not displayed", [&] {
        CHECK(app.video);
        app.win->draw();
        return app.video->hasPicture();
    });
    gc::default_heap().collect();
    auto rect = app.video->get_abs_rect();
    CHECK(rect.w > 0 && rect.h > 0);
    const float x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
    Mouse_onMouseMove(app.win->id, x, y, false, false, false);
    Mouse_onMouseDown(app.win->id, x, y, 2, false, false, false);
    Mouse_onMouseUp(app.win->id, x, y, 2, false, false, false);
    Keyboard_onKeyDown(app.win->id, 'A', "A", false, false, false);
    Keyboard_onKeyUp(app.win->id, 'A', "A", false, false, false);
    auto input = receive(peer, C2S_INPUT);
    InputEvent events[5];
    CHECK(input.payload.size() == sizeof(events));
    memcpy(events, input.payload.data(), sizeof(events));
    CHECK(events[0].type == IN_MOUSE_MOVE && std::abs(events[0].x - 32767) <= 1 && std::abs(events[0].y - 32767) <= 1);
    CHECK(events[1].type == IN_MOUSE_DOWN && events[1].button == 1 && events[2].type == IN_MOUSE_UP);
    CHECK(events[3].type == IN_KEY_DOWN && events[3].vk == 'A' && events[4].type == IN_KEY_UP);
    CHECK(peer.send(C2S_DISCONNECT, nullptr, 0));
    waitFor("peer disconnect", [&] { return !app.video; });
    app.win->layoutAndDraw();
    CHECK(!app.myCode.empty());
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    auto app = gc::make<ClientApp>();
    try {
        exercise(*app.get(), atoi(argv[1]));
        app->win->close();
        CHECK(!app->win->data);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        if (app->win->data) app->win->close();
        return 1;
    }
}
