#pragma once
// The heroes' own life: a daily plan built from the couple's seed and the date,
// short stories that run on a timeline, long activities with small moves, and
// traces that stay after a story. Everything is a pure function of time, so
// waking the screen jumps straight to the current moment and two keychains
// with the same seed show the same day. No LVGL here.

#include <cstdint>
#include "home_actor.h"

namespace home {

enum Room : uint8_t { kitchen, hall, bath, outside, room_count = 3 };

enum class Spot : uint8_t {
    k_door, k_stove, k_fridge, k_sink, k_chair_l, k_chair_r, k_table, k_window, k_counter,
    h_door_l, h_door_r, h_front, h_bed_l, h_bed_r, h_bed_edge, h_sofa_l, h_sofa_r, h_desk, h_desk_side,
    h_rug, h_window, h_side_table, h_rug_l, h_rug_r, h_lamp,
    b_door, b_sink, b_toilet, b_wait, b_shower, b_mid, b_sink_r,
    h_sofa_front,   // standing in front of the sofa
    h_tree,         // by the New Year tree
    out,
    b_brush_l, b_brush_r,
    b_laundry, h_sofa_show_l, h_sofa_show_r, h_picnic_near,
    count
};

enum class Emote : uint8_t { none, heart, hearts, zzz, bang, question, note, steam, spark, drop, sweat };

// What is on the furniture.
struct Props {
    uint8_t plates = 0;        // on the kitchen table
    bool pancake_left = false; // a bitten pancake on a plate
    bool pan_on_stove = true;
    bool pancake_in_pan = false;
    bool mug_desk = false;     // the tea someone brought
    bool mug_desk_igor = true;
    bool mugs_side = true;     // the two mugs from the first evening
    bool laptop_on = false;
    uint8_t blanket = 0;       // 0 made, 1 pulled to Sofa, 2 pulled to Igor, 3 messy
    int32_t bed_hearts_ms = -1;
    uint16_t bed_taps = 0;
    bool bed_made = true;
    bool toilet_closed = false;
    bool curtain_closed = false;
    bool bag_kitchen = false;
    bool shoes_sofa = true;    // by the front door
    bool shoes_igor = true;
    bool front_open = false;
    bool book_sofa = false;    // left on the sofa
    bool foam = false;
    uint8_t pizza = 0;         // on the table: 1 the last slice, 2 cut in halves
    bool dim = false;          // the lamp turned down for a film
    bool fridge_open = false;  // the night fridge glows
    bool tree = false;         // the New Year tree in the hall (Dec 20 .. Jan 14)
    bool snow = false;         // snow outside the windows (December .. February)
    bool rain = false;
    bool picnic_cups = false;
    bool sofa_throw = false;
    bool fireworks = false;    // the New Year's salute in the window
    // A thrown item in flight (the pancake).
    bool flying = false;
    int fly_x = 0, fly_y = 0;
};

struct Hero {
    Room room = hall;
    bool visible = true;      // false inside the toilet cabin or in a doorway
    ActorDraw draw;
    Emote emote = Emote::none;
    uint32_t emote_age = 0;   // ms since it appeared
    const char *doing = "";   // "читает", for the tap chip
    bool busy = false;        // in a story, so a tap only waves
};

struct Bubble {
    int who = -1;             // 0 Sofa, 1 Igor, -1 none
    const char *text = nullptr;
    uint32_t age = 0;         // ms since the line appeared
    uint32_t length = 0;      // how long it stays
};

struct World {
    Hero hero[2];
    Props props;
    Light light[room_count];
    int story = -1;           // running story, or -1
    uint32_t story_t = 0;     // ms into it
    Room focus = hall;        // where the interesting thing is
    Bubble bubble;
    int minute = 0;           // minutes since local midnight
};

struct Clock {
    int64_t seconds;          // local wall time, seconds since 1970 in the couple's time zone
    int ms = 0;               // 0..999 within the second, for smooth motion
    int weekday;              // 0 Monday .. 6 Sunday
    int day_of_year;          // 0..365
};

struct Config {
    uint32_t seed = 0x5EED;   // the couple's world seed
    int wake_weekday = 7 * 60 + 30;
    int wake_weekend = 9 * 60 + 30;
    int bedtime = 23 * 60 + 20;
    bool igor_at_home_weekdays = false;  // otherwise chosen by the day
};

const char *spot_name(Spot spot);
Room spot_room(Spot spot);

// A command one of you gave your hero («Поцелуй», «Убери вещи»...): a short
// scene that plays over the day's plan, then everyone walks back to it.
enum class Command : uint8_t {
    kiss, hug, tea, tidy, dance, joke,   // the ring of your own hero
    walk, tea_call,                      // after a yes to «Гулять?» / «Чай и созвон»: both, 15 minutes
    tickle, heart,                       // also in the ring (added with build 24)
    count
};
// The ring around your own hero: which command sits in each of its places.
constexpr int ring_commands = 8;
constexpr uint8_t ring_order[ring_commands] = {0, 1, 2, 3, 4, 5, 8, 9};
inline bool command_in_ring(int command) {
    for (uint8_t c : ring_order)
        if (c == command) return true;
    return false;
}
struct Interrupt {
    int8_t command = -1;      // Command, or -1 for none
    uint8_t actor = 0;        // 0 Sofa, 1 Igor
    int64_t start = 0;        // local seconds when it began
    int16_t start_ms = 0;
    const char *line = nullptr;  // what the hero says; nullptr: a line of our own
};
constexpr int command_count = static_cast<int>(Command::count);
const char *command_title(int command);           // «Поцеловать»
// Fresh lines from the server's day pack (GET pet/lines), used when the
// command gets no line of its own; forget clears them before a new pack.
void command_learn_line(int command, int hero, const char *line);
void command_forget_lines();
// «Игорь поцеловал Софу», for the partner's keychain.
void command_notice(int command, int actor, char *out, int capacity);
// Whether the command can play now (both at home and in sight when it needs the other).
bool command_possible(const World &w, int command, int actor);
// The length of the scene in ms, from the world at its start.
uint32_t command_length(const Clock &start, const Config &config, const Interrupt &cmd);

// The world at one moment. Cheap enough to call every frame; the day plan is
// cached inside and rebuilt when the date or the config changes.
void life_at(const Clock &clock, const Config &config, World &out, const Interrupt *command = nullptr);

// Sample the same walking route used by the daily schedule.
uint32_t sample_walk(const Hero &from, const Hero &to, uint32_t elapsed, Hero &out);

struct BathroomVisit {
    enum Phase { idle, approach, using_fixture, leave };
    enum Activity { shower, brush };
    static constexpr uint32_t shower_ms = 45000;
    static constexpr uint32_t brush_ms = 5000;
    static constexpr uint32_t shower_cooldown_seconds = 30 * 60;

    bool start(const World &world, const Config &config, const Clock &clock, uint32_t now,
               int who, bool together, Activity activity);
    Phase phase(uint32_t now) const;
    Phase render(World &world, uint32_t now);
    bool together() const { return participants == 3; }

private:
    uint32_t started = 0, arrive_ms = 0, leave_ms = 0;
    Activity activity = shower;
    unsigned participants = 0;
    Hero origin[2], at_fixture[2], destination[2];
    uint32_t delay[2] = {};
    uint32_t use_ms() const { return activity == shower ? shower_ms : brush_ms; }
};

// A short local scene. It overlays the ordinary routine using the same room routes.
struct BedVisit {
    enum Phase { idle, approach, settle, covered, emerge, reply, leave };
    static constexpr uint32_t transition_ms = 480;
    static constexpr uint32_t covered_ms = 6500;
    static constexpr uint32_t reply_ms = 2400;
    Hero origin[2], bedside[2];
    uint32_t started = 0, approach_ms = 0, leave_ms = 0;
    uint16_t taps = 0;
    bool started_once = false;

    bool start(const World &world, uint32_t now);
    Phase phase(uint32_t now) const;
    void tap(uint32_t now);
    Phase render(World &world, uint32_t now) const;
};

void evening_wall_photo(World &world, const Clock &clock);
// Debug and tests: the stories of a day as text, and the story names.
int life_stories_count();
// Stories that only happen on their date (New Year, February 14, March 8).
bool life_story_dated(int story);
const char *life_story_name(int story);
int life_plan_text(const Clock &clock, const Config &config, char *out, int capacity);

// Clock helper: local seconds (already shifted to the couple's zone) to a Clock.
Clock clock_from_local(int64_t local_seconds);

}  // namespace home
