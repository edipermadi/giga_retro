// Runs the front panel on the PC: taps it, checks the machine's reaction and
// saves pictures of it as PPM files in the directory given. See test/run.sh.
#include <lvgl.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "../src/programs.h"
#include "../src/ui.h"

static uint32_t clockMs = 0;
static lv_point_t finger;
static bool fingerDown = false;
static uint16_t frame[ui::kWidth * ui::kHeight];
static uint8_t drawBuffer[ui::kWidth * 40 * 2] __attribute__((aligned(64)));
static unsigned long flushedPixels = 0;
static int failures = 0;

#define CHECK(cond)                                         \
    do {                                                    \
        if (!(cond)) {                                      \
            printf("line %d: failed: %s\n", __LINE__, #cond); \
            failures++;                                     \
        }                                                   \
    } while (0)

static retro::Kim1 kim;
static retro::TapeLoader tape(kim);

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    const int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++, px += w * 2) memcpy(&frame[y * ui::kWidth + a->x1], px, w * 2);
    flushedPixels += lv_area_get_size(a);
    lv_display_flush_ready(d);
}

static void run(int ms) {
    for (int i = 0; i < ms; i += 5) {
        clockMs += 5;
        kim.run(5000);
        while (!kim.ttyOut.empty()) ui::ttyWrite(char(kim.ttyOut.pop()));
        lv_timer_handler();
    }
}

static void tap(int x, int y, int hold = 80) {
    finger = {x, y};
    fingerDown = true;
    run(hold);
    fingerDown = false;
    run(80);
}

// Taps a key by its place on the keypad.
static void key(int row, int column) { tap(68 + column * 116, 353 + row * 78); }

static void keys(const char *names) {
    static const char *const rows[] = {"GTRS", "@#P+", "CDEF", "89AB", "4567", "0123"}; // @ = AD, # = DA
    for (; *names; names++)
        for (int r = 0; r < 6; r++)
            if (const char *at = strchr(rows[r], *names)) key(r, int(at - rows[r]));
}

static void save(const char *dir, const char *name) {
    run(300);
    FILE *f = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) {
        CHECK(!"open the picture file");
        return;
    }
    fprintf(f, "P6 %d %d 255\n", ui::kWidth, ui::kHeight);
    for (uint16_t p : frame) {
        const uint8_t rgb[3] = {uint8_t((p >> 11) * 255 / 31), uint8_t((p >> 5 & 63) * 255 / 63), uint8_t((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return clockMs; });
    lv_display_t *d = lv_display_create(ui::kWidth, ui::kHeight);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush);
    lv_display_set_buffers(d, drawBuffer, nullptr, sizeof drawBuffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, [](lv_indev_t *, lv_indev_data_t *data) {
        data->point = finger;
        data->state = fingerDown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
    lv_timer_set_period(lv_indev_get_read_timer(indev), 10);
    ui::create(kim, tape);

    // Every digit key, in both modes
    keys("@0123");
    CHECK(kim.point() == 0x0123);
    keys("4567");
    CHECK(kim.point() == 0x4567);
    keys("89AB");
    CHECK(kim.point() == 0x89AB);
    keys("CDEF");
    CHECK(kim.point() == 0xCDEF);
    keys("@0200#A9+42+00");
    CHECK(kim.peek(0x0200) == 0xA9 && kim.peek(0x0201) == 0x42 && kim.peek(0x0202) == 0x00);
    keys("@0200G"); // LDA #$42; BRK
    CHECK(kim.registers().a == 0x42 && kim.inMonitor());
    keys("@0200");
    save(dir, "monitor");

    // The gap between two keys belongs to one of them.
    keys("@0000");
    tap(122, 353 + 5 * 78);
    tap(125, 353 + 5 * 78);
    CHECK((kim.point() & 0xFF) == 0x01);

    keys("S"); // single step, on and off
    CHECK(kim.sst);
    save(dir, "sst");
    keys("S");
    CHECK(!kim.sst);

    // Load the counter from the menu and run it.
    tap(420, 24);
    save(dir, "menu");
    keys("5"); // only closes the menu, which covers the keys
    CHECK((kim.point() & 0xF) != 5);
    tap(420, 24);
    tap(240, 260);
    CHECK(kim.point() == 0x0200 && kim.peek(0x0200) == 0xD8);
    save(dir, "loaded");
    keys("G");
    CHECK(!kim.inMonitor());
    run(1000);
    flushedPixels = 0;
    run(1000);
    printf("counter: %lu pixels redrawn per second\n", flushedPixels);
    save(dir, "counter");
    keys("T");
    CHECK(kim.inMonitor());

    CHECK(tape.load(retro::kPrograms[3].tape));
    keys("G");
    for (char c : {'H', 'I', '\r'}) kim.ttyIn.push(c);
    save(dir, "teletype");
    keys("R");
    CHECK(kim.inMonitor());

    puts(failures ? "FAILED" : "ui: all tests passed");
    return failures != 0;
}
