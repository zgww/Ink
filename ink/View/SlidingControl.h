#pragma once
#include "Control.h"
#include "../Core/Timer.h"

// Horizontal displacement in fractions of the panel or slide width.
class SlidingControl : public Control {
    Ref<Timer> animation{this};

  protected:
    using Control::Control;
    float offset = 0;
    void snapTo(float value) {
        if (animation) animation->cancel();
        animation.reset();
        offset = value;
        invalidLayout();
    }
    void slideTo(float target) {
        if (!mounted || durationMs <= 0 || offset == target) return snapTo(target);
        if (animation) animation->cancel();
        animation = mkTimerInterval(CLOSURE([self = pinRef(this), from = offset, target,
                                             start = time_unixMs(), duration = durationMs] {
            float t = float(time_unixMs() - start) / duration;
            if (t >= 1) return self->snapTo(target);
            float left = 1 - t;
            self->offset = target + (from - target) * left * left * left;
            self->invalidLayout();
        }), 16);
    }
    void onUnmounting() override {
        snapTo(0);
        Control::onUnmounting();
    }

  public:
    int durationMs = 230;
};
