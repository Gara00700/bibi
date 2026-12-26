// Character sheet: both heroes in every view, pose and expression, on a plain background.
#include <cstdio>
#include <initializer_list>
#include "home_actor.h"
#include "home_gfx.h"
#include "home_prologue.h"
using namespace home;
static void save(const Frame &f, const uint16_t *lut, const char *path) {
    FILE *out = std::fopen(path, "wb");
    std::fprintf(out, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; ++i) {
        const uint16_t c = lut[f.px[i]];
        const unsigned char rgb[3] = {(unsigned char)((c >> 8) & 0xF8), (unsigned char)((c >> 3) & 0xFC), (unsigned char)((c << 3) & 0xF8)};
        std::fwrite(rgb, 1, 3, out);
    }
    std::fclose(out);
}
int main(int, char **argv) {
    static Frame f;
    uint16_t lut[256];
    Light l;
    relight(l, lut);
    char path[256];
    int page = 0;
    auto sheet = [&](auto fill) {
        f.clear(HC_CREAM);
        fill();
        std::snprintf(path, sizeof(path), "%s/heroes_%d.ppm", argv[1], page++);
        save(f, lut, path);
    };
    // 0: views (front, right, left, back) + pyjamas
    sheet([&] {
        const Face faces[4] = {Face::front, Face::right, Face::left, Face::back};
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < 5; ++i) {
                ActorDraw a; a.who = w ? Who::igor : Who::sofa; a.x = 16 + i * 30; a.y = 62 + w * 70;
                a.face = i < 4 ? faces[i] : Face::front; a.pyjamas = i == 4; a.shadow = false;
                draw_actor(f, a, 500);
            }
    });
    // 1: poses
    sheet([&] {
        const Pose poses[] = {Pose::walk, Pose::wave, Pose::cheer, Pose::hold, Pose::hips, Pose::shrug, Pose::hug, Pose::reach, Pose::brush, Pose::stretch};
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < 5; ++i) {
                ActorDraw a; a.who = w ? Who::igor : Who::sofa; a.pose = poses[w * 5 + i]; a.frame = 1;
                a.x = 16 + i * 30; a.y = 62 + w * 70; a.shadow = false;
                a.face = (a.pose == Pose::walk || a.pose == Pose::hug || a.pose == Pose::reach) ? Face::right : Face::front;
                if (a.pose == Pose::hold) a.item = Item::mug_i;
                if (a.pose == Pose::brush) a.item = Item::brush;
                draw_actor(f, a, 500);
            }
    });
    // 2: expressions
    sheet([&] {
        const Eyes eyes[] = {Eyes::open, Eyes::happy, Eyes::wide, Eyes::sad, Eyes::closed};
        const Mouth mouths[] = {Mouth::smile, Mouth::open, Mouth::o, Mouth::pout, Mouth::flat};
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < 5; ++i) {
                ActorDraw a; a.who = w ? Who::igor : Who::sofa; a.eyes = eyes[i]; a.mouth = mouths[i];
                a.x = 16 + i * 30; a.y = 62 + w * 70; a.shadow = false;
                draw_actor(f, a, 500);
            }
    });
    // 3..5: the prologue close-up at three moments
    for (uint32_t t : {3300u, 4300u, 6200u}) {
        PrologueView v;
        prologue_render(f, t, false, false, 900, v);
        relight(v.light, lut);
        std::snprintf(path, sizeof(path), "%s/heroes_%d.ppm", argv[1], page++);
        save(f, lut, path);
    }
    return 0;
}
