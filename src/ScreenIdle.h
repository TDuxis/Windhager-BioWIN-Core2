#pragma once
#include <stdint.h>

class ScreenIdle {
    uint32_t lastPress = 0;
    bool asleep = false;

public:
    enum class Event { None, Pressed, Sleep, Wake };

    bool sleeping() const { return asleep; }
    void start(uint32_t now) { lastPress = now; }

    Event update(uint32_t now, bool buttonPressed) {
        if (buttonPressed) {
            lastPress = now;
            if (!asleep) return Event::Pressed;
            asleep = false;
            return Event::Wake;
        }
        if (!asleep && now - lastPress >= 60000) {
            asleep = true;
            return Event::Sleep;
        }
        return Event::None;
    }
};
