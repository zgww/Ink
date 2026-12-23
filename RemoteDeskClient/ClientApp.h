#pragma once
#include "Core/Window.h"
#include "Core/Timer.h"
#include "Layout/LayoutLinear.h"
#include "View/EditText.h"
#include "RemoteVideoView.h"
#include "Network.h"
#include "Input.h"
#include <future>

class ClientApp : public GuiObject {
    enum class State { offline, connecting, registering, idle, pending, controlling, sharing };
    State state = State::offline;
    Ref<LayoutLinear> root{this, gc::make<LayoutLinear>()};
    Ref<EditText> etCode{this}, etPass{this};
    Ref<Timer> timer{this};
    NetClient net;
    InputInject inject;
    std::future<bool> connecting;
    std::atomic<bool> captureFailed{false};
    std::jthread capture;
    std::string host, target, targetPass, status;
    int port = 20000;
    bool showPassword = false;

    void render();
    void connectServer();
    void requestConnect();
    void stopSession(std::string message, bool notify);
    void handle(NetClient::Message& message);
    void tick();
    void shutdown();
public:
    Ref<Window> win{this, gc::make<Window>()};
    Ref<RemoteVideoView> video{this};
    std::string myCode, myPass;
    void start(std::string server, int serverPort, std::string code = {}, std::string pass = {});
};
