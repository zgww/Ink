#pragma once
#include "../RemoteDeskProtocol.h"
#include <bitset>

class InputInject {
    std::bitset<256> keys;
    std::bitset<3> buttons;
public:
    void handle(const rdproto::InputEvent& event);
    void releaseAll();
};
