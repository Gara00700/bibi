// Host renderer for the flat: day plan, stories in real time, a fast day and
// wake-ups at random moments. Frames go to <dir>/<name>/NNNN.ppm and a
// meta.txt with the room title, bubbles and the hero chips per frame;
// tools/home/render.py turns them into PNG, GIF and MP4.
//
//   day plan  <local-epoch>
//   day story <dir> <local-epoch> <story-name> [fps]
//   day fast  <dir> <local-epoch> <step-seconds>
//   day wake  <dir> <local-epoch> <count>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>

#include "home_gfx.h"
#include "home_life.h"
#include "home_scene.h"
#include "home_prologue.h"

using namespace home;

static Frame frame;

static void save(const std::string &dir, int index, const uint16_t *lut) {
    char path[512];
    std::snprintf(path, sizeof(path), "%s/%04d.ppm", dir.c_str(), index);
    FILE *out = std::fopen(path, "wb");
    std::fprintf(out, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; ++i) {
        const uint16_t c = lut[frame.px[i]];
        const unsigned char rgb[3] = {static_cast<unsigned char>((c >> 8) & 0xF8), static_cast<unsigned char>((c >> 3) & 0xFC),
                                      static_cast<unsigned char>((c << 3) & 0xF8)};
        std::fwrite(rgb, 1, 3, out);
    }
    std::fclose(out);
}

static void meta(FILE *m, int index, const World &w, Room room, int64_t local) {
    std::fprintf(m, "%d\troom=%s\ttime=%02d:%02d", index, room_title(room), static_cast<int>(local / 3600 % 24),
                 static_cast<int>(local / 60 % 60));
    if (w.bubble.who >= 0 && w.bubble.text && w.bubble.text[0]) {
        const Hero &h = w.hero[w.bubble.who];
        if (h.room == room)
            std::fprintf(m, "\tbubble=%d,%d,%s", h.draw.x, actor_top(h.draw), w.bubble.text);
    }
    for (int who = 0; who < 2; ++who)
        std::fprintf(m, "\t%s=%s%s", who ? "igor" : "sofa", w.hero[who].doing,
                     w.hero[who].room == room ? "" : (w.hero[who].room == outside ? " (не дома)" : " (в другой комнате)"));
    std::fprintf(m, "\n");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: day plan|story|fast|wake ...\n");
        return 1;
    }
    const std::string mode = argv[1];
    Config config;
    uint16_t lut[256];
    if (mode == "plan") {
        const int64_t local = std::atoll(argv[2]);
        static char text[4096];
        life_plan_text(clock_from_local(local), config, text, sizeof(text));
        std::fputs(text, stdout);
        return 0;
    }
    const std::string dir = argv[2];
    const int64_t base = std::atoll(argv[3]);
    mkdir(dir.c_str(), 0755);
    FILE *m = std::fopen((dir + "/meta.txt").c_str(), "w");
    World w;
    if (mode == "story") {
        const char *name = argv[4];
        const int fps = argc > 5 ? std::atoi(argv[5]) : 12;
        // Find the story: scan the day minute by minute.
        const int64_t day0 = base - base % 86400;
        int64_t start = -1;
        for (int64_t s = day0; s < day0 + 86400; s += 2) {
            life_at(clock_from_local(s), config, w);
            if (w.story >= 0 && std::strcmp(life_story_name(w.story), name) == 0) {
                start = s - w.story_t / 1000 - 1;
                break;
            }
        }
        if (start < 0) {
            std::fprintf(stderr, "story %s not found on this day\n", name);
            return 2;
        }
        // Render from a second before the story until it is over plus a few seconds.
        Room room = hall;
        bool started = false;
        int idle_after = 0;
        for (int i = 0; i < fps * 120; ++i) {
            const int64_t ms = static_cast<int64_t>(i) * 1000 / fps;
            const int64_t local = start + ms / 1000;
            Clock c = clock_from_local(local);
            c.ms = static_cast<int>(ms % 1000);
            // Sub-second time: shift seconds and pass the remainder through the frame time.
            life_at(c, config, w);
            // life_at works with whole seconds; refine within the story timeline.
            if (w.story >= 0) {
                started = true;
                room = w.focus;
            } else if (started && ++idle_after > fps * 3) {
                break;
            }
            (void)ms;
            relight(w.light[room], lut);
            render_room(frame, w, room, static_cast<uint32_t>(ms));
            save(dir, i, lut);
            meta(m, i, w, room, local);
        }
    } else if (mode == "fast") {
        const int step = std::atoi(argv[4]);
        const int64_t day0 = base - base % 86400;
        int i = 0;
        for (int64_t s = day0 + 6 * 3600; s < day0 + 86400; s += step, ++i) {
            life_at(clock_from_local(s), config, w);
            const Room room = w.focus;
            relight(w.light[room], lut);
            render_room(frame, w, room, static_cast<uint32_t>(s * 1000 % 100000));
            save(dir, i, lut);
            meta(m, i, w, room, s);
        }
    } else if (mode == "prologue") {
        // argv[3]: "tap" (a tap at 17.5 s) or "auto"; argv[4]: "key" for a new keychain.
        const bool tap = std::strcmp(argv[3], "tap") == 0;
        const bool key = argc > 4 && std::strcmp(argv[4], "key") == 0;
        const int fps = 12;
        uint32_t t = 0;
        int i = 0;
        for (uint32_t wall = 0; ; wall += 1000 / fps, ++i) {
            if (tap && t >= 17500 && t < prologue::t_light) t = prologue::t_light;
            PrologueView v;
            prologue_render(frame, t, !tap, key, wall, v);
            relight(v.light, lut);
            save(dir, i, lut);
            std::fprintf(m, "%d", i);
            if (v.text && v.bubble_who >= 0) std::fprintf(m, "\tbubble=%d,%d,%s", v.bubble_x, v.bubble_y, v.text);
            if (v.note) std::fprintf(m, "\tnote=%d,%d,%d,%d", v.note_x, v.note_y, v.note_w, v.note_h);
            std::fprintf(m, "\n");
            t += 1000 / fps;
            if (t >= (key ? prologue::t_key_end : prologue::t_end) + 1500) break;
        }
    } else if (mode == "command") {
        // argv[4]: command number, argv[5]: actor 0 Sofa / 1 Igor.
        Interrupt cmd;
        cmd.command = static_cast<int8_t>(std::atoi(argv[4]));
        cmd.actor = static_cast<uint8_t>(std::atoi(argv[5]));
        cmd.start = base;
        const uint32_t len = command_length(clock_from_local(base), config, cmd);
        const int fps = 12;
        for (int i = 0; i * 1000 / fps < static_cast<int>(len) + 4000; ++i) {
            const int64_t ms = static_cast<int64_t>(i) * 1000 / fps;
            Clock c = clock_from_local(base + ms / 1000);
            c.ms = static_cast<int>(ms % 1000);
            life_at(c, config, w, &cmd);
            const Room room = w.hero[cmd.actor].room == outside ? hall : w.hero[cmd.actor].room;
            relight(w.light[room], lut);
            render_room(frame, w, room, static_cast<uint32_t>(ms));
            save(dir, i, lut);
            meta(m, i, w, room, base + ms / 1000);
        }
    } else if (mode == "wake") {
        const int count = std::atoi(argv[4]);
        uint32_t r = 12345;
        for (int i = 0; i < count; ++i) {
            r = r * 1103515245u + 12345u;
            const int64_t s = base - base % 86400 + (r >> 8) % 86400;
            life_at(clock_from_local(s), config, w);
            const Room room = w.focus;
            relight(w.light[room], lut);
            render_room(frame, w, room, 0);
            save(dir, i, lut);
            meta(m, i, w, room, s);
        }
    }
    std::fclose(m);
    return 0;
}
