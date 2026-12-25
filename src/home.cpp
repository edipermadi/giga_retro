#include "home.h"

#include "widgets.h"

using namespace widgets;

namespace {

constexpr int kMargin = 12, kCardHeight = 104, kCardGap = 10, kTop = 124;

struct Entry {
    Emulator *emulator;
    lv_obj_t *screen; // null until first opened
    lv_obj_t *state;
};

lv_obj_t *homeScreen;
Emulator *open = nullptr;

void onChoose(lv_event_t *e) {
    Entry &entry = *static_cast<Entry *>(lv_event_get_user_data(e));
    if (!entry.screen) {
        entry.screen = lv_obj_create(nullptr);
        setupScreen(entry.screen);
        entry.emulator->create(entry.screen);
        lv_label_set_text(entry.state, "Paused, tap to continue");
    }
    open = entry.emulator;
    lv_screen_load(entry.screen);
}

} // namespace

void home::create(Emulator *const *emulators, int count) {
    homeScreen = lv_screen_active();
    setupScreen(homeScreen);
    makeLabel(homeScreen, kMargin + 4, 28, &lv_font_montserrat_28, kText, "Giga Retro");
    makeLabel(homeScreen, kMargin + 4, 74, &lv_font_montserrat_18, kDim, "Choose a computer");

    // Scrolls once there are more emulators than fit.
    lv_obj_t *list = makeBox(homeScreen, 0, kTop, kScreenWidth, kScreenHeight - kTop, kBoard, 0);
    lv_obj_set_scrollable(list, true);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    Entry *entries = new Entry[count]; // kept for good
    for (int i = 0; i < count; i++) {
        lv_obj_t *card = makePressable(list, kMargin, i * (kCardHeight + kCardGap), kScreenWidth - 2 * kMargin,
                                       kCardHeight, kPanel);
        makeLabel(card, 18, 12, &lv_font_montserrat_28, kAccent, emulators[i]->name);
        makeLabel(card, 18, 48, &lv_font_montserrat_18, kText, emulators[i]->description);
        lv_obj_t *state = makeLabel(card, 18, 76, &lv_font_montserrat_14, kDim, "Tap to start");
        entries[i] = {emulators[i], nullptr, state};
        lv_obj_add_event_cb(card, onChoose, LV_EVENT_CLICKED, &entries[i]);
    }
}

void home::show() {
    open = nullptr;
    lv_screen_load(homeScreen);
}

Emulator *home::current() { return open; }
