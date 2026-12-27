#pragma once
// The flat's pixel layer: a 155 x 155 indexed frame, sprites, light and the
// three-times enlargement for the 466 px panel. No LVGL here, so the same code
// renders previews and tests on a computer.

#include <cstdint>
#include "home_art.h"

namespace home {

constexpr int W = HOME_W;
constexpr int H = HOME_H;
constexpr int scale = 3;

// Light classes of the palette (make_home_art.py).
enum LightClass : uint8_t { normal, lampzone, lamp, sky_top, sky_mid, sky_low, star, city, garland, screen, glow };

struct Light {
    int day = 1000;       // 0 night .. 1000 full daylight through the windows
    int dusk = 0;         // 0..1000 warm evening sky
    int lamp = 0;         // floor lamp / room light 0..1000
    int garland = 0;      // 0..1000
    int screen = 0;       // laptop and phone screens 0..1000
    int master = 1000;    // fades the whole picture (prologue darkness)
    bool operator==(const Light &o) const {
        return day == o.day && dusk == o.dusk && lamp == o.lamp && garland == o.garland && screen == o.screen &&
               master == o.master;
    }
    bool operator!=(const Light &o) const { return !(*this == o); }
};

// Things bought in the shop recolour palette entries (home_shop.cpp).
void set_palette_override(int index, uint32_t rgb);
void clear_palette_overrides();

// RGB565 colours for every palette index under the given light.
void relight(const Light &light, uint16_t out[256]);

class Frame {
public:
    uint8_t px[W * H];
    void clear(uint8_t index);
    void copy(const uint8_t *room);
    void blit(int id, int x, int y, bool flip = false, int recolor_from = -1, int recolor_to = -1);
    // Only the pixels of the sprite whose colour is not the outline.
    void blit_shade(int id, int x, int y, bool flip = false);
    void put(int x, int y, uint8_t c) {
        if (static_cast<unsigned>(x) < W && static_cast<unsigned>(y) < H) px[y * W + x] = c;
    }
    uint8_t at(int x, int y) const {
        return static_cast<unsigned>(x) < W && static_cast<unsigned>(y) < H ? px[y * W + x] : 0;
    }
    void rect(int x0, int y0, int x1, int y1, uint8_t c);
    void shade_rect(int x0, int y0, int x1, int y1);
    void shadow(int cx, int cy, int rx);           // a soft oval under a hero
    void line(int x0, int y0, int x1, int y1, int r, uint8_t c);  // square brush of radius r
    void ring(int cx, int cy, int r, uint8_t c);
};

// Rows that changed between two frames, as up to `max` rectangles in world
// pixels. Returns the count; 0 means nothing to redraw.
struct Rect { int16_t x0, y0, x1, y1; };
int diff(const Frame &a, const Frame &b, Rect *out, int max);

// Writes world pixels [r] three times larger into a 465 px wide RGB565 image.
void enlarge(const Frame &f, const uint16_t lut[256], const Rect &r, uint16_t *dst, int dst_stride);

}  // namespace home
