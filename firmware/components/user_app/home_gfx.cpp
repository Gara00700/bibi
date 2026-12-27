#include "home_gfx.h"

#include <cstring>

namespace home {
namespace {

struct Rgb { int r, g, b; };

Rgb unpack(uint32_t c) { return {static_cast<int>(c >> 16), static_cast<int>((c >> 8) & 255), static_cast<int>(c & 255)}; }

Rgb mix(Rgb a, Rgb b, int t) {  // t 0..1000
    return {a.r + (b.r - a.r) * t / 1000, a.g + (b.g - a.g) * t / 1000, a.b + (b.b - a.b) * t / 1000};
}

Rgb night(Rgb c) { return {c.r * 16 / 100, c.g * 18 / 100, c.b * 30 / 100 + 10}; }

int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

uint16_t to565(Rgb c) {
    const int r = clamp255(c.r), g = clamp255(c.g), b = clamp255(c.b);
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

int max3(int a, int b, int c) { return a > b ? (a > c ? a : c) : (b > c ? b : c); }

// Sky colours by time of day for the three sky bands.
const Rgb sky_day[3] = {{0x7F, 0xB7, 0xE6}, {0xA9, 0xD2, 0xEE}, {0xE7, 0xEF, 0xE9}};
const Rgb sky_dusk[3] = {{0x6A, 0x5C, 0xA8}, {0xE8, 0x8A, 0x8C}, {0xFF, 0xC4, 0x86}};
const Rgb sky_night[3] = {{0x1A, 0x16, 0x3A}, {0x2A, 0x22, 0x52}, {0x45, 0x2E, 0x62}};

uint32_t overrides[HOME_PALETTE_SIZE];
bool overridden[HOME_PALETTE_SIZE];

}  // namespace

void set_palette_override(int index, uint32_t rgb) {
    if (index <= 0 || index >= HOME_PALETTE_SIZE) return;
    overrides[index] = rgb;
    overridden[index] = true;
}

void clear_palette_overrides() {
    for (bool &o : overridden) o = false;
}

void relight(const Light &light, uint16_t out[256]) {
    const int amb = max3(light.day * 95 / 100, light.lamp * 80 / 100, light.garland * 18 / 100);
    const int warm = light.lamp * (1000 - light.day) / 1000;  // lamp light at night is warm
    for (int i = 0; i < 256; ++i) {
        if (i >= HOME_PALETTE_SIZE) {
            out[i] = 0;
            continue;
        }
        const Rgb base = unpack(overridden[i] ? overrides[i] : home_palette_rgb[i]);
        Rgb c = base;
        switch (home_palette_class[i]) {
            case normal:
            case lampzone: {
                int a = amb;
                if (home_palette_class[i] == lampzone) a = max3(amb, light.lamp, 0);
                Rgb lit = {base.r, base.g * (1000 - warm * 7 / 100) / 1000, base.b * (1000 - warm * 18 / 100) / 1000};
                if (home_palette_class[i] == lampzone && light.lamp > 0)
                    lit = {lit.r + 18 * light.lamp / 1000, lit.g + 8 * light.lamp / 1000, lit.b};
                if (light.dusk > 0) lit = mix(lit, {lit.r + 20, lit.g - 4, lit.b - 18}, light.dusk);
                c = mix(night(base), lit, a);
                break;
            }
            case lamp:
                c = mix(night(base), {base.r + 10, base.g + 8, base.b + 6}, max3(light.lamp, amb, 0));
                break;
            case sky_top:
            case sky_mid:
            case sky_low: {
                const int band = home_palette_class[i] - sky_top;
                Rgb day = mix(sky_day[band], sky_dusk[band], light.dusk);
                c = mix(sky_night[band], day, light.day);
                break;
            }
            case star: {
                Rgb day = mix(sky_day[0], sky_dusk[0], light.dusk);
                c = mix(base, mix(sky_night[0], day, light.day), light.day);
                break;
            }
            case city:
                c = mix(base, unpack(home_palette_rgb[HC_BUILDING]), light.day);
                break;
            case garland:
                c = mix(night(unpack(home_palette_rgb[HC_INK_SOFT])), base, light.garland);
                break;
            case screen:
                c = mix(night(unpack(home_palette_rgb[HC_LAPTOP_D])), base, light.screen);
                break;
            case glow:
            default:
                break;
        }
        if (light.master < 1000) c = {c.r * light.master / 1000, c.g * light.master / 1000, c.b * light.master / 1000};
        out[i] = to565(c);
    }
    out[0] = 0;
}

void Frame::clear(uint8_t index) { std::memset(px, index, sizeof(px)); }

void Frame::copy(const uint8_t *room) { std::memcpy(px, room, sizeof(px)); }

void Frame::blit(int id, int x, int y, bool flip, int recolor_from, int recolor_to) {
    if (id < 0 || id >= HS_COUNT) return;
    const home_sprite_t &s = home_sprites[id];
    for (int sy = 0; sy < s.h; ++sy) {
        const int wy = y + sy;
        if (static_cast<unsigned>(wy) >= H) continue;
        const uint8_t *row = s.px + sy * s.w;
        for (int sx = 0; sx < s.w; ++sx) {
            uint8_t c = row[flip ? s.w - 1 - sx : sx];
            if (!c) continue;
            const int wx = x + sx;
            if (static_cast<unsigned>(wx) >= W) continue;
            if (c == recolor_from) c = static_cast<uint8_t>(recolor_to);
            px[wy * W + wx] = c;
        }
    }
}

void Frame::blit_shade(int id, int x, int y, bool flip) {
    if (id < 0 || id >= HS_COUNT) return;
    const home_sprite_t &s = home_sprites[id];
    for (int sy = 0; sy < s.h; ++sy)
        for (int sx = 0; sx < s.w; ++sx) {
            const uint8_t c = s.px[sy * s.w + (flip ? s.w - 1 - sx : sx)];
            if (!c) continue;
            const int wx = x + sx, wy = y + sy;
            if (static_cast<unsigned>(wx) < W && static_cast<unsigned>(wy) < H)
                px[wy * W + wx] = home_shade[px[wy * W + wx]];
        }
}

void Frame::rect(int x0, int y0, int x1, int y1, uint8_t c) {
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) put(x, y, c);
}

void Frame::shade_rect(int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (static_cast<unsigned>(x) < W && static_cast<unsigned>(y) < H) px[y * W + x] = home_shade[px[y * W + x]];
}

void Frame::shadow(int cx, int cy, int rx) {
    for (int dy = -1; dy <= 1; ++dy) {
        const int half = dy == 0 ? rx : rx - 2;
        for (int dx = -half; dx <= half; ++dx) {
            const int x = cx + dx, y = cy + dy;
            if (static_cast<unsigned>(x) < W && static_cast<unsigned>(y) < H) px[y * W + x] = home_shade[px[y * W + x]];
        }
    }
}

void Frame::line(int x0, int y0, int x1, int y1, int r, uint8_t c) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        rect(x0 - r, y0 - r, x0 + r, y0 + r, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void Frame::ring(int cx, int cy, int r, uint8_t c) {
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        const int pts[8][2] = {{x, y}, {y, x}, {-y, x}, {-x, y}, {-x, -y}, {-y, -x}, {y, -x}, {x, -y}};
        for (auto &p : pts) put(cx + p[0], cy + p[1], c);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
}

int diff(const Frame &a, const Frame &b, Rect *out, int max) {
    // Bands of 16 rows; each band yields the span of changed columns.
    int count = 0;
    constexpr int band = 16;
    for (int y0 = 0; y0 < H; y0 += band) {
        int x_min = W, x_max = -1, y_min = H, y_max = -1;
        const int y1 = y0 + band < H ? y0 + band : H;
        for (int y = y0; y < y1; ++y) {
            const uint8_t *ra = a.px + y * W, *rb = b.px + y * W;
            if (std::memcmp(ra, rb, W) == 0) continue;
            int l = 0, r = W - 1;
            while (ra[l] == rb[l]) ++l;
            while (ra[r] == rb[r]) --r;
            if (l < x_min) x_min = l;
            if (r > x_max) x_max = r;
            if (y < y_min) y_min = y;
            y_max = y;
        }
        if (x_max < 0) continue;
        // Join with the previous rectangle when they touch and overlap in x.
        if (count > 0 && out[count - 1].y1 == y_min - 1 && !(x_min > out[count - 1].x1 || x_max < out[count - 1].x0)) {
            Rect &p = out[count - 1];
            if (x_min < p.x0) p.x0 = static_cast<int16_t>(x_min);
            if (x_max > p.x1) p.x1 = static_cast<int16_t>(x_max);
            p.y1 = static_cast<int16_t>(y_max);
            continue;
        }
        if (count == max) {
            Rect &p = out[count - 1];
            if (x_min < p.x0) p.x0 = static_cast<int16_t>(x_min);
            if (x_max > p.x1) p.x1 = static_cast<int16_t>(x_max);
            p.y1 = static_cast<int16_t>(y_max);
            continue;
        }
        out[count++] = {static_cast<int16_t>(x_min), static_cast<int16_t>(y_min), static_cast<int16_t>(x_max),
                        static_cast<int16_t>(y_max)};
    }
    return count;
}

void enlarge(const Frame &f, const uint16_t lut[256], const Rect &r, uint16_t *dst, int dst_stride) {
    const int w = (r.x1 - r.x0 + 1) * scale;
    for (int y = r.y0; y <= r.y1; ++y) {
        uint16_t *row = dst + (y * scale) * dst_stride + r.x0 * scale;
        const uint8_t *src = f.px + y * W + r.x0;
        for (int x = r.x0; x <= r.x1; ++x) {
            const uint16_t c = lut[*src++];
            row[0] = c;
            row[1] = c;
            row[2] = c;
            row += 3;
        }
        uint16_t *first = dst + (y * scale) * dst_stride + r.x0 * scale;
        std::memcpy(first + dst_stride, first, w * 2);
        std::memcpy(first + 2 * dst_stride, first, w * 2);
    }
}

}  // namespace home
