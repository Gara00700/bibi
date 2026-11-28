#include "pixel_dog.h"
#include <initializer_list>

namespace {
// Original 26 × 24 puppy. Dots are transparent.
constexpr char puppy[][27] = {
    "..........................",
    "....OOO..........OOO......",
    "...ORRRO........ORRRO.....",
    "..ORRRRROOOOOOOORRRRRO....",
    "..ORRRRTTTTTTTTTTRRRRO....",
    "..ORRRTTTTTTTTTTTTRRRO....",
    "..ORRTTTTTTTTTTTTTTRRO....",
    "...ORTTTTTTTTTTTTTTRO.....",
    "....OTTTTTTTTTTTTTTO......",
    "....OTTTTTTTTTTTTTTO......",
    "....OTPTTTTTTTTTTPTO......",
    "....OTTCCCCCCCCCCTTO......",
    ".....OTCCCCCCCCCTTO.......",
    "......OTCCCCCCCTTO........",
    ".......OCCCCCCCOO.........",
    ".......OTTCCCCCTTO........",
    "......OTTTCCCCCTTTO.......",
    "......OTTTCCCCCTTTO.......",
    "......OTTTCCCCCTTTO.......",
    ".......OTCCCCCCCTO........",
    ".......OOCCOOCCOO.........",
    "........OOOOOOOO..........",
    "..........................",
    "..........................",
};
constexpr int pixel = 11;
lv_obj_t *dog;
lv_obj_t *backdrop;
unsigned frame = 0;
bool eyelids = false;
bool happy = false;

uint32_t color_of(char color) {
    switch (color) {
        case 'O': return 0x4A2D46;
        case 'R': return 0xAE634C;
        case 'T': return 0xF3AB69;
        case 'C': return 0xFFF0CC;
        case 'P': return 0xF88588;
        default: return 0;
    }
}

void paint(lv_layer_t *layer, const lv_area_t &origin, int x, int y, int length, uint32_t color) {
    const lv_area_t area = {origin.x1 + x * pixel, origin.y1 + y * pixel,
                            origin.x1 + (x + length) * pixel - 1, origin.y1 + (y + 1) * pixel - 1};
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_hex(color);
    rect.bg_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &rect, &area);
}

void draw(lv_event_t *event) {
    auto *layer = lv_event_get_layer(event);
    lv_area_t origin;
    lv_obj_get_coords(dog, &origin);
    if (!eyelids && frame == 1) origin.y1 -= pixel;

    // The wagging tail is drawn behind the body.
    for (int i = 0; i < 4; ++i) {
        const int y = frame == 0 ? 17 + i / 2 : 17 - i;
        paint(layer, origin, 17 + i, y, 1, color_of('O'));
        paint(layer, origin, 17 + i, y + 1, 1, color_of('T'));
    }
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 26;) {
            const char token = puppy[y][x];
            int end = x + 1;
            while (end < 26 && puppy[y][end] == token) ++end;
            const uint32_t color = color_of(token);
            if (color) paint(layer, origin, x, y, end - x, color);
            x = end;
        }
    }
    constexpr uint32_t dark = 0x32273A;
    for (int x : {7, 15}) {
        if (eyelids) {
            paint(layer, origin, x, 9, 2, dark);
        } else {
            paint(layer, origin, x, 8, 2, dark);
            paint(layer, origin, x, 9, 2, dark);
            paint(layer, origin, x, 8, 1, 0xFFFFFF);
        }
    }
    paint(layer, origin, 11, 11, 2, dark);
    paint(layer, origin, 11, 12, 2, dark);
    if (happy && !eyelids) paint(layer, origin, 11, 13, 2, color_of('P'));
}
}

void pixel_dog_init(lv_obj_t *screen) {
    backdrop = lv_obj_create(screen);
    lv_obj_remove_style_all(backdrop);
    lv_obj_set_size(backdrop, lv_pct(100), lv_pct(100));
    lv_obj_set_scrollable(backdrop, false);
    lv_obj_set_clickable(backdrop, false);
    lv_obj_set_style_bg_color(backdrop, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(backdrop, LV_OPA_COVER, 0);
    dog = lv_obj_create(backdrop);
    lv_obj_remove_style_all(dog);
    lv_obj_set_size(dog, 26 * pixel, 25 * pixel);
    lv_obj_align(dog, LV_ALIGN_CENTER, 0, pixel);
    lv_obj_set_scrollable(dog, false);
    lv_obj_set_clickable(dog, false);
    lv_obj_add_event_cb(dog, draw, LV_EVENT_DRAW_MAIN, nullptr);
}

void pixel_dog_set_visible(bool visible) {
    lv_obj_set_hidden(backdrop, !visible);
}

void pixel_dog_update(uint32_t now, bool sleepy, bool playful) {
    if (!dog) return;
    const bool blink = sleepy || now % 3700 < 125;
    const unsigned next = sleepy ? 0 : (now / (playful ? 170 : 550)) % 2;
    if (next == frame && blink == eyelids && happy == playful) return;
    frame = next;
    eyelids = blink;
    happy = playful;
    lv_obj_invalidate(dog);
}
