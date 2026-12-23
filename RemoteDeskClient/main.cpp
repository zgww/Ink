#include "ClientApp.h"
#include "Core/App.h"
#include <windows.h>

int main(int argc, char* argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    setvbuf(stdout, nullptr, _IONBF, 0);
    int port = argc > 2 ? atoi(argv[2]) : 20000;
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "RemoteDeskClient [serverHost] [serverPort] [targetCode] [targetPass]\n");
        return 1;
    }
    auto app = gc::make<ClientApp>();
    app->start(argc > 1 ? argv[1] : "127.0.0.1", port, argc > 3 ? argv[3] : "", argc > 4 ? argv[4] : "");
    App_use()->runEventLoop();
    return 0;
}
