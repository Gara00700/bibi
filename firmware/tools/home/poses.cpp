// Pose sheet: every pose of both heroes in the hall, for reviewing the art.
#include <cstdio>
#include <cstring>
#include "home_actor.h"
#include "home_gfx.h"

using namespace home;

static void save(const Frame &f, const uint16_t *lut, const char *path) {
    FILE *out = std::fopen(path, "wb");
    std::fprintf(out, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; ++i) {
        const uint16_t c = lut[f.px[i]];
        const unsigned char rgb[3] = {static_cast<unsigned char>((c >> 8) & 0xF8), static_cast<unsigned char>((c >> 3) & 0xFC),
                                      static_cast<unsigned char>((c << 3) & 0xF8)};
        std::fwrite(rgb, 1, 3, out);
    }
    std::fclose(out);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    static Frame f;
    uint16_t lut[256];
    Light light;
    light.day = 1000;
    relight(light, lut);
    const Pose poses[] = {Pose::stand, Pose::walk, Pose::wave, Pose::cheer, Pose::hold, Pose::type, Pose::hips,
                          Pose::brush, Pose::shrug, Pose::point_up, Pose::sit, Pose::sit_side};
    const Face faces[] = {Face::front, Face::right, Face::left, Face::back};
    char path[256];
    int n = 0;
    for (Face face : faces) {
        for (int page = 0; page < 2; ++page) {
            f.copy(home_room_hall);
            for (int i = 0; i < 6; ++i) {
                ActorDraw a;
                a.who = i % 2 ? Who::igor : Who::sofa;
                a.pose = poses[page * 6 + i];
                a.face = face;
                a.x = 18 + i * 24;
                a.y = 132;
                a.frame = i;
                a.eyes = i == 3 ? Eyes::happy : Eyes::open;
                a.mouth = i == 3 ? Mouth::open : Mouth::smile;
                if (a.pose == Pose::hold) a.item = Item::mug_s;
                if (a.pose == Pose::sit || a.pose == Pose::sit_side) a.y = 126;
                draw_actor(f, a, 100);
            }
            std::snprintf(path, sizeof(path), "%s/poses_%d.ppm", dir, n++);
            save(f, lut, path);
        }
    }
    // The livelier poses: front and side, three pages each.
    const Pose more[] = {Pose::yawn, Pose::think, Pose::facepalm, Pose::clap, Pose::heart_hands, Pose::scratch,
                         Pose::blow_kiss, Pose::phone_call, Pose::cross_arms, Pose::laugh, Pose::jump, Pose::point,
                         Pose::sit_floor, Pose::sit_doze, Pose::tickle, Pose::pillow_swing, Pose::high_five, Pose::bow};
    for (int fi = 0; fi < 2; ++fi) {
        for (int page = 0; page < 3; ++page) {
            f.copy(home_room_hall);
            for (int i = 0; i < 6; ++i) {
                ActorDraw a;
                a.who = i % 2 ? Who::igor : Who::sofa;
                a.pose = more[page * 6 + i];
                a.face = fi ? Face::right : Face::front;
                a.x = 18 + i * 24;
                a.y = 132;
                a.frame = 1;
                if (a.pose == Pose::phone_call) a.item = Item::phone;
                if (a.pose == Pose::pillow_swing) a.item = Item::pillow;
                if (a.pose == Pose::sit_doze) a.y = 126;
                draw_actor(f, a, 100);
            }
            std::snprintf(path, sizeof(path), "%s/poses_more_%d.ppm", dir, fi * 3 + page);
            save(f, lut, path);
        }
    }
    // Faces: the new eyes and mouths.
    {
        const Eyes eyes[] = {Eyes::heart, Eyes::angry, Eyes::star, Eyes::dizzy, Eyes::teary, Eyes::wink};
        const Mouth mouths[] = {Mouth::cat, Mouth::pout, Mouth::grin, Mouth::wobble, Mouth::wobble, Mouth::kiss};
        for (int fi = 0; fi < 2; ++fi) {
            f.copy(home_room_hall);
            for (int i = 0; i < 6; ++i) {
                ActorDraw a;
                a.who = i % 2 ? Who::igor : Who::sofa;
                a.face = fi ? Face::right : Face::front;
                a.x = 18 + i * 24;
                a.y = 132;
                a.eyes = eyes[i];
                a.mouth = mouths[i];
                draw_actor(f, a, 300);
            }
            std::snprintf(path, sizeof(path), "%s/faces_more_%d.ppm", dir, fi);
            save(f, lut, path);
        }
    }
    // Lying in bed and the night light.
    f.copy(home_room_hall);
    ActorDraw s;
    s.who = Who::sofa; s.pose = Pose::lie; s.x = 24; s.y = 74; s.eyes = Eyes::closed; s.mouth = Mouth::flat;
    draw_actor(f, s, 0);
    s.who = Who::igor; s.x = 46;
    draw_actor(f, s, 0);
    f.blit(HS_BLANKET_MESSY, 9, 71);
    light.day = 0; light.lamp = 0; light.garland = 700;
    relight(light, lut);
    std::snprintf(path, sizeof(path), "%s/night.ppm", dir);
    save(f, lut, path);
    light.lamp = 1000;
    relight(light, lut);
    std::snprintf(path, sizeof(path), "%s/lamp.ppm", dir);
    save(f, lut, path);
    return 0;
}
