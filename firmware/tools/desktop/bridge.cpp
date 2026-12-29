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
struct RoomSwitch {
    int setting = 0;  // 0 follows the story, 1 on, -1 off
    int64_t switched_at = 0;
    int occupants = 0;
};
static RoomSwitch room_switches[room_count];
static Room displayed_room = hall;

// Wall positions use the same pixel coordinates for artwork and pointer hits.
struct SwitchPosition { int x, y; };
constexpr SwitchPosition kitchen_switch{136, 48};
constexpr SwitchPosition bath_switch{46, 47};

extern "C" int wall_switch_hit(int x, int y) {
    if (displayed_room == hall) {
        // Match the existing floor lamp at x=115, from shade to base.
        const bool shade = x >= 104 && x <= 126 && y >= 41 && y <= 56;
        const bool stand = x >= 109 && x <= 121 && y >= 54 && y <= 95;
        return shade || stand;
    }
    const SwitchPosition point = displayed_room == kitchen ? kitchen_switch : bath_switch;
    return x >= point.x - 6 && x <= point.x + 6 &&
           y >= point.y - 7 && y <= point.y + 7;
}

static void draw_wall_switch(Frame &target, Room room, bool off) {
    if (room == hall) return;
    const SwitchPosition point = room == kitchen ? kitchen_switch : bath_switch;
    const int x = point.x, y = point.y;
    target.rect(x - 3, y - 4, x + 3, y + 4, HC_INK);
    target.rect(x - 2, y - 3, x + 2, y + 3, HC_METAL);
    target.rect(x - 1, y - 2, x + 1, y + 2, HC_LAPTOP_D);
    const int rocker_y = off ? y + 1 : y - 2;
    target.rect(x - 1, rocker_y, x + 1, rocker_y + 1, HC_WHITE);
    if (off) target.put(x + 2, y - 3, HC_GARLAND);
}

static bool can_react(const Hero &hero, Room room) {
    return hero.visible && hero.room == room && hero.draw.pose != Pose::lie &&
           hero.draw.pose != Pose::sit_doze;
}

extern "C" int click_wall_switch(int x, int y, int64_t now_ms) {
    if (!wall_switch_hit(x, y)) return 0;
    RoomSwitch &lamp = room_switches[displayed_room];
    // The first click switches the light off even in a scene with daylight.
    lamp.setting = lamp.setting < 0 ? 1 : -1;
    lamp.switched_at = now_ms;
    lamp.occupants = 0;
    if (lamp.setting < 0) {
        for (int who = 0; who < 2; ++who)
            if (can_react(world.hero[who], displayed_room)) lamp.occupants |= 1 << who;
    }
    return lamp.setting;
}

extern "C" int bathroom_sink_hit(int x, int y) {
    return displayed_room == bath && x >= 16 && x <= 43 && y >= 55 && y <= 87;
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
    return displayed_room == bath && x >= 99 && x <= 143 && y >= 16 && y <= 92;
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

struct ShowerVisit {
    int64_t start_ms = -1;
    unsigned participants = 0;
    Hero from[2], arrival[2], return_to[2];
    uint32_t delay[2]{};
    uint32_t arrive_ms = 0;
    uint32_t return_ms = 0;
};
static ShowerVisit shower;
extern "C" void cancel_shower() { shower = {}; }

extern "C" void start_shower(int who, int shared, int64_t seconds, int ms) {
    if (who < 0 || who > 1) return;
    cancel_shower();
    action = {};
    Clock clock = clock_from_local(seconds);
    clock.ms = ms;
    World start;
    life_at(clock, config, start);
    shower.start_ms = seconds * 1000 + ms;
    shower.participants = shared ? 3u : 1u << who;
    for (int i = 0; i < 2; ++i) {
        if (!(shower.participants & (1u << i))) continue;
        shower.from[i] = start.hero[i];
        Hero &arrival = shower.arrival[i];
        arrival.room = bath;
        arrival.draw.who = static_cast<Who>(i);
        arrival.draw.face = Face::front;
        arrival.draw.x = shared ? (i == 0 ? 111 : 131) : 120;
        arrival.draw.y = 92;
        arrival.draw.pyjamas = start.hero[i].draw.pyjamas;
        shower.delay[i] = shared && i != who ? 550 : 0;
        Hero scratch;
        const uint32_t duration = sample_walk(shower.from[i], arrival, 0, scratch) + shower.delay[i];
        if (duration > shower.arrive_ms) shower.arrive_ms = duration;
    }
    World after;
    Clock finish = clock_from_local((shower.start_ms + shower.arrive_ms + 45000) / 1000);
    life_at(finish, config, after);
    for (int i = 0; i < 2; ++i) {
        if (!(shower.participants & (1u << i))) continue;
        shower.return_to[i] = after.hero[i];
        Hero scratch;
        const uint32_t duration = sample_walk(shower.arrival[i], shower.return_to[i], 0, scratch);
        if (duration > shower.return_ms) shower.return_ms = duration;
    }
}

static int play_shower_visit(const Clock &clock) {
    if (shower.start_ms < 0) return 0;
    const int64_t elapsed = clock.seconds * 1000 + clock.ms - shower.start_ms;
    const uint32_t dry_at = shower.arrive_ms + 45000;
    if (elapsed < 0 || elapsed >= dry_at + shower.return_ms) return 0;
    const int phase = elapsed < shower.arrive_ms ? 1 : elapsed < dry_at ? 2 : 3;
    world.props.curtain_closed = phase == 2;
    if (phase == 2) world.light[bath].lamp = 1000;
    for (int i = 0; i < 2; ++i) {
        if (!(shower.participants & (1u << i))) continue;
        Hero &hero = world.hero[i];
        if (phase == 1) {
            if (elapsed < shower.delay[i]) hero = shower.from[i];
            else sample_walk(shower.from[i], shower.arrival[i], elapsed - shower.delay[i], hero);
        } else if (phase == 2) {
            hero = shower.arrival[i];
            hero.visible = false;
        } else {
            sample_walk(shower.arrival[i], shower.return_to[i], elapsed - dry_at, hero);
        }
    }
    return phase;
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
    const int shower_phase = test_pose < 0 ? play_shower_visit(clock) : 0;
    const bool shared_shower = shower_phase && shower.participants == 3;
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
    const RoomSwitch &lamp = room_switches[r];
    Light lighting = world.light[r];
    int speaker = -1;
    int line = 0;
    if (lamp.setting > 0) {
        lighting.lamp = 1000;
    } else if (lamp.setting < 0) {
        lighting.lamp = 0;
        lighting.garland = 0;
        lighting.master = 380 + lighting.day * 190 / 1000;
        constexpr int line_ms = 2700;
        const int64_t elapsed = now_ms - lamp.switched_at;
        if (lamp.occupants && elapsed >= 0 && elapsed < 2 * line_ms) {
            line = elapsed < line_ms ? 1 : 2;
            const int first = (lamp.occupants & 1) ? 0 : 1;
            const int who = line == 2 && lamp.occupants == 3 ? 1 - first : first;
            Hero &hero = world.hero[who];
            if (can_react(hero, r)) {
                speaker = who;
                hero.emote = line == 1 ? Emote::question : Emote::bang;
                hero.emote_age = static_cast<uint32_t>(elapsed % line_ms);
                if (hero.draw.face == Face::front) {
                    hero.draw.eyes = line == 1 ? Eyes::wide : Eyes::sad;
                    hero.draw.mouth = Mouth::open;
                }
            }
        }
    }
    uint16_t lut[256];
    relight(lighting, lut);
    render_room(frame, world, r, static_cast<uint32_t>(seconds % 100000) * 1000u + ms);
    if (r == hall && apartment_has_photo) draw_wall_photo(frame, apartment_photo);
    if (r == kitchen && apartment_note) draw_fridge_note(frame, apartment_note == 2);
    draw_wall_switch(frame, r, lamp.setting < 0);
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
                  r, lamp.setting, speaker, line, shared_shower, shower_phase, bed_phase, static_cast<unsigned>(world.props.bed_taps), spinning, shake_speaker);
    return W;
}
