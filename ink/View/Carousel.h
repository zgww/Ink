#pragma once
#include "SlidingControl.h"

class Carousel : public SlidingControl {
  public:
    struct Slide {
        std::string path, title, description;
    };
    Carousel();
    void setSlides(std::vector<Slide> slides);
    void select(int index);
    void next();
    void previous();
    int selected() const { return current; }
    int count() const { return int(slides.size()); }
    void setAutoPlay(int intervalMs);
    int autoPlay() const { return interval; }
    Ref<Closure<void(int)>> onChanged{this};
    // Optional custom background, drawn before the caption and navigation controls.
    Ref<Closure<void(Canvas*, int, float, float)>> drawSlide{this};
    const char* getClassName() const override { return "Carousel"; }

  private:
    std::vector<Slide> slides;
    int current = -1, outgoing = -1, interval = 0;
    bool swiping = false;
    float downX = 0;
    Ref<Timer> playback{this};
    Ref<Image> images[2]{Ref<Image>{this}, Ref<Image>{this}};
    int loaded[2] = {-1, -1};
    Image* image(Canvas*, int);
    void clearCache();
    void schedule();
    void change(int index, int direction);
    void paintSlide(Canvas*, int, float x, float w, float h);
    void paint(Canvas*, float, float) override;
    void press(float, float, MouseEvent*) override;
    void dragged(float, float) override;
    void dragEnded() override;
    bool key(int) override;
    void onMounted() override;
    void onUnmounting() override;
};
