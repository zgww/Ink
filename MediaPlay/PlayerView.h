#pragma once
#include "Core/View.h"
#include "Core/Timer.h"
#include "Core/Image.h"
#include "Player.h"
#include <windows.h>

class PlayerView : public View {
    media::Player player;
    media::Status state;
    Ref<Image> frameBitmap{this};
    Ref<Timer> refresh{this};
    std::shared_ptr<const media::Picture> uploaded;
    std::string filename;
    float volume = 0.7f;
    bool muted = false;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR oldStyle = 0;
    enum Action { none, browse, play, back, forward, timeline, sound, gain, expand };
    Action hoverAction = none, pressed = none;
    float pointerX = 0, pointerY = 0;
    Action hit(float x, float y);
    void chooseFile();
    void toggleFullscreen();
    void tick();
    void adjust(float level);
    void activate(Action action);
public:
    const media::Status& status() const { return state; }
    void open(const std::string& path);
    void key(Event* event);
    void onMounted() override;
    void onUnmounting() override;
    void onEvent(Event* event) override;
    void draw_self(Canvas* canvas) override;
};
