#include "home_scene.h"
#include "home_shake.h"
#include "home_life.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
using namespace home;
static Frame frame, rotated_frame;
static ShakeDetector shake_detector;
static ShakeScene shake_scene;
static World world;
static Config config;
static Interrupt action;
static int test_pose = -1;
extern "C" void set_test_pose(int pose) { test_pose = pose; }
extern "C" int set_action(int cmd, int actor, int64_t seconds, int ms) {
    if (cmd < 0) { action = {}; return 1; }
    life_at(clock_from_local(seconds), config, world);
    if (cmd >= command_count || actor < 0 || actor > 1 || !command_possible(world, cmd, actor)) return 0;
    action.command = cmd; action.actor = actor; action.start = seconds; action.start_ms = ms;
    return 1;
}
// Pick a quiet evening from the normal schedule so shared commands work.
extern "C" int64_t home_preview_start(int64_t local_now) {
    const int64_t midnight = local_now - local_now % 86400;
    auto ready = [](int64_t seconds) {
        World candidate;
        life_at(clock_from_local(seconds), config, candidate);
        const int kiss = static_cast<int>(Command::kiss);
        return candidate.story < 0 && candidate.hero[0].room == candidate.hero[1].room &&
               command_possible(candidate, kiss, 0) && command_possible(candidate, kiss, 1);
    };
    for (int day = 0; day < 7; ++day) {
        const int64_t evening = midnight + day * 86400 + 18 * 3600;
        for (int offset = 0; offset < 4 * 3600; offset += 60) {
            const int64_t start = evening + offset;
            if (ready(start) && ready(start + 60) && ready(start + 120)) return start;
        }
    }
    return -1;
}
static ApartmentLights room_lights;
static Room displayed_room = hall;

extern "C" int wall_switch_hit(int x, int y) {
    return ApartmentLights::hit(displayed_room, x, y);
}

extern "C" int click_wall_switch(int x, int y, int64_t now_ms) {
    return wall_switch_hit(x, y) ? room_lights.toggle(displayed_room, world, static_cast<uint32_t>(now_ms)) : 0;
}

extern "C" int bathroom_sink_hit(int x, int y) {
    return bathroom_fixture_hit(displayed_room, false, x, y);
}

extern "C" int64_t bathroom_preview_start(int64_t local_now) {
    const int64_t midnight = local_now - local_now % 86400;
    for (int day = 0; day < 14; ++day) {
        const int64_t evening = midnight + day * 86400 + 18 * 3600;
        for (int offset = 0; offset < 6 * 3600; offset += 3) {
            World candidate;
            const int64_t seconds = evening + offset;
            life_at(clock_from_local(seconds), config, candidate);
            if (candidate.story >= 0 &&
                std::strcmp(life_story_name(candidate.story), "brushes") == 0)
                return seconds - candidate.story_t / 1000;
        }
    }
    return -1;
}

extern "C" int bathroom_shower_hit(int x, int y) {
    return bathroom_fixture_hit(displayed_room, true, x, y);
}

extern "C" int64_t shower_preview_start(int64_t local_now, int who) {
    if (who < 0 || who > 1) return -1;
    const int64_t morning = local_now - local_now % 86400 + 4 * 3600;
    for (int offset = 0; offset < 10 * 3600; offset += 2) {
        World candidate;
        const int64_t seconds = morning + offset;
        life_at(clock_from_local(seconds), config, candidate);
        const Hero &hero = candidate.hero[who];
        if (candidate.story < 0 && candidate.props.curtain_closed &&
            hero.room == bath && !hero.visible && hero.draw.x == 120)
            return seconds;
    }
    return -1;
}

static BathroomVisit shower;
extern "C" void cancel_shower() { shower = {}; }

static uint32_t preview_clock(const Clock &clock) {
    return static_cast<uint32_t>(clock.seconds * 1000 + clock.ms);
}

extern "C" void start_shower(int who, int shared, int64_t seconds, int ms) {
    cancel_shower();
    action = {};
    Clock clock = clock_from_local(seconds);
    clock.ms = ms;
    World start;
    life_at(clock, config, start);
    shower.start(start, config, clock, preview_clock(clock), who, shared != 0, BathroomVisit::shower);
}

static uint8_t apartment_photo[frame_photo_w * frame_photo_h];
static bool apartment_has_photo = false;
static int apartment_note = 0;

extern "C" void set_apartment_photo(const uint16_t *photo) {
    apartment_has_photo = photo != nullptr;
    if (photo)
        for (int i = 0; i < frame_photo_w * frame_photo_h; ++i)
            apartment_photo[i] = photo_palette_index(photo[i]);
}

extern "C" void set_apartment_note(int note) { apartment_note = note; }

static BedVisit bed_visit;

extern "C" int bed_visit_start(uint32_t now) { return bed_visit.start(world, now); }
extern "C" int bed_visit_phase(uint32_t now) { return bed_visit.phase(now); }
extern "C" void bed_visit_tap(uint32_t now) { bed_visit.tap(now); }

extern "C" void reset_shake_samples() { shake_detector = {}; }
extern "C" int push_motion_sample(uint32_t now, int16_t x, int16_t y, int16_t z) {
    if (test_pose >= 0 || bed_visit.phase(now) != BedVisit::idle || shake_scene.age(now) >= 0)
        return 0;
    if (!shake_detector.sample(now, x, y, z)) return 0;
    shake_scene.start(now);
    return 1;
}
extern "C" const char *shake_reaction(int who) { return shake_line(who); }

extern "C" int apartment_item_hit(int x, int y) {
    if (wall_photo_hit(displayed_room, x, y)) return 1;
    if (fridge_note_hit(displayed_room, x, y)) return 2;
    return bed_hit(displayed_room, x, y) ? 3 : 0;
}

extern "C" int render_bibi(int64_t seconds, int ms, int room, unsigned char *rgb, char *info, int cap, int64_t now_ms) {
    Clock clock = clock_from_local(seconds);
    clock.ms = ms;
    life_at(clock, config, world, action.command >= 0 ? &action : nullptr);
    const int shower_phase = test_pose < 0 ? shower.render(world, preview_clock(clock)) : 0;
    const bool shared_shower = shower_phase && shower.together();
    if (apartment_has_photo && test_pose < 0 && !shower_phase && (action.command < 0 || clock.seconds - action.start > 900))
        evening_wall_photo(world, clock);
    if (test_pose >= 0) {
        const int who = test_pose / 8;
        const int variant = test_pose % 8;
        static constexpr Pose poses[] = {Pose::sit_type, Pose::phone_call, Pose::sit, Pose::stand,
                                        Pose::stretch, Pose::yawn, Pose::facepalm, Pose::sit_doze};
        world.hero[1 - who].visible = false;
        Hero &hero = world.hero[who];
        hero = {};
        hero.room = hall;
        hero.visible = true;
        hero.draw.who = static_cast<Who>(who);
        hero.draw.x = 27;
        hero.draw.face = Face::front;
        hero.draw.pose = poses[variant];
        hero.draw.y = pose_seated(hero.draw.pose) ? 116 : 114;
        hero.draw.frame = static_cast<int>((seconds % 1000 * 1000 + ms) / 140);
        if (hero.draw.pose == Pose::phone_call) hero.draw.item = Item::phone;
    }
    const auto bed_phase = test_pose >= 0 ? BedVisit::idle : bed_visit.render(world, static_cast<uint32_t>(now_ms));
    int selected = test_pose >= 0 ? 1 : room;
    if (test_pose < 0 && (room == -1 || room == -2)) {
        const int location = world.hero[room == -1 ? 0 : 1].room;
        selected = location < room_count ? location : 1;
    }
    const int shake_age = shake_scene.age(static_cast<uint32_t>(now_ms));
    const bool spinning = shake_age >= 0 && shake_age < static_cast<int>(ShakeScene::spin_ms);
    const int shake_speaker = shake_age < static_cast<int>(ShakeScene::spin_ms) ? -1 :
                              shake_age < static_cast<int>(ShakeScene::spin_ms + ShakeScene::line_ms) ? 0 : 1;
    if (shake_age >= 0) react_to_shake(world, shake_age);
    Room r = static_cast<Room>(selected < 0 || selected >= room_count ? 1 : selected);
    displayed_room = r;
    const Bubble light_reply = room_lights.apply(r, world, static_cast<uint32_t>(now_ms));
    uint16_t lut[256];
    relight(world.light[r], lut);
    render_room(frame, world, r, static_cast<uint32_t>(seconds % 100000) * 1000u + ms);
    if (r == hall && apartment_has_photo) draw_wall_photo(frame, apartment_photo);
    if (r == kitchen && apartment_note) draw_fridge_note(frame, apartment_note == 2);
    room_lights.draw(frame, r);
    if (spinning) spin_room(frame, rotated_frame, shake_age);
    const Frame &output = spinning ? rotated_frame : frame;
    for (int i = 0; i < W * H; ++i) {
        uint16_t c = lut[output.px[i]];
        rgb[3*i] = (c >> 8) & 0xF8;
        rgb[3*i+1] = (c >> 3) & 0xFC;
        rgb[3*i+2] = (c << 3) & 0xF8;
    }
    std::snprintf(info, cap, "frame=%zu world=%zu story=%d sofa_room=%d igor_room=%d room=%d light=%d speaker=%d line=%d shared_shower=%d shower_phase=%d bed_phase=%d bed_taps=%u spin=%d shake_speaker=%d",
                  sizeof(frame), sizeof(world), world.story, world.hero[0].room, world.hero[1].room,
                  r, room_lights.setting(r), light_reply.who, light_reply.who < 0 ? 0 : world.hero[light_reply.who].emote == Emote::question ? 1 : 2, shared_shower, shower_phase, bed_phase, static_cast<unsigned>(world.props.bed_taps), spinning, shake_speaker);
    return W;
}
