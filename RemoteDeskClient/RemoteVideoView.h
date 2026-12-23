#pragma once
#include "Core/View.h"
#include "Core/Image.h"
#include "../RemoteDeskProtocol.h"
#include <memory>
#include <vector>

class RemoteVideoView : public View {
    struct Decoder;
    std::unique_ptr<Decoder> decoder;
    Ref<Image> bitmap{this};
    std::vector<rdproto::InputEvent> events;
    Rect pictureRect(Rect bounds) const;
public:
    RemoteVideoView();
    ~RemoteVideoView() override;
    void startStream();
    void stopStream();
    bool feedPacket(std::vector<uint8_t> packet);
    bool tickFrame();
    bool hasPicture() const { return bool(bitmap); }
    void draw_self(Canvas* canvas) override;
    void onEvent(Event* event) override;
    std::vector<rdproto::InputEvent> takeEvents() { return std::exchange(events, {}); }
};
