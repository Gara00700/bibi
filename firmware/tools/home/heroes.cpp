// Character sheet: both heroes in every view, pose and expression, on a plain background.
#include <cstdio>
#include "home_actor.h"
#include "home_gfx.h"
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
    // 3: prologue close-up
    sheet([&] {
        f.blit(HS_CU_BODY, 29, 106);
        f.blit(HS_CU_HEAD, 31, 30);
        f.rect(31 + 35, 80 - 3, 31 + 37, 80 + 3, HC_INK); f.rect(31 + 34, 78, 31 + 38, 82, HC_INK); f.rect(66, 78, 67, 79, HC_WHITE);
        f.rect(31 + 55, 77, 31 + 57, 83, HC_INK); f.rect(31 + 54, 78, 31 + 58, 82, HC_INK); f.rect(86, 78, 87, 79, HC_WHITE);
        f.rect(57, 89, 62, 90, HC_BLUSH); f.rect(92, 89, 97, 90, HC_BLUSH);
        f.put(74, 95, HC_INK); f.rect(75, 96, 79, 96, HC_INK); f.put(80, 95, HC_INK);
        f.blit(HS_CU_BRAID, 35, 86);
        f.blit(HS_CU_PALM, 108, 84);
    });
    return 0;
}
