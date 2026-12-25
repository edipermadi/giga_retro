// What the homepage and the main loop need from an emulated computer. To add
// one, implement this and list it in giga_retro.ino.
#pragma once
#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

constexpr int kScreenWidth = 480, kScreenHeight = 800;

class Emulator {
public:
    const char *const name;
    const char *const description;

    Emulator(const char *name, const char *description) : name(name), description(description) {}
    Emulator(const Emulator &) = delete;

    // Builds the front panel on an empty screen, when first opened. It needs a
    // way to call home::show().
    virtual void create(lv_obj_t *screen) = 0;
    // Runs for this much real time. Not called while the homepage is showing.
    virtual void run(uint32_t microseconds) = 0;
    // The serial port: takes a character; returns up to max characters to send.
    virtual void receive(char c) = 0;
    virtual size_t send(char *out, size_t max) = 0;
    // Returns up to max sound samples, 32000 for each second that it ran.
    virtual size_t sound(int16_t *, size_t) { return 0; }

protected:
    ~Emulator() = default;
};
