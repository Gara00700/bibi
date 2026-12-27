// Pictures of Sofa and Igor for the web app: the hall with both on the sofa
// (home), and both cheering (after pairing). Writes PPM files.
#include <cstdio>
#include "home_actor.h"
#include "home_gfx.h"
#include "home_scene.h"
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
    Light light;
    light.day = 0;
    light.lamp = 1000;
    light.garland = 1000;
    relight(light, lut);
    char path[256];
    f.copy(home_room_hall);
    f.blit(HS_PILLOW_I, 103, 74);
    ActorDraw s, i;
    s.who = Who::sofa; s.pose = Pose::sit_lean; s.x = 84; s.y = 88; s.eyes = Eyes::closed;
    i.who = Who::igor; i.pose = Pose::sit_lean; i.x = 97; i.y = 88; i.eyes = Eyes::happy;
    draw_actor(f, i, 0);
    draw_actor(f, s, 0);
    f.blit(HS_HEART, 87, 46);
    std::snprintf(path, sizeof(path), "%s/web_home.ppm", argv[1]);
    save(f, lut, path);
    light.day = 1000; light.lamp = 0;
    relight(light, lut);
    f.copy(home_room_hall);
    s = ActorDraw(); i = ActorDraw();
    s.who = Who::sofa; s.pose = Pose::cheer; s.frame = 1; s.x = 74; s.y = 124; s.eyes = Eyes::happy; s.mouth = Mouth::open;
    i.who = Who::igor; i.pose = Pose::cheer; i.x = 96; i.y = 124; i.eyes = Eyes::happy; i.mouth = Mouth::open;
    draw_actor(f, s, 0);
    draw_actor(f, i, 0);
    f.blit(HS_HEART, 82, 82);
    std::snprintf(path, sizeof(path), "%s/web_love.ppm", argv[1]);
    save(f, lut, path);
    return 0;
}
