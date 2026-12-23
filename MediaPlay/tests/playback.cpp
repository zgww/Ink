#include "Player.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace std::chrono_literals;
using namespace media;
#define CHECK(e) do { if (!(e)) throw std::runtime_error(#e); } while (false)

template<class Predicate>
Status waitFor(Player& player, Predicate done) {
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < until) {
        auto s = player.status();
        if (done(s)) return s;
        if (s.phase == Phase::failed) throw std::runtime_error(s.error);
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error("Playback timeout at " + std::to_string(player.status().position));
}

int main() {
    try {
        Player player;
        player.volume(0);
        player.open("missing.mp4");
        waitFor(player, [](auto& s){ return s.phase == Phase::failed; });
        player.open("播放 test.mp4");
        auto first = waitFor(player, [](auto& s){ return s.picture && s.position > 0.1; });
        std::cout << "XAudio2 output: " << first.output << std::endl;
        CHECK(first.audio && first.video && first.duration >= 2.9);
        auto next = waitFor(player, [](auto& s){ return s.position > 0.45; });
        CHECK(first.picture->bgra != next.picture->bgra);
        CHECK(std::abs(next.picture->pts - next.position) < 0.15);
        player.toggle();
        auto paused = waitFor(player, [](auto& s){ return s.phase == Phase::paused; });
        std::this_thread::sleep_for(100ms);
        CHECK(paused.position == player.status().position);
        player.seek(2.4);
        auto seek = waitFor(player, [](auto& s){ return s.phase == Phase::paused && s.position > 2.3; });
        CHECK(seek.picture && std::abs(seek.picture->pts - 2.4) < 0.15);
        player.toggle();
        waitFor(player, [](auto& s){ return s.phase == Phase::ended; });
        player.toggle();
        waitFor(player, [](auto& s){ return s.phase == Phase::playing && s.position < 1; });
        player.open("tone.wav");
        auto audio = waitFor(player, [](auto& s){ return s.position > 0.2; });
        CHECK(audio.audio && !audio.video && !audio.picture);
        player.open("silent.mp4");
        auto video = waitFor(player, [](auto& s){ return s.position > 0.2; });
        CHECK(video.video && !video.audio && video.picture);
        player.close();
        CHECK(player.status().phase == Phase::empty);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
