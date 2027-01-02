#include "home_life.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace home {
namespace {

// --------------------------------------------------------------------------
// Places.
struct SpotInfo {
    Room room;
    int16_t x, y;
    Face face;
    const char *name;
};

const SpotInfo spots[] = {
    {kitchen, 146, 97, Face::right, "k_door"},
    {kitchen, 98, 97, Face::right, "k_stove"},
    {kitchen, 46, 98, Face::left, "k_fridge"},
    {kitchen, 77, 96, Face::back, "k_sink"},
    {kitchen, 41, 108, Face::right, "k_chair_l"},
    {kitchen, 114, 108, Face::left, "k_chair_r"},
    {kitchen, 66, 99, Face::front, "k_table"},
    {kitchen, 70, 96, Face::back, "k_window"},
    {kitchen, 86, 99, Face::left, "k_counter"},
    {hall, 8, 97, Face::left, "h_door_l"},
    {hall, 147, 97, Face::right, "h_door_r"},
    {hall, 131, 95, Face::back, "h_front"},
    {hall, 24, 75, Face::front, "h_bed_l"},
    {hall, 46, 75, Face::front, "h_bed_r"},
    {hall, 35, 109, Face::front, "h_bed_edge"},
    {hall, 77, 88, Face::front, "h_sofa_l"},
    {hall, 94, 88, Face::front, "h_sofa_r"},
    {hall, 27, 116, Face::front, "h_desk"},
    {hall, 52, 113, Face::left, "h_desk_side"},
    {hall, 85, 121, Face::front, "h_rug"},
    {hall, 84, 97, Face::back, "h_window"},
    {hall, 126, 108, Face::right, "h_side_table"},
    {hall, 74, 120, Face::right, "h_rug_l"},
    {hall, 96, 120, Face::left, "h_rug_r"},
    {hall, 112, 100, Face::front, "h_lamp"},
    {bath, 8, 97, Face::left, "b_door"},
    {bath, 30, 97, Face::back, "b_sink"},
    {bath, 65, 92, Face::front, "b_toilet"},
    {bath, 92, 104, Face::left, "b_wait"},
    {bath, 120, 92, Face::front, "b_shower"},
    {bath, 70, 112, Face::front, "b_mid"},
    {bath, 46, 100, Face::left, "b_sink_r"},
    {hall, 86, 100, Face::left, "h_sofa_front"},
    {hall, 106, 124, Face::right, "h_tree"},
    {outside, 131, 95, Face::front, "out"},
    {bath, 21, 98, Face::right, "b_brush_l"},
    {bath, 48, 98, Face::left, "b_brush_r"},
    {bath, 76, 104, Face::right, "b_laundry"},
    {hall, 70, 104, Face::right, "h_sofa_show_l"},
    {hall, 101, 104, Face::left, "h_sofa_show_r"},
    {hall, 81, 119, Face::front, "h_picnic_near"},
};
static_assert(sizeof(spots) / sizeof(spots[0]) == static_cast<int>(Spot::count), "spots");

const SpotInfo &info(Spot s) { return spots[static_cast<int>(s)]; }

uint32_t mix(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return v;
}

uint32_t hash3(uint32_t a, uint32_t b, uint32_t c) { return mix(a * 0x9E3779B1U ^ mix(b + 0x632BE5AB) ^ (c * 0x85EBCA77U)); }

// --------------------------------------------------------------------------
// Walking between places, through the doors (kitchen | hall | bath, and the
// front door of the hall to the outside).
constexpr int walk_speed = 26;   // world pixels per second
constexpr uint32_t door_ms = 650;  // out of sight in a doorway
constexpr uint32_t front_ms = 1100;

struct Pos {
    Room room;
    int x, y;
};

Pos pos_of(Spot s) { return {info(s).room, info(s).x, info(s).y}; }

struct Seg {
    Room room;
    int x0, y0, x1, y1;
    uint32_t ms;
    bool hidden;
    bool front;  // through the front door: it opens
};

int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) ++r;
    return r;
}

uint32_t walk_ms(int x0, int y0, int x1, int y1) {
    const int d = isqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0) * 2);
    return static_cast<uint32_t>(d) * 1000 / walk_speed;
}

// The bed artwork ends at y=104. Leave room for the character's feet
// and use the aisles at either side when approaching from a doorway.
constexpr int bed_left = 10, bed_right = 62, bed_front = 109;

Pos floor_position(Pos point) {
    if (point.room == hall && point.x >= bed_left && point.x <= bed_right &&
        point.y < bed_front)
        point.y = bed_front;
    return point;
}

bool crosses_bed(int x0, int y0, int x1, int y1) {
    if (x0 > x1) {
        const int x = x0, y = y0;
        x0 = x1; y0 = y1;
        x1 = x; y1 = y;
    }
    const int left = x0 > bed_left ? x0 : bed_left;
    const int right = x1 < bed_right ? x1 : bed_right;
    if (left > right) return false;
    const int dx = x1 - x0;
    if (dx == 0) return y0 < bed_front || y1 < bed_front;
    const int closest = y1 >= y0 ? left : right;
    return y0 * dx + (y1 - y0) * (closest - x0) < bed_front * dx;
}

int path(Pos from, Pos to, Seg *out) {
    int n = 0;
    auto segment = [&](Room r, int x0, int y0, int x1, int y1) {
        if (x0 == x1 && y0 == y1) return;
        out[n++] = {r, x0, y0, x1, y1, walk_ms(x0, y0, x1, y1), false, false};
    };
    auto walk = [&](Room r, int x0, int y0, int x1, int y1) {
        if (r != hall || !crosses_bed(x0, y0, x1, y1)) {
            segment(r, x0, y0, x1, y1);
            return;
        }
        const int entry_x = y0 >= bed_front ? x0 : (x0 < bed_left ? bed_left - 2 : bed_right + 2);
        const int exit_x = y1 >= bed_front ? x1 : (x1 < bed_left ? bed_left - 2 : bed_right + 2);
        segment(r, x0, y0, entry_x, bed_front);
        segment(r, entry_x, bed_front, exit_x, bed_front);
        segment(r, exit_x, bed_front, x1, y1);
    };
    auto door = [&](Room r, int x, int y, bool front) {
        out[n++] = {r, x, y, x, y, front ? front_ms : door_ms, true, front};
    };
    // Sleeping still uses the pillow positions. Walking starts and ends on the floor.
    Pos at = floor_position(from);
    to = floor_position(to);
    if (at.room == outside && to.room != outside) {
        door(hall, info(Spot::h_front).x, info(Spot::h_front).y, true);
        at = pos_of(Spot::h_front);
        at.room = hall;
    }
    while (at.room != to.room) {
        if (to.room == outside) {
            if (at.room != hall) {
                // Walk to the hall first.
                const Spot d = at.room == kitchen ? Spot::k_door : Spot::b_door;
                walk(at.room, at.x, at.y, info(d).x, info(d).y);
                door(at.room, info(d).x, info(d).y, false);
                at = pos_of(at.room == kitchen ? Spot::h_door_l : Spot::h_door_r);
                continue;
            }
            walk(hall, at.x, at.y, info(Spot::h_front).x, info(Spot::h_front).y);
            door(hall, info(Spot::h_front).x, info(Spot::h_front).y, true);
            at = {outside, info(Spot::h_front).x, info(Spot::h_front).y};
            break;
        }
        Spot exit_spot, enter_spot;
        if (at.room == kitchen) {
            exit_spot = Spot::k_door;
            enter_spot = Spot::h_door_l;
        } else if (at.room == bath) {
            exit_spot = Spot::b_door;
            enter_spot = Spot::h_door_r;
        } else if (to.room == kitchen) {
            exit_spot = Spot::h_door_l;
            enter_spot = Spot::k_door;
        } else {
            exit_spot = Spot::h_door_r;
            enter_spot = Spot::b_door;
        }
        walk(at.room, at.x, at.y, info(exit_spot).x, info(exit_spot).y);
        door(at.room, info(exit_spot).x, info(exit_spot).y, false);
        at = pos_of(enter_spot);
    }
    if (to.room != outside) walk(at.room, at.x, at.y, to.x, to.y);
    return n;
}

uint32_t path_ms(Pos from, Pos to) {
    Seg segs[8];
    const int n = path(from, to, segs);
    uint32_t total = 0;
    for (int i = 0; i < n; ++i) total += segs[i].ms;
    return total;
}

// --------------------------------------------------------------------------
// Story scripts. Steps run one after another for each role; SYNC waits for
// both. Role 0 and 1 are mapped to Sofa and Igor by the plan.
enum Op : uint8_t { GO, DO, FACE, EMOTE, SAY, PROP, SYNC, WAIT, EXPR, HOLD, TOSS, SHOW, HAT, HOP,
                    GOP,     // walk up to the other hero
                    FACEP,   // turn to the other hero
};
constexpr uint8_t keep_pose = 255;  // DO: hold the pose the hero already has
enum PropId : uint8_t { P_PLATES, P_PANCAKE_LEFT, P_PANCAKE_PAN, P_MUG_DESK, P_LAPTOP, P_BLANKET, P_TOILET, P_CURTAIN,
                        P_BAG, P_BOOK, P_FOAM, P_PIZZA, P_DIM, P_FRIDGE, P_FIREWORKS, P_RAIN, P_PICNIC, P_SOFA_THROW };
constexpr uint8_t own_bed = 250;     // spot: this role's side of the bed
constexpr uint8_t mug_of_0 = 250;    // item: role 0's mug
constexpr uint8_t mug_of_1 = 251;    // item: role 1's mug
constexpr uint8_t side_of_0 = 250;   // blanket pulled to role 0
constexpr uint8_t side_of_1 = 251;

struct Step {
    uint8_t who;  // 0, 1, or 2 for both (SYNC)
    uint8_t op;
    uint8_t a;
    uint8_t b;
    uint16_t ms;
};

#define S_GO(w, s) {w, GO, static_cast<uint8_t>(Spot::s), 0, 0}
#define S_BED(w) {w, GO, own_bed, 0, 0}
#define S_DO(w, p, frame10, ms) {w, DO, static_cast<uint8_t>(Pose::p), frame10, ms}
#define S_FACE(w, f) {w, FACE, static_cast<uint8_t>(Face::f), 0, 0}
#define S_EXPR(w, e, m) {w, EXPR, static_cast<uint8_t>(Eyes::e), static_cast<uint8_t>(Mouth::m), 0}
#define S_HOLD(w, i) {w, HOLD, static_cast<uint8_t>(Item::i), 0, 0}
#define S_EMO(w, e, ms) {w, EMOTE, static_cast<uint8_t>(Emote::e), 0, ms}
#define S_SAY(w, line, ms) {w, SAY, line, 0, ms}
#define S_PROP(w, p, v) {w, PROP, p, v, 0}
#define S_SYNC {2, SYNC, 0, 0, 0}
#define S_WAIT(w, ms) {w, WAIT, 0, 0, ms}
#define S_TOSS(w, s, dy, ms) {w, TOSS, static_cast<uint8_t>(Spot::s), dy, ms}
#define S_SHOW(w, v) {w, SHOW, v, 0, 0}
#define S_HAT(w, v) {w, HAT, v, 0, 0}
#define S_HOP(w, ms) {w, HOP, 0, 0, ms}

// 1. Breakfast: role 0 cooks and tosses a pancake, role 1 holds out a plate,
// the pancake lands on role 1's head; both laugh and eat.
const Step breakfast[] = {
    S_GO(0, k_stove), S_FACE(0, right), S_HOLD(0, pan), S_PROP(0, P_PANCAKE_PAN, 1), S_EMO(0, steam, 3200),
    S_DO(0, reach, 25, 3600),
    S_GO(1, k_table), S_EXPR(1, blink, flat), S_DO(1, stretch, 0, 1300), S_EMO(1, zzz, 1600), S_EXPR(1, open, smile),
    S_DO(1, stand, 0, 700),
    S_SYNC,
    S_FACE(0, left), S_EXPR(0, happy, grin), S_SAY(0, 0, 1500), S_DO(0, cheer, 0, 500), S_PROP(0, P_PANCAKE_PAN, 0),
    S_TOSS(0, k_table, 36, 1100), S_DO(0, reach, 0, 1100),
    S_EXPR(1, wide, o), S_HOLD(1, plate), S_DO(1, hold, 0, 1600),
    S_SYNC,
    S_HAT(1, 1), S_EXPR(1, closed, flat), S_EMO(1, bang, 900), S_DO(1, hold, 0, 1000),
    S_EXPR(0, wide, o), S_DO(0, stand, 0, 1000),
    S_SYNC,
    S_EXPR(0, happy, open), S_DO(0, cheer, 22, 1800), S_EXPR(1, happy, open), S_DO(1, hold, 0, 1800),
    S_SYNC,
    S_HOLD(0, none), S_GO(0, k_counter), S_FACE(0, left), S_DO(0, reach, 0, 600), S_EXPR(0, happy, smile),
    S_DO(0, stand, 0, 200),
    S_WAIT(1, 1500), S_HAT(1, 0), S_EXPR(1, happy, smile), S_DO(1, hold, 0, 500),
    S_SYNC,
    S_HOLD(1, none), S_PROP(1, P_PLATES, 2), S_GO(1, k_chair_l), S_GO(0, k_chair_r),
    S_SYNC,
    S_DO(0, sit_eat, 30, 5000), S_DO(1, sit_eat, 34, 5000), S_EMO(0, hearts, 2000),
    S_SYNC,
    S_PROP(1, P_PANCAKE_LEFT, 1), S_EXPR(1, happy, smile), S_DO(1, sit_side, 0, 1500), S_DO(0, sit_side, 0, 1500),
};
const char *const breakfast_lines[] = {"Лови!"};

// 2. Work and tea: role 0 types at the desk, role 1 makes tea, brings it and
// kisses role 0 on the cheek.
const Step work_tea[] = {
    S_GO(0, h_desk), S_PROP(0, P_LAPTOP, 1), S_FACE(0, front), S_DO(0, sit_type, 14, 3500),
    S_EXPR(0, sad, flat), S_EMO(0, sweat, 1800), S_DO(0, sit, 0, 1800), S_EXPR(0, open, flat),
    S_DO(0, sit_type, 14, 8000),
    S_DO(1, sit_read, 0, 4200), S_EXPR(1, side_left, smile), S_DO(1, sit_read, 0, 1200), S_EXPR(1, open, smile),
    S_EMO(1, spark, 900), S_DO(1, sit, 0, 600),
    S_GO(1, k_stove), S_FACE(1, right), S_EMO(1, steam, 2400), S_DO(1, reach, 25, 2600),
    {1, HOLD, mug_of_0, 0, 0}, S_GO(1, h_desk_side), S_FACE(1, left),
    S_SYNC,
    S_DO(1, hand_out, 0, 900), S_PROP(1, P_MUG_DESK, 1), S_HOLD(1, none), S_EXPR(1, happy, smile),
    S_DO(1, hug, 0, 1300), S_EMO(1, heart, 1500),
    S_DO(0, sit_type, 0, 900), S_EXPR(0, wide, o), S_DO(0, sit, 0, 500), S_EXPR(0, happy, smile), S_DO(0, sit, 0, 800),
    S_EMO(0, hearts, 1600),
    S_SYNC,
    S_SAY(0, 0, 1600), S_DO(0, sit, 0, 1600),
    S_DO(1, stand, 0, 1600),
    S_SYNC,
    S_EXPR(0, open, smile), S_DO(0, sit_type, 14, 2500),
    S_GO(1, h_sofa_l),
};
const char *const work_tea_lines[] = {"Спасибо!"};

// 3. Busy bathroom: role 0 is in the cabin, role 1 waits, shifting from foot
// to foot, and finally they swap.
const Step busy_bath[] = {
    S_GO(0, b_toilet), S_PROP(0, P_TOILET, 1), S_SHOW(0, 0), S_WAIT(0, 2500),
    S_WAIT(1, 1800), S_GO(1, b_wait), S_FACE(1, left), S_DO(1, knock, 22, 1000),
    S_SYNC,
    S_SAY(0, 0, 1500), S_WAIT(0, 1500),
    S_EXPR(1, wide, o), S_EMO(1, bang, 900), S_DO(1, stand, 0, 1500),
    S_SYNC,
    S_EXPR(1, sad, pout), S_FACE(1, front), S_DO(1, dance, 18, 2600), S_EMO(1, drop, 1800), S_DO(1, hips, 0, 1300),
    S_DO(1, dance, 16, 2000),
    S_WAIT(0, 3000),
    S_SYNC,
    S_PROP(0, P_TOILET, 0), S_SHOW(0, 1), S_GO(0, b_mid), S_EXPR(0, happy, smile), S_FACE(0, front),
    S_DO(0, shrug, 0, 1200),
    S_EXPR(1, wide, open), S_WAIT(1, 900), S_GO(1, b_toilet), S_PROP(1, P_TOILET, 1), S_SHOW(1, 0),
    S_SYNC,
    S_SAY(1, 1, 1400), S_WAIT(1, 1400),
    S_GO(0, b_sink), S_FACE(0, back), S_DO(0, type, 18, 2200), S_EMO(0, drop, 1200),
    S_SYNC,
};
const char *const busy_bath_lines[] = {"Занято!", "Наконец-то!"};

// 4. Five more minutes: role 0 pulls the blanket, role 1 pulls it back, then
// wraps up completely; they make peace and fall asleep again.
const Step blanket[] = {
    S_BED(0), S_BED(1), S_EXPR(0, closed, flat), S_EXPR(1, closed, flat), S_EMO(0, zzz, 2400), S_DO(0, lie, 0, 2400),
    S_EMO(1, zzz, 2400), S_DO(1, lie, 0, 2400),
    S_SYNC,
    S_PROP(0, P_BLANKET, side_of_0), S_EXPR(0, closed, smile), S_DO(0, lie, 0, 1300),
    S_EXPR(1, wide, o), S_EMO(1, bang, 900), S_DO(1, lie, 0, 1300),
    S_SYNC,
    S_PROP(1, P_BLANKET, side_of_1), S_EXPR(1, closed, smile), S_DO(1, lie, 0, 1200),
    S_EXPR(0, open, pout), S_EMO(0, bang, 800), S_DO(0, lie, 0, 1200),
    S_SYNC,
    S_PROP(0, P_BLANKET, side_of_0), S_EXPR(0, closed, smile), S_DO(0, lie, 0, 1000),
    S_DO(1, lie, 0, 1000),
    S_SYNC,
    S_PROP(1, P_BLANKET, side_of_1), S_SAY(1, 0, 1800), S_EXPR(1, closed, smile), S_DO(1, lie, 0, 2000),
    S_EXPR(0, sad, pout), S_DO(0, lie, 0, 2000),
    S_SYNC,
    S_PROP(1, P_BLANKET, 0), S_EXPR(1, happy, smile), S_EMO(1, heart, 1500), S_DO(1, lie, 0, 1500),
    S_EXPR(0, happy, smile), S_DO(0, lie, 0, 1500),
    S_SYNC,
    S_EXPR(0, closed, flat), S_EXPR(1, closed, flat), S_EMO(0, zzz, 3000), S_EMO(1, zzz, 3000), S_DO(0, lie, 0, 3000),
    S_DO(1, lie, 0, 3000),
};
const char *const blanket_lines[] = {"Ещё пять минут…"};

// 5. Welcome home: role 0 comes in with groceries, role 1 runs to hug.
const Step welcome[] = {
    S_HOLD(0, bag), S_GO(0, h_rug_r), S_FACE(0, left),
    S_WAIT(1, 600), S_EMO(1, bang, 900), S_EXPR(1, wide, open), S_WAIT(1, 600), S_GO(1, h_rug_l), S_FACE(1, right),
    S_SYNC,
    S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_HOLD(0, none), S_DO(0, hug, 0, 2200), S_DO(1, hug, 0, 2200),
    S_EMO(0, hearts, 2200), S_EMO(1, hearts, 2200),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_HOLD(0, bag), S_GO(0, k_counter), S_PROP(0, P_BAG, 1),
    S_HOLD(0, none), S_FACE(0, left), S_DO(0, reach, 0, 900),
};
const char *const welcome_lines[] = {""};


// 6. The night fridge: role 0 sneaks to the fridge, the light catches them,
// role 1 comes too and they share a sandwich, then back to bed.
const Step night_fridge[] = {
    S_EXPR(0, open, flat), S_GO(0, k_fridge), S_FACE(0, left), S_PROP(0, P_FRIDGE, 1), S_EXPR(0, wide, o),
    S_EMO(0, bang, 900), S_DO(0, reach, 0, 1400), S_HOLD(0, toast), S_FACE(0, right), S_EXPR(0, happy, smile),
    S_DO(0, hold, 0, 900),
    S_WAIT(1, 2600), S_EMO(1, question, 1200), S_GO(1, k_table), S_FACE(1, left), S_EXPR(1, sad, pout),
    S_SYNC,
    S_SAY(1, 0, 1600), S_DO(1, hips, 0, 1600), S_DO(0, hold, 0, 1600),
    S_SYNC,
    S_EXPR(0, happy, smile), S_DO(0, hand_out, 0, 1100), S_HOLD(0, none), S_PROP(0, P_FRIDGE, 0),
    S_HOLD(1, toast), S_EXPR(1, happy, open), S_DO(1, hold, 30, 2200), S_EMO(1, heart, 1500),
    S_DO(0, stand, 0, 1100), S_EMO(0, hearts, 1500), S_DO(0, stand, 0, 1100),
    S_SYNC,
    S_HOLD(1, none), S_BED(0), S_BED(1),
};
const char *const night_fridge_lines[] = {"Поделишься?"};

// 7. The last slice: both reach for it, turn away in a huff, then share it.
const Step last_slice[] = {
    S_PROP(0, P_PIZZA, 1), S_GO(0, k_chair_l), S_GO(1, k_chair_r),
    S_SYNC,
    S_DO(0, sit_eat, 30, 2400), S_DO(1, sit_eat, 34, 2400),
    S_SYNC,
    S_EXPR(0, wide, o), S_EXPR(1, wide, o), S_EMO(0, bang, 900), S_EMO(1, bang, 900), S_DO(0, sit_side, 0, 1000),
    S_DO(1, sit_side, 0, 1000),
    S_SYNC,
    S_EXPR(0, sad, pout), S_EXPR(1, sad, pout), S_FACE(0, left), S_FACE(1, right), S_DO(0, sit_side, 0, 2000),
    S_DO(1, sit_side, 0, 2000),
    S_SYNC,
    S_FACE(0, right), S_EXPR(0, happy, smile), S_SAY(0, 0, 1800), S_PROP(0, P_PIZZA, 2), S_DO(0, sit_side, 0, 1800),
    S_FACE(1, left), S_EXPR(1, happy, smile), S_DO(1, sit_side, 0, 1800),
    S_SYNC,
    S_DO(0, sit_eat, 30, 3000), S_DO(1, sit_eat, 34, 3000), S_EMO(1, hearts, 1800), S_PROP(1, P_PIZZA, 0),
};
const char *const last_slice_lines[] = {"Пополам?"};

// 8. Washing up together: role 0 washes, role 1 blows foam, foam moustaches.
const Step foam_story[] = {
    S_GO(0, k_sink), S_FACE(0, back), S_PROP(0, P_FOAM, 1), S_DO(0, type, 20, 3600),
    S_WAIT(1, 1200), S_GO(1, k_counter), S_FACE(1, left), S_EXPR(1, wink, tongue), S_DO(1, reach, 0, 700),
    S_SYNC,
    S_FACE(0, front), S_HAT(0, 2), S_EXPR(0, wide, o), S_EMO(0, bang, 900), S_DO(0, stand, 0, 1000),
    S_DO(1, stand, 0, 1000),
    S_SYNC,
    S_EXPR(0, wink, grin), S_DO(0, reach, 0, 700), S_HAT(1, 2), S_EXPR(1, wide, o), S_DO(1, stand, 0, 700),
    S_SYNC,
    S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_SAY(1, 0, 1800), S_DO(0, cheer, 24, 2200), S_DO(1, cheer, 26, 2200),
    S_EMO(0, note, 2200),
    S_SYNC,
    S_HAT(0, 0), S_HAT(1, 0), S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_PROP(0, P_FOAM, 0),
    S_PROP(0, P_PLATES, 0), S_PROP(0, P_PANCAKE_LEFT, 0), S_DO(0, stand, 0, 600), S_DO(1, stand, 0, 600),
};
const char *const foam_lines[] = {"Усы тебе идут!"};

// 9. A film: popcorn, the sofa, one falls asleep, the other turns the lamp down.
const Step movie[] = {
    S_GO(0, k_stove), S_FACE(0, right), S_EMO(0, steam, 2000), S_DO(0, reach, 25, 2200), S_HOLD(0, plate),
    S_GO(0, h_sofa_l),
    S_GO(1, h_sofa_r), S_PROP(1, P_LAPTOP, 1), S_DO(1, sit, 0, 1200),
    S_SYNC,
    S_HOLD(0, none), S_DO(0, sit, 0, 2600), S_DO(1, sit, 0, 2600), S_EXPR(0, side_right, smile),
    S_SYNC,
    S_EXPR(1, closed, flat), S_DO(1, sit_lean, 0, 2000), S_EMO(1, zzz, 3000), S_DO(0, sit_lean, 0, 2000),
    S_SYNC,
    S_EXPR(0, happy, smile), S_SAY(0, 0, 1600), S_PROP(0, P_DIM, 1), S_DO(0, sit_lean, 0, 3000),
    S_EMO(0, heart, 1500), S_DO(1, sit_lean, 0, 3000),
};
const char *const movie_lines[] = {"Спи, досмотрю за двоих"};

// 10. Toothbrushes: they mimic each other in the mirror and laugh.
const Step brushes[] = {
    S_GO(0, b_brush_l), S_GO(1, b_brush_r),
    S_SYNC,
    S_FACE(0, right), S_FACE(1, left), S_HOLD(0, brush), S_HOLD(1, brush), S_DO(0, brush, 16, 2200),
    S_DO(1, brush, 18, 2200),
    S_SYNC,
    S_FACE(0, right), S_EXPR(0, wink, tongue), S_DO(0, shrug, 0, 900), S_FACE(1, left), S_DO(1, brush, 0, 900),
    S_SYNC,
    S_EXPR(1, wink, tongue), S_DO(1, shrug, 0, 900), S_DO(0, stand, 0, 900),
    S_SYNC,
    S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_SAY(0, 0, 1600), S_DO(0, cheer, 24, 1800),
    S_DO(1, cheer, 26, 1800), S_EMO(1, note, 1800),
    S_SYNC,
    S_HOLD(0, none), S_HOLD(1, none), S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 500),
    S_DO(1, stand, 0, 500),
};
const char *const brushes_lines[] = {"Ты дразнишься!"};

// 11. Singing in the shower: notes fly over the curtain, the other sings along
// with a hairbrush, a bow at the end.
const Step shower_song[] = {
    S_GO(0, b_shower), S_PROP(0, P_CURTAIN, 1), S_SHOW(0, 0), S_EMO(0, note, 9000), S_WAIT(0, 4000),
    S_WAIT(1, 1600), S_GO(1, b_mid), S_FACE(1, front), S_EXPR(1, wide, o), S_EMO(1, question, 1000), S_DO(1, stand, 0, 1000),
    S_HOLD(1, brush), S_EXPR(1, happy, open), S_DO(1, dance, 20, 3000), S_EMO(1, note, 3000),
    S_SYNC,
    S_PROP(0, P_CURTAIN, 0), S_SHOW(0, 1), S_FACE(0, front), S_EXPR(0, happy, grin), S_SAY(0, 0, 1600),
    S_DO(0, cheer, 0, 1600),
    S_EXPR(1, happy, open), S_DO(1, cheer, 26, 1600),
    S_SYNC,
    S_HOLD(1, none), S_DO(0, stand, 0, 500), S_DO(1, stand, 0, 500),
};
const char *const shower_lines[] = {"Браво! Бис!"};

// 12. The weekend walk: out of the door, back for the keys, out again.
const Step forgot_keys[] = {
    S_GO(0, h_front), S_GO(1, h_rug_r),
    S_SYNC,
    S_GO(0, out), S_GO(1, out),
    S_WAIT(0, 1500),
    S_SYNC,
    S_GO(0, h_front), S_EXPR(0, wide, o), S_EMO(0, bang, 900), S_GO(0, h_desk_side), S_DO(0, reach, 0, 900),
    S_HOLD(0, key), S_EXPR(0, happy, smile), S_SAY(0, 0, 1600), S_DO(0, hold, 0, 1600),
    S_SYNC,
    S_HOLD(0, none), S_GO(0, out),
};
const char *const keys_lines[] = {"Ключи забыли!"};

// 13. Morning exercise: stretches and jumps on the rug, one runs out of
// breath and sits down, the other laughs, a high five.
const Step exercise[] = {
    S_GO(0, h_rug_l), S_GO(1, h_rug_r),
    S_SYNC,
    S_FACE(0, front), S_FACE(1, front), S_DO(0, stretch, 0, 1600), S_DO(1, stretch, 0, 1600),
    S_SYNC,
    S_DO(0, jump, 12, 2160), S_DO(1, jump, 12, 2160),
    S_SYNC,
    S_DO(0, clap, 22, 1320), S_DO(1, clap, 22, 1320),
    S_SYNC,
    S_EXPR(1, dizzy, wobble), S_EMO(1, sweat, 1800), S_DO(1, sit_floor, 0, 1800),
    S_EXPR(0, happy, open), S_DO(0, laugh, 18, 1800),
    S_SYNC,
    S_EXPR(1, open, smile), S_DO(1, stand, 0, 300), S_GO(0, h_rug), S_FACE(0, right), S_FACE(1, left),
    S_EXPR(0, happy, open),
    S_EXPR(1, happy, open), S_SAY(0, 0, 1500), S_DO(0, high_five, 0, 1300), S_DO(1, high_five, 0, 1300),
    S_EMO(0, spark, 1300),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 400), S_DO(1, stand, 0, 400),
};
const char *const exercise_lines[] = {"Ещё круг?"};

// 14. Boo!: role 0 works at the desk, role 1 sneaks up and scares them; a
// jump, a sulk, then both laugh.
const Step boo[] = {
    S_GO(0, h_desk), S_PROP(0, P_LAPTOP, 1), S_DO(0, sit_type, 14, 4200),
    S_WAIT(1, 700), S_EXPR(1, wink, cat), S_GO(1, h_desk_side), S_FACE(1, left), S_DO(1, tickle, 40, 900),
    S_SYNC,
    S_EXPR(1, happy, grin), S_SAY(1, 0, 1200), S_DO(1, cheer, 0, 1200),
    S_EXPR(0, wide, o), S_EMO(0, bang, 900), S_HOP(0, 450), S_DO(0, sit, 0, 750),
    S_SYNC,
    S_EXPR(0, angry, pout), S_DO(0, sit, 0, 1500), S_EXPR(1, open, smile), S_DO(1, scratch, 30, 1500),
    S_SYNC,
    S_EXPR(0, happy, grin), S_EMO(0, hearts, 1800), S_HOP(0, 360), S_HOP(0, 360), S_DO(0, sit, 0, 1080),
    S_DO(1, laugh, 18, 1800),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, sit_type, 14, 600), S_DO(1, stand, 0, 600),
};
const char *const boo_lines[] = {"Бу!"};

// 15. A pillow fight by the bed before sleep; the blanket ends up a mess.
const Step pillow_fight[] = {
    S_GO(0, h_bed_edge), S_GO(1, h_desk_side),
    S_SYNC,
    S_FACE(0, right), S_FACE(1, left), S_HOLD(0, pillow), S_HOLD(1, pillow), S_EXPR(0, wink, grin), S_SAY(0, 0, 1300),
    S_DO(0, pillow_swing, 0, 1300), S_EXPR(1, wide, o), S_DO(1, stand, 0, 1300),
    S_SYNC,
    S_DO(0, pillow_swing, 22, 2400), S_EMO(1, bang, 700), S_EXPR(1, happy, grin), S_DO(1, pillow_swing, 26, 2400),
    S_EMO(0, spark, 2400),
    S_SYNC,
    S_HOLD(1, none), S_EXPR(1, dizzy, open), S_EMO(1, spark, 1000), S_DO(1, stand, 0, 1100), S_EXPR(0, happy, open),
    S_DO(0, cheer, 24, 1100),
    S_SYNC,
    S_HOLD(0, none), S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_DO(0, laugh, 18, 2000), S_DO(1, laugh, 20, 2000),
    S_EMO(0, hearts, 2000), S_PROP(0, P_BLANKET, 3),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 500), S_DO(1, stand, 0, 500),
};
const char *const pillow_lines[] = {"Защищайся!"};

// 16. Tickles: role 0 reads on the sofa, role 1 creeps up and tickles them
// until they laugh to tears, then sits down close.
const Step tickle[] = {
    S_GO(0, h_sofa_l), S_HOLD(0, book), S_DO(0, sit_read, 0, 3600),
    S_WAIT(1, 700), S_EXPR(1, wink, cat), S_GO(1, h_sofa_front), S_FACE(1, left), S_DO(1, stand, 0, 400),
    S_SYNC,
    S_SAY(1, 0, 1300), S_DO(1, tickle, 12, 2600),
    S_HOLD(0, none), S_EXPR(0, happy, grin), S_HOP(0, 380), S_HOP(0, 380), S_HOP(0, 380), S_DO(0, sit, 0, 1460),
    S_SYNC,
    S_SAY(0, 1, 1500), S_EXPR(0, teary, grin), S_HOP(0, 340), S_HOP(0, 340), S_HOP(0, 340), S_HOP(0, 340),
    S_DO(1, tickle, 12, 1360),
    S_SYNC,
    S_EXPR(1, happy, open), S_DO(1, laugh, 18, 1600), S_EXPR(0, happy, open), S_EMO(0, hearts, 1600),
    S_DO(0, sit, 0, 1600),
    S_SYNC,
    S_EXPR(1, open, smile), S_GO(1, h_sofa_r),
    S_SYNC,
    S_EXPR(0, happy, smile), S_EXPR(1, happy, smile), S_DO(0, sit_lean, 0, 2400), S_DO(1, sit_lean, 0, 2400),
    S_EMO(1, heart, 1600),
};
const char *const tickle_lines[] = {"Щекотка!", "Пощады!"};

// 17. Dancing in the kitchen: role 0 cooks to music, role 1 joins, they dance,
// jump and hug, and the cooking goes on.
const Step kitchen_dance[] = {
    S_GO(0, k_stove), S_FACE(0, right), S_HOLD(0, pan), S_EMO(0, note, 3000), S_DO(0, reach, 26, 3000),
    S_WAIT(1, 900), S_GO(1, k_counter), S_FACE(1, left), S_EXPR(1, happy, cat), S_DO(1, clap, 25, 1500),
    S_SYNC,
    S_HOLD(0, none), S_FACE(0, left), S_EXPR(0, happy, open), S_SAY(0, 0, 1400), S_DO(0, dance, 25, 3000),
    S_EMO(0, note, 3000), S_EXPR(1, happy, open), S_DO(1, dance, 27, 3000), S_EMO(1, note, 3000),
    S_SYNC,
    S_FACE(0, front), S_FACE(1, front), S_DO(0, jump, 12, 1440), S_DO(1, jump, 12, 1440),
    S_SYNC,
    S_FACE(0, left), S_FACE(1, right), S_DO(0, hug, 0, 1800), S_DO(1, hug, 0, 1800), S_EMO(0, hearts, 1800),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_FACE(0, right), S_HOLD(0, pan), S_DO(0, reach, 26, 800),
    S_DO(1, stand, 0, 800),
};
const char *const kitchen_dance_lines[] = {"Потанцуем?"};

// 18. Asleep on the sofa: both nod off, lean together; one wakes up, looks at
// the other with heart eyes and falls asleep again.
const Step sofa_nap[] = {
    S_GO(0, h_sofa_l), S_GO(1, h_sofa_r),
    S_SYNC,
    S_DO(0, sit, 0, 1500), S_DO(1, sit, 0, 1500),
    S_SYNC,
    S_DO(0, sit_doze, 70, 3500), S_EMO(0, zzz, 3500), S_EXPR(1, closed, yawn), S_DO(1, sit, 0, 1200),
    S_EXPR(1, closed, flat), S_DO(1, sit_doze, 80, 2300),
    S_SYNC,
    S_EXPR(0, closed, flat), S_EXPR(1, closed, flat), S_DO(0, sit_lean, 0, 4000), S_DO(1, sit_lean, 0, 4000),
    S_EMO(0, zzz, 4000), S_EMO(1, zzz, 4000),
    S_SYNC,
    S_EXPR(1, open, smile), S_DO(1, sit_lean, 0, 1200), S_EXPR(1, heart, cat), S_EMO(1, heart, 2000), S_SAY(1, 0, 1800),
    S_DO(1, sit_lean, 0, 2000), S_DO(0, sit_lean, 0, 3200),
    S_SYNC,
    S_EXPR(1, closed, smile), S_DO(0, sit_lean, 0, 3000), S_DO(1, sit_lean, 0, 3000), S_EMO(0, zzz, 3000),
};
const char *const sofa_nap_lines[] = {"Сопит так мило…"};

// 19. Coffee in bed: role 1 makes a cup and brings it to the sleepy role 0.
const Step coffee_bed[] = {
    S_BED(0), S_EXPR(0, closed, flat), S_EMO(0, zzz, 6500), S_DO(0, lie, 0, 6500),
    S_GO(1, k_stove), S_FACE(1, right), S_EMO(1, steam, 2000), S_DO(1, reach, 25, 2000), {1, HOLD, mug_of_0, 0, 0},
    S_GO(1, h_bed_edge), S_FACE(1, front),
    S_SYNC,
    S_SAY(1, 0, 1600), S_DO(1, hold, 0, 1600), S_EXPR(0, open, smile), S_DO(0, lie, 0, 800), S_EXPR(0, heart, cat),
    S_EMO(0, heart, 1500), S_DO(0, lie, 0, 800),
    S_SYNC,
    S_GO(0, h_desk_side), S_FACE(0, left), S_EXPR(0, happy, smile), S_DO(0, stand, 0, 300),
    S_SYNC,
    S_FACE(1, right), S_DO(1, hand_out, 0, 900), S_HOLD(1, none), {0, HOLD, mug_of_0, 0, 0}, S_EXPR(0, happy, open),
    S_DO(0, hold, 0, 900),
    S_SYNC,
    S_EMO(0, hearts, 2000), S_SAY(0, 1, 1600), S_DO(0, hold, 0, 2000), S_EXPR(1, happy, smile),
    S_DO(1, heart_hands, 0, 2000),
    S_SYNC,
    S_EXPR(0, closed, smile), S_EMO(0, steam, 2000), S_DO(0, hold, 0, 2000), S_EXPR(1, open, smile),
    S_DO(1, stand, 0, 2000),
};
const char *const coffee_bed_lines[] = {"Доброе утро, соня!", "Обожаю тебя!"};

// 20. A little quarrel: hands on hips, arms folded, backs turned; an air kiss
// melts it, tears, a hug.
const Step quarrel[] = {
    S_GO(0, h_rug_l), S_GO(1, h_rug_r),
    S_SYNC,
    S_EXPR(0, angry, pout), S_EXPR(1, angry, pout), S_EMO(0, bang, 900), S_DO(0, hips, 0, 1500), S_DO(1, hips, 0, 1500),
    S_SYNC,
    S_FACE(0, left), S_FACE(1, right), S_DO(0, cross_arms, 0, 2400), S_DO(1, cross_arms, 0, 2400),
    S_SYNC,
    S_EXPR(1, sad, wobble), S_FACE(1, front), S_DO(1, stand, 0, 800), S_FACE(1, left), S_EXPR(1, wink, kiss),
    S_DO(1, blow_kiss, 40, 1600), S_EMO(1, heart, 1600),
    S_DO(0, cross_arms, 0, 1600), S_FACE(0, right), S_EXPR(0, teary, wobble), S_DO(0, stand, 0, 800),
    S_SYNC,
    S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_SAY(0, 0, 1400), S_DO(0, hug, 0, 2400), S_DO(1, hug, 0, 2400),
    S_EMO(0, hearts, 2400), S_EMO(1, hearts, 2400),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 500), S_DO(1, stand, 0, 500),
};
const char *const quarrel_lines[] = {"Мир?"};

// 21. Dressing the tree (December 30): toys on the branches, the star on top,
// heart hands at the end.
const Step decorate_tree[] = {
    S_GO(0, h_tree), S_GO(1, h_rug_r),
    S_SYNC,
    S_FACE(0, right), S_EXPR(0, happy, smile), S_DO(0, reach, 30, 2400), S_EMO(0, spark, 1200),
    S_FACE(1, right), S_EXPR(1, happy, smile), S_DO(1, hand_out, 0, 2400),
    S_SYNC,
    S_FACE(0, left), S_EXPR(0, star, open), S_DO(0, stand, 0, 1600), S_SAY(1, 0, 1600), S_DO(1, hand_out, 0, 1600),
    S_SYNC,
    S_FACE(0, right), S_EXPR(0, happy, open), S_DO(0, jump, 12, 1440), S_EMO(0, spark, 1440), S_EXPR(1, happy, open),
    S_DO(1, clap, 22, 1440),
    S_SYNC,
    S_FACE(0, front), S_FACE(1, front), S_EXPR(0, happy, smile), S_EXPR(1, happy, smile), S_SAY(0, 1, 1800),
    S_DO(0, heart_hands, 0, 2200), S_DO(1, heart_hands, 0, 2200), S_EMO(0, hearts, 2200), S_EMO(1, hearts, 2200),
    S_SYNC,
    S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 500), S_DO(1, stand, 0, 500),
};
const char *const decorate_tree_lines[] = {"Звезду ставишь ты!", "Самая красивая ёлка"};

// 22. New Year (the first minutes of January 1): a countdown with mugs, the
// salute in the window, jumps, a hug, and they watch the sky together.
const Step new_year[] = {
    S_GO(0, h_rug_l), S_GO(1, h_rug_r), {0, HOLD, mug_of_0, 0, 0}, {1, HOLD, mug_of_1, 0, 0},
    S_SYNC,
    S_FACE(0, front), S_FACE(1, front), S_EXPR(0, wide, o), S_EXPR(1, wide, o), S_SAY(0, 0, 3000),
    S_DO(0, hold, 0, 3000), S_DO(1, hold, 0, 3000),
    S_SYNC,
    S_PROP(0, P_FIREWORKS, 1), S_HOLD(0, none), S_HOLD(1, none), S_EXPR(0, star, open), S_EXPR(1, star, open),
    S_SAY(1, 1, 2200), S_DO(0, jump, 12, 2160), S_DO(1, jump, 12, 2160), S_EMO(0, spark, 2160), S_EMO(1, spark, 2160),
    S_SYNC,
    S_FACE(0, right), S_FACE(1, left), S_EXPR(0, happy, smile), S_EXPR(1, happy, smile), S_DO(0, hug, 0, 2600),
    S_DO(1, hug, 0, 2600), S_EMO(0, hearts, 2600), S_EMO(1, hearts, 2600),
    S_SYNC,
    S_FACE(0, back), S_FACE(1, back), S_SAY(0, 2, 2400), S_DO(0, stand, 0, 5000), S_DO(1, stand, 0, 5000),
    S_SYNC,
    S_PROP(0, P_FIREWORKS, 0),
};
const char *const new_year_lines[] = {"Три… два… один…", "С Новым годом!", "Пусть год будет нашим"};

// 23. Valentine's Day (February 14): a present for the one on the sofa, heart
// eyes, and they sit close.
const Step valentine[] = {
    S_GO(1, h_sofa_l), S_HOLD(1, book), S_DO(1, sit_read, 0, 3000),
    S_WAIT(0, 600), S_HOLD(0, gift), S_EXPR(0, happy, cat), S_GO(0, h_sofa_front), S_FACE(0, left),
    S_SYNC,
    S_SAY(0, 0, 2000), S_DO(0, hand_out, 0, 2000), S_HOLD(1, none), S_EXPR(1, wide, o), S_EMO(1, bang, 800),
    S_DO(1, sit, 0, 800), S_EXPR(1, heart, cat), S_EMO(1, hearts, 2400), S_DO(1, sit, 0, 1200),
    S_SYNC,
    S_HOLD(0, none), S_HOLD(1, gift), S_EXPR(0, happy, smile), S_DO(0, heart_hands, 0, 1800), S_SAY(1, 1, 1800),
    S_DO(1, sit, 0, 1800),
    S_SYNC,
    S_GO(0, h_sofa_r),
    S_SYNC,
    S_HOLD(1, none), S_EXPR(0, closed, smile), S_EXPR(1, closed, smile), S_DO(0, sit_lean, 0, 3000),
    S_DO(1, sit_lean, 0, 3000), S_EMO(0, heart, 2000),
};
const char *const valentine_lines[] = {"С Днём влюблённых!", "Люблю тебя"};

// 24. March 8: Igor (role 0) brings Sofa flowers.
const Step march8[] = {
    S_GO(1, h_rug_l), S_FACE(1, front), S_DO(1, stand, 0, 2600),
    S_WAIT(0, 500), S_HOLD(0, flowers), S_EXPR(0, happy, smile), S_GO(0, h_rug_r), S_FACE(0, left),
    S_SYNC,
    S_FACE(1, right), S_SAY(0, 0, 2000), S_DO(0, hand_out, 0, 2000), S_EXPR(1, star, open), S_EMO(1, spark, 1000),
    S_DO(1, stand, 0, 2000),
    S_SYNC,
    S_HOLD(0, none), S_HOLD(1, flowers), S_EXPR(1, heart, cat), S_EMO(1, hearts, 2200), S_DO(1, hold, 0, 2200),
    S_EXPR(0, happy, smile), S_DO(0, stand, 0, 2200),
    S_SYNC,
    S_SAY(1, 1, 1600), S_DO(0, hug, 0, 2400), S_DO(1, hug, 0, 2400), S_EMO(0, hearts, 2400),
    S_SYNC,
    S_HOLD(1, none), S_EXPR(0, open, smile), S_EXPR(1, open, smile), S_DO(0, stand, 0, 500), S_DO(1, stand, 0, 500),
};
const char *const march8_lines[] = {"С 8 Марта, родная!", "Какие красивые!"};

// Sofa catches Igor with the toast and decides to split it with him.
const Step toast_thief[] = {
    S_GO(0, k_stove), S_FACE(0, right), S_HOLD(0, pan), S_DO(0, reach, 24, 1800),
    S_GO(1, k_table), S_FACE(1, right), S_HOLD(1, toast), S_DO(1, hold, 0, 1800), S_SYNC,
    S_HOLD(0, none), S_FACE(0, left), S_EXPR(0, wide, o),
    S_SAY(0, 0, 2200), S_DO(0, point, 0, 2200), S_DO(1, hold, 0, 2200), S_SYNC,
    S_EXPR(1, wink, grin), S_SAY(1, 1, 2400), S_DO(1, hand_out, 0, 2400), S_WAIT(0, 2400), S_SYNC,
    S_HOLD(0, toast_half), S_HOLD(1, toast_half), S_EXPR(0, happy, smile),
    S_SAY(0, 2, 2400), S_DO(0, hold, 0, 2400), S_DO(1, hold, 0, 2400), S_SYNC,
    S_EMO(0, heart, 1600), S_DO(0, laugh, 22, 1800), S_DO(1, laugh, 20, 1800),
};
const char *const toast_thief_lines[] = {"Это мой тост?", "Я его спас!", "Тогда пополам."};

const Step lost_phone[] = {
    S_GO(0, h_sofa_show_l), S_FACE(0, right), S_DO(0, reach, 20, 1500),
    S_GO(1, h_sofa_show_r), S_FACE(1, left), S_HOLD(1, phone), S_DO(1, think, 0, 1500), S_SYNC,
    S_SAY(1, 0, 2600), S_DO(1, hold, 0, 2600), S_DO(0, think, 0, 2600), S_SYNC,
    S_SAY(0, 1, 2300), S_DO(0, point, 0, 2300), S_EXPR(1, wide, o), S_DO(1, hold, 0, 2300), S_SYNC,
    S_FACE(1, front), S_DO(1, phone_call, 20, 900), S_WAIT(0, 900), S_SYNC,
    S_EXPR(1, happy, grin), S_SAY(1, 2, 2300), S_DO(1, hold, 0, 2300), S_DO(0, laugh, 20, 2300), S_SYNC,
    S_HOLD(1, none), S_FACE(0, front), S_DO(0, laugh, 20, 1800), S_DO(1, laugh, 24, 1800),
};
const char *const lost_phone_lines[] = {"Где мой телефон?", "А в руке что?", "А. Нашёлся."};

const Step floor_picnic[] = {
    S_GO(0, k_counter), {0, HOLD, mug_of_0, 0, 0}, S_GO(0, h_rug_l),
    S_GO(1, k_table), {1, HOLD, mug_of_1, 0, 0}, S_GO(1, h_rug_r), S_SYNC,
    S_FACE(0, front), S_FACE(1, front), S_HOLD(0, none), S_HOLD(1, none),
    S_PROP(0, P_PICNIC, 1), S_SAY(0, 0, 2200), S_DO(0, sit_floor, 0, 2200), S_DO(1, sit_floor, 0, 2200), S_SYNC,
    S_HOLD(1, book), S_SAY(1, 1, 2400), S_DO(1, sit_floor, 0, 2400), S_DO(0, sit_floor, 0, 2400), S_SYNC,
    S_GO(0, h_picnic_near), S_FACE(0, front), S_EXPR(0, side_right, smile), S_SAY(0, 2, 2400),
    S_DO(0, sit_floor, 0, 2400), S_WAIT(1, 3200), S_SYNC,
    S_EMO(1, heart, 1600), S_DO(1, sit_floor, 0, 6500), S_DO(0, sit_floor, 0, 6500),
};
const char *const floor_picnic_lines[] = {"Ужин на ковре?", "Почитаем вместе?", "Только вслух."};

const Step rain_window[] = {
    S_PROP(0, P_RAIN, 1), S_GO(0, h_window), S_FACE(0, back), S_DO(0, stand, 0, 1700),
    S_GO(1, h_bed_edge), S_HOLD(1, folded_blanket), S_GO(1, h_sofa_show_r), S_SYNC,
    S_FACE(0, right), S_FACE(1, left), S_SAY(0, 0, 2300), S_DO(0, stand, 0, 2300), S_DO(1, hold, 0, 2300), S_SYNC,
    S_SAY(1, 1, 2500), S_DO(1, hold, 0, 2500), S_DO(0, stand, 0, 2500), S_SYNC,
    S_GO(0, h_sofa_l), S_GO(1, h_sofa_r), S_SYNC, S_FACE(0, front), S_FACE(1, front),
    S_HOLD(1, none), S_PROP(1, P_SOFA_THROW, 1), S_SAY(0, 2, 2400),
    S_DO(0, sit_lean, 0, 2400), S_DO(1, sit_lean, 0, 2400), S_SYNC,
    S_EMO(1, heart, 1800), S_DO(0, sit_lean, 0, 8500), S_DO(1, sit_lean, 0, 8500),
};
const char *const rain_window_lines[] = {"Слышишь дождь?", "Я принёс плед.", "Так уютно."};
const char *const rain_window_sofa_lines[] = {"Слышишь дождь?", "Я принесла плед.", "Так уютно."};

const Step missing_dessert[] = {
    S_GO(0, k_fridge), S_PROP(0, P_FRIDGE, 1), S_FACE(0, left), S_DO(0, reach, 0, 2000),
    S_GO(1, k_table), S_FACE(1, front), S_HAT(1, 3), S_DO(1, stand, 0, 2000), S_SYNC,
    S_PROP(0, P_FRIDGE, 0), S_HOLD(0, plate), S_FACE(0, right), S_SAY(0, 0, 2400),
    S_DO(0, hold, 0, 2400), S_DO(1, stand, 0, 2400), S_SYNC,
    S_EXPR(1, wide, o), S_SAY(1, 1, 2200), S_DO(1, shrug, 0, 2200), S_WAIT(0, 2200), S_SYNC,
    S_SAY(0, 2, 2500), S_DO(0, hold, 0, 2500), S_DO(1, facepalm, 0, 2500), S_SYNC,
    S_HAT(1, 0), S_FACE(0, front), S_SAY(1, 3, 2400),
    S_DO(1, laugh, 18, 2400), S_DO(0, laugh, 20, 2400),
};
const char *const missing_dessert_lines[] = {"Где десерт?", "Сам исчез.", "А крошка на щеке?", "Улика!"};

struct Story {
    Room room;
    const char *name;
    const Step *steps;
    int count;
    const char *const *lines;
    const char *doing[2];
};

#define STORY(room, name, arr, lines, d0, d1) {room, name, arr, static_cast<int>(sizeof(arr) / sizeof(arr[0])), lines, {d0, d1}}
const Story stories[] = {
    STORY(kitchen, "breakfast", breakfast, breakfast_lines, "готовит завтрак", "завтракает"),
    STORY(hall, "work_tea", work_tea, work_tea_lines, "работает", "несёт чай"),
    STORY(bath, "busy_bath", busy_bath, busy_bath_lines, "заперлись в ванной", "ждёт очередь"),
    STORY(hall, "blanket", blanket, blanket_lines, "тянет одеяло", "не отдаёт одеяло"),
    STORY(hall, "welcome", welcome, welcome_lines, "вернулись домой", "встречает"),
    STORY(kitchen, "night_fridge", night_fridge, night_fridge_lines, "крадётся к холодильнику", "застукала"),
    STORY(kitchen, "last_slice", last_slice, last_slice_lines, "делит пиццу", "делит пиццу"),
    STORY(kitchen, "foam", foam_story, foam_lines, "моет посуду", "пускает пену"),
    STORY(hall, "movie", movie, movie_lines, "смотрит кино", "спит на плече"),
    STORY(bath, "brushes", brushes, brushes_lines, "чистит зубы", "дразнится в зеркале"),
    STORY(bath, "shower_song", shower_song, shower_lines, "поёт в душе", "подпевает"),
    STORY(hall, "forgot_keys", forgot_keys, keys_lines, "ищет ключи", "ждёт у двери"),
    STORY(hall, "exercise", exercise, exercise_lines, "делает зарядку", "делает зарядку"),
    STORY(hall, "boo", boo, boo_lines, "работает", "крадётся"),
    STORY(hall, "pillow_fight", pillow_fight, pillow_lines, "дерётся подушками", "дерётся подушками"),
    STORY(hall, "tickle", tickle, tickle_lines, "хохочет", "щекочет"),
    STORY(kitchen, "kitchen_dance", kitchen_dance, kitchen_dance_lines, "танцует на кухне", "танцует на кухне"),
    STORY(hall, "sofa_nap", sofa_nap, sofa_nap_lines, "дремлет на диване", "дремлет на диване"),
    STORY(hall, "coffee_bed", coffee_bed, coffee_bed_lines, "просыпается", "несёт кофе в постель"),
    STORY(hall, "quarrel", quarrel, quarrel_lines, "дуется", "мирится"),
    STORY(hall, "decorate_tree", decorate_tree, decorate_tree_lines, "наряжает ёлку", "подаёт игрушки"),
    STORY(hall, "new_year", new_year, new_year_lines, "встречает Новый год", "встречает Новый год"),
    STORY(hall, "valentine", valentine, valentine_lines, "дарит валентинку", "получает подарок"),
    STORY(hall, "march8", march8, march8_lines, "дарит цветы", "получает цветы"),
    STORY(kitchen, "toast_thief", toast_thief, toast_thief_lines, "делит тост", "утащил тост"),
    STORY(hall, "lost_phone", lost_phone, lost_phone_lines, "ищет телефон", "держит телефон"),
    STORY(hall, "floor_picnic", floor_picnic, floor_picnic_lines, "устроились на ковре", "читает вслух"),
    STORY(hall, "rain_window", rain_window, rain_window_lines, "смотрит на дождь", "несёт плед"),
    STORY(kitchen, "missing_dessert", missing_dessert, missing_dessert_lines, "ищет десерт", "прячет крошку"),
};

// --------------------------------------------------------------------------
// Commands: role 0 is the hero who was asked, role 1 the other one.
#define S_GOP(w) {w, GOP, 0, 0, 0}
#define S_FACEP(w) {w, FACEP, 0, 0, 0}
#define S_KEEP(w, ms) {w, DO, keep_pose, 0, ms}

const Step cmd_kiss[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_EXPR(0, happy, smile), S_SAY(0, 0, 2200), S_DO(0, hug, 0, 1700), S_EMO(0, hearts, 2000),
    S_EXPR(1, happy, smile), S_KEEP(1, 400), S_EMO(1, heart, 1800), S_KEEP(1, 1300),
    S_SYNC,
    S_DO(0, stand, 0, 700), S_KEEP(1, 700),
};
const Step cmd_hug[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_EXPR(0, closed, smile), S_SAY(0, 0, 2400), S_DO(0, hug, 0, 2400), S_EMO(0, hearts, 2400),
    S_EXPR(1, closed, smile), S_EMO(1, hearts, 2400), S_KEEP(1, 2400),
    S_SYNC,
    S_EXPR(0, happy, smile), S_DO(0, stand, 0, 600), S_EXPR(1, happy, smile), S_KEEP(1, 600),
};
const Step cmd_tea[] = {
    S_GO(0, k_stove), S_FACE(0, right), S_EMO(0, steam, 2400), S_DO(0, reach, 25, 2600),
    {0, HOLD, mug_of_1, 0, 0}, S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_SAY(0, 0, 2200), S_DO(0, hand_out, 0, 1100), S_HOLD(0, none), S_EXPR(0, happy, smile), S_DO(0, stand, 0, 900),
    S_EXPR(1, happy, smile), S_KEEP(1, 900), S_EMO(1, heart, 1500), S_KEEP(1, 1100),
};
const Step cmd_tidy[] = {
    S_GO(0, k_sink), S_FACE(0, back), S_PROP(0, P_FOAM, 1), S_DO(0, type, 20, 4200), S_EMO(0, drop, 1500),
    S_PROP(0, P_PLATES, 0), S_PROP(0, P_PANCAKE_LEFT, 0), S_PROP(0, P_FOAM, 0), S_FACE(0, front),
    S_EXPR(0, happy, open), S_SAY(0, 0, 2000), S_DO(0, cheer, 24, 1200), S_EMO(0, spark, 1200),
    S_EXPR(0, open, smile), S_DO(0, stand, 0, 600),
    S_KEEP(1, 100),
};
const Step cmd_dance[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_FACE(0, front), S_EXPR(0, happy, open), S_SAY(0, 0, 2000), S_DO(0, dance, 22, 3200), S_EMO(0, note, 3200),
    S_EXPR(1, happy, open), S_KEEP(1, 1200), S_EMO(1, note, 2000), S_KEEP(1, 2000),
    S_SYNC,
    S_EXPR(0, happy, smile), S_DO(0, stand, 0, 500), S_EXPR(1, open, smile), S_KEEP(1, 500),
};
const Step cmd_joke[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_FACE(0, front), S_EXPR(0, wink, tongue), S_SAY(0, 0, 2200), S_DO(0, shrug, 0, 900), S_DO(0, dance, 14, 1500),
    S_KEEP(1, 2400),
    S_SYNC,
    S_EXPR(1, happy, open), S_SAY(1, 1, 1600), S_EMO(1, note, 1600), S_KEEP(1, 1600),
    S_EXPR(0, happy, grin), S_DO(0, cheer, 26, 1600),
    S_SYNC,
    S_EXPR(0, open, smile), S_DO(0, stand, 0, 400), S_EXPR(1, open, smile), S_KEEP(1, 400),
};
const Step cmd_tickle[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_EXPR(0, wink, cat), S_SAY(0, 0, 1800), S_DO(0, tickle, 12, 2520),
    S_KEEP(1, 400), S_EXPR(1, happy, grin), S_HOP(1, 350), S_HOP(1, 350), S_EXPR(1, teary, grin), S_HOP(1, 350),
    S_HOP(1, 350), S_HOP(1, 350), S_KEEP(1, 370),
    S_SYNC,
    S_EXPR(0, happy, open), S_DO(0, laugh, 18, 1600), S_EXPR(1, happy, open), S_SAY(1, 1, 1600), S_EMO(1, hearts, 1600),
    S_KEEP(1, 1600),
    S_SYNC,
    S_EXPR(0, open, smile), S_DO(0, stand, 0, 400), S_EXPR(1, open, smile), S_KEEP(1, 400),
};
const Step cmd_heart[] = {
    S_GOP(0), S_FACEP(0), S_FACEP(1),
    S_SYNC,
    S_FACE(0, front), S_SAY(0, 0, 2000), S_DO(0, heart_hands, 0, 2000), S_EMO(0, heart, 2000),
    S_FACEP(0), S_DO(0, blow_kiss, 40, 1600),
    S_KEEP(1, 900), S_EXPR(1, heart, cat), S_EMO(1, hearts, 2200), S_KEEP(1, 2700),
    S_SYNC,
    S_EXPR(0, open, smile), S_DO(0, stand, 0, 400), S_EXPR(1, happy, smile), S_KEEP(1, 400),
};

// Fifteen one-minute steps (a step lasts at most 65 s).
#define MINUTES_15(step) step, step, step, step, step, step, step, step, step, step, step, step, step, step, step

const Step cmd_walk[] = {
    S_EXPR(0, happy, open), S_EXPR(1, happy, open), S_GO(0, h_front), S_GO(1, h_rug_r),
    S_SYNC,
    S_SAY(0, 0, 1800), S_DO(0, cheer, 24, 1200), S_DO(1, cheer, 26, 1200), S_EMO(1, hearts, 1500),
    S_SYNC,
    S_GO(0, out), S_GO(1, out),
    S_SYNC,
    MINUTES_15(S_WAIT(0, 60000)), MINUTES_15(S_WAIT(1, 60000)),
};
const Step cmd_tea_call[] = {
    S_GO(0, k_chair_l), S_GO(1, k_chair_r), S_HOLD(0, mug_s), S_HOLD(1, mug_i),
    S_SYNC,
    S_EXPR(0, happy, smile), S_EXPR(1, happy, smile), S_SAY(0, 0, 2000), S_EMO(0, steam, 2500), S_EMO(1, hearts, 2000),
    MINUTES_15(S_DO(0, sit_eat, 40, 60000)), MINUTES_15(S_DO(1, sit_eat, 46, 60000)),
};

struct CommandInfo {
    const Step *steps;
    int count;
    bool needs_partner;
    const char *title;
    const char *done[2];      // «поцеловала» / «поцеловал»
    const char *object[2];    // whom: «Игоря» / «Софу»
    const char *lines[2][3];  // what the hero says, Sofa's and Igor's
};
#define CMD(arr, partner, title, d0, d1, o0, o1, ...) \
    {arr, static_cast<int>(sizeof(arr) / sizeof(arr[0])), partner, title, {d0, d1}, {o0, o1}, __VA_ARGS__}
const CommandInfo commands[command_count] = {
    CMD(cmd_kiss, true, "Поцеловать", "поцеловала", "поцеловал", "Игоря", "Софу",
        {{"Чмок!", "Люблю тебя", "Мой хороший"}, {"Чмок!", "Люблю тебя", "Моя хорошая"}}),
    CMD(cmd_hug, true, "Обнять", "обняла", "обнял", "Игоря", "Софу",
        {{"Иди ко мне", "Обнимашки!", "Скучала"}, {"Иди ко мне", "Обнимашки!", "Скучал"}}),
    CMD(cmd_tea, true, "Чай", "принесла чай", "принёс чай", "Игорю", "Софе",
        {{"Твой чай", "Осторожно, горячо", "С мёдом, как любишь"}, {"Твой чай", "Осторожно, горячо", "С лимоном, как любишь"}}),
    CMD(cmd_tidy, false, "Убрать", "навела порядок", "навёл порядок", "", "",
        {{"Порядок!", "Блестит!", "Готово"}, {"Порядок!", "Блестит!", "Готово"}}),
    CMD(cmd_dance, true, "Танец", "танцует для", "танцует для", "Игоря", "Софы",
        {{"Потанцуем?", "Это наш танец", "Ля-ля-ля"}, {"Потанцуем?", "Это наш танец", "Ля-ля-ля"}}),
    CMD(cmd_joke, true, "Рассмешить", "смешит", "смешит", "Игоря", "Софу",
        {{"Смотри, я пингвин!", "Угадай, кто я?", "Бе-бе-бе"}, {"Смотри, я пингвин!", "Угадай, кто я?", "Бе-бе-бе"}}),
    CMD(cmd_walk, true, "Гулять", "гуляет с", "гуляет с", "Игорем", "Софой",
        {{"Пошли гулять!", "Держи меня за руку", "Под фонарями"}, {"Пошли гулять!", "Держи меня за руку", "Под фонарями"}}),
    CMD(cmd_tea_call, true, "Чай и созвон", "пьёт чай с", "пьёт чай с", "Игорем", "Софой",
        {{"Рассказывай, как день?", "Чай остыл, а мы болтаем", "Я соскучилась"},
         {"Рассказывай, как день?", "Чай остыл, а мы болтаем", "Я соскучился"}}),
    CMD(cmd_tickle, true, "Пощекотать", "щекочет", "щекочет", "Игоря", "Софу",
        {{"Щекотка!", "Попался!", "Ути-пути"}, {"Щекотка!", "Попалась!", "Ути-пути"}}),
    CMD(cmd_heart, true, "Сердечко", "показала сердечко", "показал сердечко", "Игорю", "Софе",
        {{"Ты моё сердце", "Люблю-люблю", "Это тебе"}, {"Ты моё сердце", "Люблю-люблю", "Это тебе"}}),
};
const char *const laugh_lines[] = {"Ха-ха!", "Ну ты даёшь", "Хи-хи"};

enum StoryId { st_breakfast, st_work_tea, st_busy_bath, st_blanket, st_welcome, st_night_fridge, st_last_slice,
               st_foam, st_movie, st_brushes, st_shower_song, st_forgot_keys, st_exercise, st_boo, st_pillow_fight,
               st_tickle, st_kitchen_dance, st_sofa_nap, st_coffee_bed, st_quarrel, st_decorate_tree, st_new_year,
               st_valentine, st_march8, st_toast_thief, st_lost_phone, st_floor_picnic, st_rain_window,
               st_missing_dessert, st_count };
static_assert(sizeof(stories) / sizeof(*stories) == st_count);

// --------------------------------------------------------------------------
// Activities: long stretches with small moves chosen per 6 seconds.
enum Act : uint8_t {
    a_sleep, a_work, a_read, a_away, a_tea, a_tidy, a_phone, a_cook, a_sofa, a_brush, a_shower, a_dress, a_plants,
    a_exercise, a_nap, a_call, a_dance, a_floor,
    a_count
};
const char *const act_doing[a_count] = {"спит", "работает", "читает", "не дома", "пьёт чай у окна", "моет посуду",
                                        "листает телефон", "готовит", "отдыхает на диване", "чистит зубы",
                                        "моется в душе", "собирается", "поливает цветок", "делает зарядку",
                                        "дремлет на диване", "болтает по телефону", "танцует под музыку",
                                        "сидит на ковре"};
const char *const act_doing_igor[a_count] = {"спит", "работает", "читает", "не дома", "пьёт чай у окна", "моет посуду",
                                             "листает телефон", "готовит", "отдыхает на диване", "чистит зубы",
                                             "моется в душе", "собирается", "поливает цветок", "делает зарядку",
                                             "дремлет на диване", "болтает по телефону", "танцует под музыку",
                                             "сидит на ковре"};

Spot act_spot(Act act, int who, int partner_act) {
    switch (act) {
        case a_sleep: return who == 0 ? Spot::h_bed_l : Spot::h_bed_r;
        case a_work: return Spot::h_desk;
        case a_read: return partner_act == a_read && who == 1 ? Spot::h_sofa_r : Spot::h_sofa_l;
        case a_away: return Spot::out;
        case a_tea: return Spot::k_window;
        case a_tidy: return Spot::k_sink;
        case a_phone: return partner_act == a_phone && who == 1 ? Spot::h_sofa_r : Spot::h_bed_edge;
        case a_cook: return Spot::k_stove;
        case a_sofa: return who == 0 ? Spot::h_sofa_l : Spot::h_sofa_r;
        case a_brush: return who == 0 ? Spot::b_brush_l : Spot::b_brush_r;
        case a_shower: return Spot::b_shower;
        case a_dress: return Spot::h_window;
        case a_plants: return Spot::h_lamp;
        case a_exercise:
        case a_dance: return who == 0 ? Spot::h_rug_l : Spot::h_rug_r;
        case a_nap: return partner_act == a_nap || partner_act == a_sofa ? (who == 0 ? Spot::h_sofa_l : Spot::h_sofa_r)
                                                                          : Spot::h_sofa_l;
        case a_call: return Spot::h_lamp;
        case a_floor: return who == 0 ? Spot::h_rug_l : Spot::h_rug_r;
        default: return Spot::h_rug;
    }
}

// --------------------------------------------------------------------------
// The day plan: slots with the same boundaries for both heroes. A slot runs a
// shared story first (if any) and then each hero's activity.
struct Slot {
    int32_t start, end;       // seconds since local midnight
    int8_t story;             // StoryId or -1
    uint8_t swap;             // story role 0 is Igor when set
    uint8_t act[2];
    Pos start_pos[2];         // where each hero is when the slot begins
    uint8_t pj_start[2];
};

constexpr int max_slots = 48;

struct Plan {
    bool valid = false;
    int64_t day = 0;
    uint32_t seed = 0;
    Config config;
    int count = 0;
    Slot slots[max_slots];
    int8_t used_stories[st_count];
};

struct Planner {
    Plan &p;
    uint32_t h;
    int n_rand = 0;
    uint32_t rnd(uint32_t m) { return m ? hash3(h, static_cast<uint32_t>(++n_rand), 77) % m : 0; }
    bool fresh(int story) const { return !p.used_stories[story]; }
    void add(int start, int end, int story, bool swap, Act s, Act i) {
        if (end <= start || p.count >= max_slots) return;
        if (p.count && p.slots[p.count - 1].end != start) start = p.slots[p.count - 1].end;
        if (end <= start) return;
        Slot &slot = p.slots[p.count++];
        slot.start = start;
        slot.end = end;
        slot.story = static_cast<int8_t>(story);
        slot.swap = swap;
        slot.act[0] = s;
        slot.act[1] = i;
        if (story >= 0) p.used_stories[story] = 1;
    }
};

const Act fillers_home[] = {a_read, a_tea, a_phone, a_tidy, a_plants, a_read, a_sofa, a_call, a_floor, a_dance, a_nap};
// Daytime stories for days at home (one of them now and then).
const int8_t day_stories[] = {st_tickle, st_quarrel, st_boo, st_kitchen_dance, st_sofa_nap, st_exercise};

void build_plan(Plan &p, int64_t day, int weekday, const Config &c) {
    p = Plan();
    p.valid = true;
    p.day = day;
    p.seed = c.seed;
    p.config = c;
    std::memset(p.used_stories, 0, sizeof(p.used_stories));
    Planner pl{p, hash3(c.seed, static_cast<uint32_t>(day), 1)};
    const bool weekend = weekday >= 5;
    const int doy = clock_from_local(day * 86400).day_of_year;   // 0 is January 1, 363 December 30
    const int wake = (weekend ? c.wake_weekend : c.wake_weekday) * 60 + static_cast<int>(pl.rnd(20 * 60)) - 600;
    // On December 31 nobody goes to bed before midnight.
    const int usual_bed = c.bedtime * 60 + static_cast<int>(pl.rnd(30 * 60)) - 900;
    const int bed = doy == 364 ? 24 * 3600 : usual_bed;
    const bool blanket_day = pl.rnd(3) != 0;
    const bool swap_morning = pl.rnd(2);
    const int day_end = 24 * 3600;

    // Night and morning. The New Year comes first on January 1; some nights
    // someone sneaks to the fridge.
    if (doy == 0) {
        pl.add(0, 1500, st_new_year, pl.rnd(2), a_sleep, a_sleep);
    } else if (pl.rnd(3) == 0) {
        const int at = (90 + static_cast<int>(pl.rnd(90))) * 60;
        pl.add(0, at, -1, false, a_sleep, a_sleep);
        pl.add(at, at + 1200, st_night_fridge, pl.rnd(2), a_sleep, a_sleep);
    }
    if (blanket_day) {
        pl.add(0, wake - 120, -1, false, a_sleep, a_sleep);
        pl.add(wake - 120, wake + 600, st_blanket, swap_morning, a_sleep, a_sleep);
    } else {
        pl.add(0, wake + 300, -1, false, a_sleep, a_sleep);
    }
    // Both brush after getting up. Coffee or a quiet breakfast follows.
    const bool first_bath = pl.rnd(2);
    int t = p.slots[p.count - 1].end;
    pl.add(t, t + 120, st_brushes, first_bath, a_phone, a_phone);
    const int coffee_start = t + 120;
    if (pl.rnd(weekend ? 2 : 6) == 0) {
        const bool sleeper_igor = pl.rnd(2);
        pl.add(coffee_start, t + 900, st_coffee_bed, sleeper_igor,
               sleeper_igor ? a_tea : a_read, sleeper_igor ? a_read : a_tea);
    } else {
        pl.add(coffee_start, t + 900, -1, false,
               first_bath ? a_read : a_tea, first_bath ? a_tea : a_read);
    }
    t += 900;
    const bool breakfast_day = pl.rnd(5) != 0;
    const bool cook_is_igor = pl.rnd(3) != 0;
    if (breakfast_day) {
        pl.add(t, t + 1500, st_breakfast, cook_is_igor, a_tidy, a_read);
        if (cook_is_igor) {
            p.slots[p.count - 1].act[0] = a_read;
            p.slots[p.count - 1].act[1] = a_tidy;
        }
    } else {
        pl.add(t, t + 1500, -1, false, a_tea, a_cook);
    }
    t += 1500;
    // Take turns using the single shower. The other gets dressed in the hall.
    pl.add(t, t + 45, -1, false, first_bath ? a_shower : a_dress, first_bath ? a_dress : a_shower);
    pl.add(t + 45, t + 90, -1, false, first_bath ? a_dress : a_shower, first_bath ? a_shower : a_dress);
    const bool bath_morning = pl.rnd(2);
    if (bath_morning) {
        pl.add(t + 90, t + 900, st_busy_bath, pl.rnd(2), a_dress, a_read);
    } else if (pl.rnd(2)) {
        pl.add(t + 90, t + 900, st_shower_song, pl.rnd(2), a_read, a_dress);
    } else {
        pl.add(t + 90, t + 900, -1, false, a_read, a_dress);
    }
    t += 900;
    // Exercise: together on some mornings, alone on others.
    if (pl.rnd(weekend ? 2 : 5) == 0) {
        pl.add(t, t + 900, st_exercise, pl.rnd(2), a_tea, a_read);
        t += 900;
    } else if (pl.rnd(4) == 0) {
        const bool igor = pl.rnd(2);
        pl.add(t, t + 900, -1, false, igor ? a_tea : a_exercise, igor ? a_exercise : a_tea);
        t += 900;
    }

    // The day.
    const int evening = (18 * 60 + static_cast<int>(pl.rnd(50))) * 60;
    if (!weekend) {
        const int kind = c.igor_at_home_weekdays ? 0 : static_cast<int>(pl.rnd(3));
        // 0: Sofa away, Igor at the desk; 1: Igor away, Sofa at the desk; 2: both home.
        const int worker = kind == 0 ? 1 : kind == 1 ? 0 : static_cast<int>(pl.rnd(2));
        const int other = 1 - worker;
        Act acts[2];
        acts[worker] = a_work;
        acts[other] = kind == 2 ? a_read : a_away;
        const int lunch = (13 * 60 + static_cast<int>(pl.rnd(40))) * 60;
        if (kind == 2) {
            // Tea comes to the desk once, late morning or after lunch.
            const int tea_at = pl.rnd(2) ? (11 * 60 + static_cast<int>(pl.rnd(60))) * 60 : lunch + 3600 + static_cast<int>(pl.rnd(5400));
            int cursor = t;
            while (cursor < evening) {
                const int next = cursor + 1800 + static_cast<int>(pl.rnd(1800));
                const int stop = next > evening ? evening : next;
                if (tea_at >= cursor && tea_at < stop && !p.used_stories[st_work_tea] && !p.used_stories[st_boo]) {
                    pl.add(cursor, tea_at, -1, false, acts[0], acts[1]);
                    Act after[2];
                    after[worker] = a_work;
                    after[other] = a_read;
                    pl.add(tea_at, stop, pl.rnd(2) ? st_boo : st_work_tea, worker == 1, after[0], after[1]);
                } else if (cursor < lunch && stop > lunch) {
                    pl.add(cursor, lunch, -1, false, acts[0], acts[1]);
                    pl.add(lunch, lunch + 2400, -1, false, worker == 0 ? a_tea : a_cook, worker == 0 ? a_cook : a_tea);
                    pl.add(lunch + 2400, stop, -1, false, acts[0], acts[1]);
                } else {
                    Act s = acts[0], i = acts[1];
                    if (other == 0) s = fillers_home[pl.rnd(sizeof(fillers_home))];
                    else i = fillers_home[pl.rnd(sizeof(fillers_home))];
                    pl.add(cursor, stop, -1, false, s, i);
                }
                cursor = stop;
            }
            t = evening;
        } else {
            pl.add(t, lunch, -1, false, acts[0], acts[1]);
            Act l[2];
            l[worker] = a_cook;
            l[other] = a_away;
            pl.add(lunch, lunch + 2400, -1, false, l[0], l[1]);
            pl.add(lunch + 2400, evening, -1, false, acts[0], acts[1]);
            // Coming home in the evening.
            Act a[2];
            a[other] = a_tidy;
            a[worker] = a_read;
            pl.add(evening, evening + 1200, st_welcome, other == 1, a[0], a[1]);
            t = evening + 1200;
        }
    } else {
        // Weekend: slow day at home, sometimes a walk together.
        const bool walk = pl.rnd(2);
        const int walk_at = (13 * 60 + static_cast<int>(pl.rnd(120))) * 60;
        int cursor = t;
        Act last[2] = {a_count, a_count};
        while (cursor < evening) {
            const int next = cursor + 1500 + static_cast<int>(pl.rnd(2700));
            int stop = next > evening ? evening : next;
            if (walk && cursor <= walk_at && stop > walk_at) {
                pl.add(cursor, walk_at, -1, false, a_sofa, a_sofa);
                pl.add(walk_at, walk_at + 5400, st_forgot_keys, pl.rnd(2), a_away, a_away);
                const int back = walk_at + 5400;
                pl.add(back, back + 900, -1, false, a_tea, a_cook);
                cursor = back + 900;
                continue;
            }
            Act s, i;
            int story = -1;
            if (pl.rnd(3) == 0) {
                const int pick = day_stories[pl.rnd(sizeof(day_stories))];
                if (pl.fresh(pick)) story = pick;
            }
            if (pl.rnd(3) == 0) {
                s = i = a_sofa;
            } else {
                const auto both_ok = [](Act a) { return a == a_read || a == a_sofa || a == a_dance || a == a_floor || a == a_nap; };
                do s = fillers_home[pl.rnd(sizeof(fillers_home))]; while (s == last[0]);
                do i = fillers_home[pl.rnd(sizeof(fillers_home))]; while (i == last[1] || (i == s && !both_ok(s)));
            }
            if (story >= 0) {
                last[0] = s;
                last[1] = i;
                pl.add(cursor, stop, story, pl.rnd(2), s, i);
                cursor = stop;
                continue;
            }
            last[0] = s;
            last[1] = i;
            pl.add(cursor, stop, -1, false, s, i);
            cursor = stop;
        }
        t = cursor;
    }

    // A rotating selection keeps the same evening from always leaving one hero at the stove.
    constexpr int dinner_stories[] = {st_toast_thief, st_lost_phone, st_floor_picnic, st_rain_window, st_missing_dessert};
    const unsigned evening_hash = hash3(c.seed, static_cast<uint32_t>(day), 215);
    const unsigned dinner_pick = (static_cast<uint32_t>(day) + c.seed % 5) % 5;
    auto swapped = [&](int story) { return story != st_toast_thief && (evening_hash & 1); };
    const bool cook_igor = ((static_cast<uint32_t>(day) + c.seed) & 1) != 0;
    const int scene_at = t + 540 + static_cast<int>(evening_hash % 540);
    const Act kitchen_help = (evening_hash & 2) ? a_tea : a_tidy;
    pl.add(t, scene_at, pl.rnd(4) == 0 && pl.fresh(st_kitchen_dance) ? st_kitchen_dance : -1, cook_igor,
           cook_igor ? kitchen_help : a_cook, cook_igor ? a_cook : kitchen_help);
    const int dinner_story = dinner_stories[dinner_pick];
    pl.add(scene_at, t + 2700, dinner_story, swapped(dinner_story),
           dinner_story == st_floor_picnic ? a_floor : a_tea,
           dinner_story == st_floor_picnic ? a_floor : a_read);
    t += 2700;
    // Dinner: sometimes a fight for the last slice, sometimes foam at the sink.
    const int dinner = static_cast<int>(pl.rnd(3));
    if (dinner == 0) {
        pl.add(t, t + 1500, st_last_slice, pl.rnd(2), a_tidy, a_sofa);
        t += 1500;
    } else if (dinner == 1) {
        pl.add(t, t + 1200, st_foam, pl.rnd(2), a_sofa, a_sofa);
        t += 1200;
    } else if (pl.rnd(3) == 0 && pl.fresh(st_quarrel)) {
        pl.add(t, t + 1200, st_quarrel, pl.rnd(2), a_sofa, a_sofa);
        t += 1200;
    }
    // The sofa together; some evenings a film.
    // Dated evenings: the tree on December 30, a valentine on February 14,
    // flowers for Sofa on March 8.
    if (doy == 363) {
        pl.add(t, t + 1500, st_decorate_tree, pl.rnd(2), a_sofa, a_sofa);
        t += 1500;
    } else if (doy == 44) {
        pl.add(t, t + 1500, st_valentine, pl.rnd(2), a_sofa, a_sofa);
        t += 1500;
    } else if (doy == 66) {
        pl.add(t, t + 1500, st_march8, true, a_sofa, a_sofa);
        t += 1500;
    }
    const int sofa_evening = static_cast<int>(pl.rnd(5));
    if (evening_hash % 3 == 0) {
        const int story = dinner_stories[(dinner_pick + 2 + (evening_hash >> 5) % 3) % 5];
        pl.add(t, bed - 2400, story, swapped(story), a_read, a_floor);
    } else if (sofa_evening <= 1) {
        pl.add(t, bed - 2400, st_movie, pl.rnd(2), a_sofa, a_sofa);
    } else if (sofa_evening == 2 && pl.fresh(st_tickle)) {
        pl.add(t, bed - 2400, st_tickle, pl.rnd(2), a_sofa, a_sofa);
    } else if (sofa_evening == 3 && pl.fresh(st_sofa_nap)) {
        pl.add(t, bed - 2400, st_sofa_nap, pl.rnd(2), a_nap, a_nap);
    } else {
        pl.add(t, bed - 2400, -1, false, a_sofa, pl.rnd(3) == 0 ? a_call : a_sofa);
    }
    // Evening hygiene also runs on New Year's Eve, before the late night.
    if (!p.used_stories[st_busy_bath] && doy != 364) {
        pl.add(bed - 2400, bed - 1200, st_busy_bath, pl.rnd(2), a_read, a_phone);
    } else {
        pl.add(bed - 2400, bed - 1200, -1, false, a_sofa, a_sofa);
    }
    pl.add(bed - 1200, bed - 1080, st_brushes, pl.rnd(2), a_phone, a_phone);
    if (doy == 364) {
        pl.add(bed - 1080, day_end, -1, false, a_sofa, a_sofa);
    } else {
        const int pillow_story = pl.rnd(3) == 0 ? st_pillow_fight : -1;
        pl.add(bed - 1080, bed, pillow_story, pl.rnd(2), a_phone, a_phone);
        pl.add(bed, day_end, -1, false, a_sleep, a_sleep);
    }
    if (p.count) p.slots[p.count - 1].end = day_end;

    // Where everyone is at the start of each slot, and pyjamas.
    // January 1 starts on the sofa where the old year ended.
    Pos at[2] = {pos_of(doy == 0 ? Spot::h_sofa_l : Spot::h_bed_l), pos_of(doy == 0 ? Spot::h_sofa_r : Spot::h_bed_r)};
    for (int i = 0; i < p.count; ++i) {
        Slot &s = p.slots[i];
        for (int w = 0; w < 2; ++w) {
            s.start_pos[w] = at[w];
            // Pyjamas in the morning and before bed; not for the New Year's night.
            const bool morning = s.start < wake + 1800 && !(doy == 0 && i == 0);
            s.pj_start[w] = morning || (doy != 364 && s.start >= bed - 1500);
        }
        for (int w = 0; w < 2; ++w) at[w] = pos_of(act_spot(static_cast<Act>(s.act[w]), w, s.act[1 - w]));
    }
}

// --------------------------------------------------------------------------
// Evaluating a story at a moment.
struct Sim {
    uint32_t clock = 0;
    Pos pos{hall, 0, 0};
    ActorDraw d;
    bool visible = true;
    Emote emote = Emote::none;
    uint32_t emote_at = 0, emote_ms = 0;
    uint8_t hat = 0;
    bool done = false;     // state at t captured
    ActorDraw at_t;
    Pos pos_t{hall, 0, 0};
    bool visible_t = true;
    uint8_t hat_t = 0;
    uint8_t last_op = DO;
    uint32_t pose_started = 0;
    uint16_t frame10 = 0;
};

void apply_walk(Sim &s, const Seg &seg, uint32_t into) {
    const int x = seg.x0 + (seg.x1 - seg.x0) * static_cast<int>(into) / static_cast<int>(seg.ms ? seg.ms : 1);
    const int y = seg.y0 + (seg.y1 - seg.y0) * static_cast<int>(into) / static_cast<int>(seg.ms ? seg.ms : 1);
    s.at_t = s.d;
    s.at_t.x = x;
    s.at_t.y = y;
    s.at_t.pose = Pose::walk;
    s.at_t.frame = static_cast<int>(into / 125);
    // Mostly towards the viewer or away: walk facing front or back.
    const int dx = seg.x1 - seg.x0, dy = seg.y1 - seg.y0;
    if (dx != 0 && std::abs(dy) <= 2 * std::abs(dx)) s.at_t.face = dx > 0 ? Face::right : Face::left;
    else s.at_t.face = dy < 0 ? Face::back : Face::front;
    s.pos_t = {seg.room, x, y};
    s.visible_t = !seg.hidden;
    s.hat_t = s.hat;
    s.done = true;
}

struct StoryEval {
    uint32_t length = 0;
    Sim sim[2];
    Props props;
    Bubble bubble;
};

void set_prop(Props &p, uint8_t id, uint8_t v, int sofa_role) {
    switch (id) {
        case P_PLATES: p.plates = v; break;
        case P_PANCAKE_LEFT: p.pancake_left = v; break;
        case P_PANCAKE_PAN: p.pancake_in_pan = v; break;
        case P_MUG_DESK: p.mug_desk = v; break;
        case P_LAPTOP: p.laptop_on = v; break;
        case P_BLANKET:
            if (v == side_of_0 || v == side_of_1) {
                const int role = v - side_of_0;
                p.blanket = role == sofa_role ? 1 : 2;
            } else {
                p.blanket = v;
            }
            break;
        case P_TOILET: p.toilet_closed = v; break;
        case P_CURTAIN: p.curtain_closed = v; break;
        case P_BAG: p.bag_kitchen = v; break;
        case P_BOOK: p.book_sofa = v; break;
        case P_FOAM: p.foam = v; break;
        case P_PIZZA: p.pizza = v; break;
        case P_DIM: p.dim = v; break;
        case P_FRIDGE: p.fridge_open = v; break;
        case P_FIREWORKS: p.fireworks = v; break;
        case P_RAIN: p.rain = v; break;
        case P_PICNIC: p.picnic_cups = v; break;
        case P_SOFA_THROW: p.sofa_throw = v; break;
    }
}

struct Script {
    const Step *steps;
    int count;
    const char *const *lines;
};

// Where a hero stands to reach the other one: beside them on the floor.
Pos beside(const Pos &other, const Pos &me) {
    Pos p = other;
    if (other.room == hall && other.y < 80) return pos_of(Spot::h_bed_edge);  // in bed
    const bool left = me.x < other.x ? true : other.x > 120 ? true : other.x < 30 ? false : me.x <= other.x;
    p.x = other.x + (left ? -15 : 15);
    if (p.y < 94) p.y = 96;  // sitting on the sofa or at the desk: stand in front
    if (p.x < 12) p.x = 12;
    if (p.x > 143) p.x = 143;
    return p;
}

// Runs a script from the given start positions up to `t` (ms). With t beyond
// the end it yields the final state and the length. init: the heroes' poses
// at the start (by hero), or nullptr.
void eval_steps(const Script &st, bool swap, const Pos start[2], const bool pj[2], const ActorDraw *init,
                uint32_t t, StoryEval &e) {
    e = StoryEval();
    const int who_of_role[2] = {swap ? 1 : 0, swap ? 0 : 1};
    const int sofa_role = swap ? 1 : 0;
    for (int r = 0; r < 2; ++r) {
        Sim &s = e.sim[r];
        const Pos &from = start[who_of_role[r]];  // start positions are per hero, not per role
        s.pos = from;
        s.d.who = who_of_role[r] ? Who::igor : Who::sofa;
        s.d.x = from.x;
        s.d.y = from.y;
        s.d.pyjamas = pj[who_of_role[r]];
        s.visible = from.room != outside;
        if (init) {
            const ActorDraw &d0 = init[who_of_role[r]];
            s.d.pose = d0.pose == Pose::walk ? Pose::stand : d0.pose;
            s.d.face = d0.face;
            s.d.item = d0.item;
            s.d.eyes = d0.eyes;
            s.d.mouth = d0.mouth;
            s.d.x = d0.x;
            s.d.y = d0.y;
        }
        // Already in bed: keep lying.
        if (from.room == hall && from.y < 80) s.d.pose = Pose::lie;
    }
    const Pos role_start[2] = {e.sim[0].pos, e.sim[1].pos};
    uint32_t toss_at = 0, toss_ms = 0;
    int toss_x0 = 0, toss_y0 = 0, toss_x1 = 0, toss_y1 = 0;
    for (int i = 0; i < st.count; ++i) {
        const Step &step = st.steps[i];
        if (step.op == SYNC) {
            const uint32_t m = e.sim[0].clock > e.sim[1].clock ? e.sim[0].clock : e.sim[1].clock;
            for (auto &s : e.sim) {
                if (!s.done && t >= s.clock && t < m) {
                    s.at_t = s.d;
                    s.at_t.frame = s.frame10 ? static_cast<int>((t - s.pose_started) / (s.frame10 * 10u)) : 0;
                    s.pos_t = s.pos;
                    s.visible_t = s.visible;
                    s.hat_t = s.hat;
                    s.done = true;
                }
                s.clock = m;
            }
            continue;
        }
        Sim &s = e.sim[step.who];
        const int who = who_of_role[step.who];
        switch (step.op) {
            case GO: {
                Spot target = static_cast<Spot>(step.a);
                if (step.a == own_bed) target = who == 0 ? Spot::h_bed_l : Spot::h_bed_r;
                const Pos to = pos_of(target);
                if (s.d.pose == Pose::lie && target != Spot::h_bed_l && target != Spot::h_bed_r) {
                    // Get out of bed by the edge first.
                    s.pos = pos_of(Spot::h_bed_edge);
                    s.d.pose = Pose::stand;
                }
                Seg segs[8];
                const int n = path(s.pos, to, segs);
                for (int k = 0; k < n; ++k) {
                    if (!s.done && t >= s.clock && t < s.clock + segs[k].ms) {
                        apply_walk(s, segs[k], t - s.clock);
                        if (segs[k].front) e.props.front_open = true;
                    }
                    s.clock += segs[k].ms;
                }
                s.pos = to;
                s.d.x = to.x;
                s.d.y = to.y;
                s.d.face = info(target).face;
                s.visible = to.room != outside;
                if (target == Spot::h_bed_l || target == Spot::h_bed_r) s.d.pose = Pose::lie;
                else if (target == Spot::h_sofa_l || target == Spot::h_sofa_r || target == Spot::h_desk) s.d.pose = Pose::sit;
                else if (target == Spot::k_chair_l || target == Spot::k_chair_r) s.d.pose = Pose::sit_side;
                else s.d.pose = Pose::stand;
                s.frame10 = 0;
                s.pose_started = s.clock;
                break;
            }
            case GOP:
            case FACEP: {
                const Pos other = role_start[1 - step.who];
                if (step.op == FACEP) {
                    if (s.d.pose != Pose::lie &&
                        !(pose_seated(s.d.pose) && s.d.pose != Pose::sit_side && s.d.pose != Pose::sit_eat))
                        s.d.face = other.x > s.pos.x ? Face::right : Face::left;
                    break;
                }
                const Pos to = beside(other, s.pos);
                if (s.d.pose == Pose::lie) {
                    s.pos = pos_of(Spot::h_bed_edge);
                    s.d.pose = Pose::stand;
                }
                Seg segs[8];
                const int n = path(s.pos, to, segs);
                for (int k = 0; k < n; ++k) {
                    if (!s.done && t >= s.clock && t < s.clock + segs[k].ms) apply_walk(s, segs[k], t - s.clock);
                    s.clock += segs[k].ms;
                }
                s.pos = to;
                s.d.x = to.x;
                s.d.y = to.y;
                s.d.pose = Pose::stand;
                s.d.face = other.x > to.x ? Face::right : Face::left;
                s.frame10 = 0;
                s.pose_started = s.clock;
                break;
            }
            case DO:
                if (step.a != keep_pose) s.d.pose = static_cast<Pose>(step.a);
                s.frame10 = step.b;
                s.pose_started = s.clock;
                if (!s.done && t >= s.clock && t < s.clock + step.ms) {
                    s.at_t = s.d;
                    s.at_t.frame = step.b ? static_cast<int>((t - s.clock) / (step.b * 10u)) : 0;
                    s.pos_t = s.pos;
                    s.visible_t = s.visible;
                    s.hat_t = s.hat;
                    s.done = true;
                }
                s.clock += step.ms;
                break;
            case HOP:
                if (!s.done && t >= s.clock && t < s.clock + step.ms) {
                    s.at_t = s.d;
                    const uint32_t k = (t - s.clock) * 1000 / step.ms;
                    s.at_t.lift = static_cast<int>(k * (1000 - k) * 8 / 250000);
                    s.pos_t = s.pos;
                    s.visible_t = s.visible;
                    s.hat_t = s.hat;
                    s.done = true;
                }
                s.clock += step.ms;
                break;
            case WAIT:
                if (!s.done && t >= s.clock && t < s.clock + step.ms) {
                    s.at_t = s.d;
                    s.at_t.frame = s.frame10 ? static_cast<int>((t - s.pose_started) / (s.frame10 * 10u)) : 0;
                    s.pos_t = s.pos;
                    s.visible_t = s.visible;
                    s.hat_t = s.hat;
                    s.done = true;
                }
                s.clock += step.ms;
                break;
            case FACE:
                s.d.face = static_cast<Face>(step.a);
                break;
            case EXPR:
                s.d.eyes = static_cast<Eyes>(step.a);
                s.d.mouth = static_cast<Mouth>(step.b);
                break;
            case HOLD:
                if (step.a == mug_of_0) s.d.item = who_of_role[0] == 0 ? Item::mug_s : Item::mug_i;
                else if (step.a == mug_of_1) s.d.item = who_of_role[1] == 0 ? Item::mug_s : Item::mug_i;
                else s.d.item = static_cast<Item>(step.a);
                break;
            case EMOTE:
                if (t >= s.clock) {
                    s.emote = static_cast<Emote>(step.a);
                    s.emote_at = s.clock;
                    s.emote_ms = step.ms;
                }
                break;
            case SAY:
                if (t >= s.clock && t < s.clock + step.ms) {
                    e.bubble.who = who;
                    e.bubble.text = st.lines[step.a];
                    e.bubble.age = t - s.clock;
                    e.bubble.length = step.ms;
                }
                break;
            case PROP:
                if (t >= s.clock) set_prop(e.props, step.a, step.b, sofa_role);
                break;
            case SHOW:
                s.visible = step.a;
                break;
            case HAT:
                s.hat = step.a;
                break;
            case TOSS: {
                toss_at = s.clock;
                toss_ms = step.ms;
                toss_x0 = s.pos.x + (s.d.face == Face::left ? -6 : 6);
                toss_y0 = s.pos.y - 22;
                toss_x1 = info(static_cast<Spot>(step.a)).x;
                toss_y1 = info(static_cast<Spot>(step.a)).y - step.b;
                break;
            }
        }
    }
    uint32_t end = 0;
    for (auto &s : e.sim) {
        if (s.clock > end) end = s.clock;
    }
    (void)role_start;
    e.length = end;
    for (auto &s : e.sim) {
        if (!s.done) {
            s.at_t = s.d;
            s.at_t.frame = s.frame10 ? static_cast<int>((t - s.pose_started) / (s.frame10 * 10u)) : 0;
            s.pos_t = s.pos;
            s.visible_t = s.visible;
            s.hat_t = s.hat;
            s.done = true;
        }
    }
    if (toss_ms && t >= toss_at && t < toss_at + toss_ms) {
        const int k = static_cast<int>((t - toss_at) * 1000 / toss_ms);
        e.props.flying = true;
        e.props.fly_x = toss_x0 + (toss_x1 - toss_x0) * k / 1000;
        e.props.fly_y = toss_y0 + (toss_y1 - toss_y0) * k / 1000 - 30 * k * (1000 - k) / 250000;
    }
}

void eval_story(int id, bool swap, const Pos start[2], const bool pj[2], uint32_t t, StoryEval &e) {
    const Story &st = stories[id];
    const char *const *lines = id == st_rain_window && swap ? rain_window_sofa_lines : st.lines;
    eval_steps(Script{st.steps, st.count, lines}, swap, start, pj, nullptr, t, e);
}

// --------------------------------------------------------------------------
// An activity at `ms` since the hero arrived.
void eval_activity(Act act, int who, int partner_act, uint32_t slot_hash, uint32_t ms, Hero &h, Props &props,
                   uint32_t abs_ms) {
    ActorDraw &d = h.draw;
    const Spot spot = act_spot(act, who, partner_act);
    const SpotInfo &si = info(spot);
    d.x = si.x;
    d.y = si.y;
    d.face = si.face;
    d.pose = Pose::stand;
    d.eyes = Eyes::open;
    d.mouth = Mouth::smile;
    d.item = Item::none;
    h.room = si.room;
    h.visible = si.room != outside;
    h.doing = who == 0 ? act_doing[act] : act_doing_igor[act];
    const uint32_t slot = ms / 6000;
    const uint32_t in = ms % 6000;
    const uint32_t r = hash3(slot_hash, slot, static_cast<uint32_t>(who) + 11) % 100;
    // Getting up from a seat for a moment: the feet go down to the floor.
    auto stand_up = [&](Pose pose) {
        d.pose = pose;
        // The desk chair is already behind the front edge of the tabletop.
        // Standing here raises the torso without stepping forward.
        if (spot == Spot::h_desk) d.y -= 2;
        else d.y += 6;
        d.face = Face::front;
    };
    const bool early = in < 2600;   // gestures fill the first part of a window
    switch (act) {
        case a_sleep:
            d.pose = Pose::lie;
            d.eyes = Eyes::closed;
            d.mouth = r < 10 ? Mouth::o : Mouth::flat;
            if (r > 80) d.face = who == 0 ? Face::right : Face::left;  // turned to the other
            if (r >= 70 && r < 76 && in < 3000) {
                d.mouth = Mouth::cat;                 // a sweet dream about the other
                h.emote = Emote::heart;
                h.emote_age = in;
            } else if ((ms / 1000 + who * 4) % 9 < 3) {
                h.emote = Emote::zzz;
                h.emote_age = (ms + who * 4000) % 9000;
            }
            break;
        case a_work:
            props.laptop_on = true;
            d.pose = Pose::sit_type;
            d.frame = static_cast<int>(abs_ms / 140);
            if (r < 10) {
                d.pose = Pose::sit;
                d.eyes = Eyes::side_right;
                d.mouth = Mouth::flat;
            } else if (r < 18 && early) {
                stand_up(Pose::stretch);
                d.eyes = Eyes::closed;
                d.mouth = Mouth::o;
            } else if (r < 26) {
                d.pose = Pose::sit;
                d.item = who == 0 ? Item::mug_s : Item::mug_i;
                d.eyes = Eyes::closed;
            } else if (r < 33) {
                stand_up(Pose::phone_call);       // a work call
                d.item = Item::phone;
                d.frame = static_cast<int>(abs_ms / 400);
            } else if (r < 38) {
                d.pose = Pose::sit_doze;          // after lunch
                d.frame = static_cast<int>(abs_ms / 700);
            } else if (r < 42 && early) {
                stand_up(Pose::yawn);
            } else if (r < 46 && early) {
                stand_up(Pose::facepalm);         // a bug in the code
                h.emote = Emote::sweat;
                h.emote_age = in;
            } else if (r < 50) {
                d.pose = Pose::sit;
                d.eyes = Eyes::star;              // it works!
                d.mouth = Mouth::open;
            }
            break;
        case a_read:
            d.pose = Pose::sit_read;
            d.item = Item::book;
            d.eyes = r < 30 ? Eyes::side_left : Eyes::open;
            d.frame = in < 400 && r % 3 == 0 ? 1 : 0;
            if (r >= 70 && r < 78) {
                d.pose = Pose::sit_doze;          // fell asleep over the book
                d.item = Item::none;
                d.frame = static_cast<int>(abs_ms / 800);
                props.book_sofa = true;
                if (in > 1500) {
                    h.emote = Emote::zzz;
                    h.emote_age = in - 1500;
                }
            } else if (r >= 78 && r < 84) {
                d.eyes = Eyes::star;              // the exciting part
                d.mouth = Mouth::o;
            } else if (r >= 84 && r < 88) {
                d.eyes = Eyes::teary;             // the sad part
                d.mouth = Mouth::wobble;
            } else if (r > 88) {
                d.eyes = Eyes::happy;
                d.mouth = Mouth::open;
            }
            break;
        case a_tea:
            d.pose = Pose::hold;
            d.item = who == 0 ? Item::mug_s : Item::mug_i;
            if (r < 40) d.face = Face::back;
            else d.face = Face::front;
            if (in < 2200 && r % 2) {
                h.emote = Emote::steam;
                h.emote_age = in;
            }
            if (r >= 60 && r < 68 && early) {
                d.pose = Pose::yawn;
                d.item = Item::none;
                d.face = Face::front;
            } else if (r >= 68 && r < 76) {
                d.face = Face::front;
                d.eyes = Eyes::closed;           // a slow sip
                d.mouth = Mouth::cat;
            } else if (r >= 76 && r < 82 && early) {
                d.pose = Pose::think;
                d.item = Item::none;
                d.face = Face::front;
                d.frame = static_cast<int>(abs_ms / 700);
            }
            break;
        case a_tidy:
            d.pose = Pose::type;
            d.frame = static_cast<int>(abs_ms / 220);
            props.foam = true;
            props.plates = 0;
            props.pancake_left = false;
            if (r > 80) {
                d.face = Face::front;
                d.pose = Pose::stand;
                d.mouth = Mouth::open;
                h.emote = Emote::note;
                h.emote_age = in;
            } else if (r >= 70 && early) {
                d.face = Face::front;
                d.pose = Pose::dance;            // a song on the radio
                d.frame = static_cast<int>(abs_ms / 260);
                h.emote = Emote::note;
                h.emote_age = in;
            } else if (r >= 64 && early) {
                d.face = Face::front;
                d.pose = Pose::facepalm;         // dropped a spoon
                h.emote = Emote::bang;
                h.emote_age = in;
            }
            break;
        case a_phone:
            d.pose = Pose::sit_read;
            d.item = Item::phone;
            d.eyes = Eyes::closed;
            if (r > 75) {
                d.eyes = Eyes::happy;
                d.mouth = Mouth::open;
            } else if (r >= 60) {
                d.eyes = Eyes::heart;            // photos of the two of them
                d.mouth = Mouth::cat;
                if (in < 2500) {
                    h.emote = Emote::heart;
                    h.emote_age = in;
                }
            } else if (r >= 52) {
                d.eyes = Eyes::happy;            // a funny video
                d.mouth = static_cast<int>(abs_ms / 300) % 2 ? Mouth::grin : Mouth::open;
                d.lift = static_cast<int>(abs_ms / 300) % 2;
            } else if (r >= 46) {
                d.pose = Pose::sit_doze;
                d.item = Item::none;
                d.frame = static_cast<int>(abs_ms / 800);
            }
            break;
        case a_cook:
            d.pose = Pose::reach;
            d.item = Item::pan;
            d.frame = static_cast<int>(abs_ms / 260);
            props.pan_on_stove = false;
            if (in < 2500) {
                h.emote = Emote::steam;
                h.emote_age = in;
            }
            if (r > 85) {
                d.face = Face::front;
                d.pose = Pose::stand;
                d.item = Item::none;
                d.eyes = Eyes::happy;
                props.pan_on_stove = true;
            } else if (r >= 75) {
                d.face = Face::front;            // a taste: delicious
                d.pose = Pose::stand;
                d.item = Item::none;
                d.eyes = Eyes::star;
                d.mouth = Mouth::tongue;
                props.pan_on_stove = true;
            } else if (r >= 68 && early) {
                d.pose = Pose::dance;
                d.item = Item::none;
                d.face = Face::front;
                d.frame = static_cast<int>(abs_ms / 260);
                h.emote = Emote::note;
                h.emote_age = in;
                props.pan_on_stove = true;
            }
            break;
        case a_sofa:
            d.pose = partner_act == a_sofa && r < 45 ? Pose::sit_lean : Pose::sit;
            d.eyes = r > 70 ? Eyes::happy : Eyes::open;
            if (partner_act == a_sofa && r >= 18 && r < 34 && in >= 700 && in < 2200)
                d.eyes = who == 0 ? Eyes::side_right : Eyes::side_left;
            d.mouth = r > 85 ? Mouth::open : Mouth::smile;
            if (partner_act == a_sofa && r > 92) {
                h.emote = Emote::heart;
                h.emote_age = in;
            } else if (r >= 45 && r < 53) {
                d.pose = Pose::sit_doze;
                d.frame = static_cast<int>(abs_ms / 800);
                if (in > 1200) {
                    h.emote = Emote::zzz;
                    h.emote_age = in - 1200;
                }
            } else if (r >= 53 && r < 58 && partner_act == a_sofa) {
                d.eyes = Eyes::heart;            // looks at the other
                d.mouth = Mouth::cat;
            } else if (r >= 58 && r < 63) {
                d.eyes = Eyes::closed;
                d.mouth = Mouth::yawn;
            }
            props.laptop_on = props.laptop_on || (partner_act == a_sofa);
            break;
        case a_brush:
            d.pose = Pose::brush;
            d.frame = static_cast<int>(abs_ms / 160);
            d.item = Item::brush;
            d.face = who == 0 ? Face::right : Face::left;
            d.mouth = Mouth::open;
            break;
        case a_shower:
            props.curtain_closed = true;
            h.visible = false;
            if (r >= 85 && in < 2500) {
                h.emote = Emote::note;
                h.emote_age = in;
            }
            break;
        case a_dress:
            if (r < 30) {
                d.pose = Pose::stretch;
                d.face = Face::front;
            } else if (r < 50) {
                d.face = Face::back;
            } else if (r < 65) {
                // A twirl in front of the window: front, side, back, side.
                static const Face twirl[4] = {Face::front, Face::right, Face::back, Face::left};
                d.face = twirl[(abs_ms / 260) % 4];
                d.eyes = Eyes::happy;
            } else if (r < 80) {
                d.pose = Pose::think;
                d.face = Face::front;
                d.frame = static_cast<int>(abs_ms / 700);
            } else if (r < 90) {
                d.pose = Pose::hips;
                d.face = Face::front;
                d.eyes = Eyes::star;
                d.mouth = Mouth::grin;
            } else {
                d.face = Face::back;
            }
            break;
        case a_plants:
            d.pose = Pose::reach;
            d.face = Face::right;
            if (in < 1500) {
                h.emote = Emote::drop;
                h.emote_age = in;
            }
            if (r > 85 && early) {
                d.pose = Pose::clap;             // a new leaf
                d.face = Face::front;
                d.frame = static_cast<int>(abs_ms / 220);
                h.emote = Emote::spark;
                h.emote_age = in;
            }
            break;
        case a_exercise: {
            d.face = Face::front;
            const int kind = static_cast<int>(slot % 4 + r) % 5;
            if (kind == 0) {
                d.pose = Pose::jump;
                d.frame = static_cast<int>(abs_ms / 120);
            } else if (kind == 1) {
                d.pose = (abs_ms / 700) % 2 ? Pose::stretch : Pose::stand;
            } else if (kind == 2) {
                d.pose = Pose::clap;
                d.frame = static_cast<int>(abs_ms / 220);
            } else if (kind == 3) {
                d.pose = Pose::cheer;            // arm circles
                d.frame = static_cast<int>(abs_ms / 300);
            } else {
                d.pose = Pose::sit_floor;        // a rest
                d.mouth = Mouth::o;
                h.emote = Emote::sweat;
                h.emote_age = in;
            }
            break;
        }
        case a_nap:
            d.pose = partner_act == a_nap ? Pose::sit_lean : Pose::sit_doze;
            d.eyes = Eyes::closed;
            d.mouth = r % 3 ? Mouth::flat : Mouth::o;
            d.frame = static_cast<int>(abs_ms / 900);
            if ((ms / 1000 + who * 3) % 8 < 3) {
                h.emote = Emote::zzz;
                h.emote_age = (ms + who * 3000) % 8000;
            }
            if (r > 90 && in < 1500) {
                d.pose = Pose::sit;                // wakes for a second and smiles
                d.eyes = Eyes::happy;
                d.mouth = Mouth::smile;
            }
            break;
        case a_call: {
            // Pacing on the rug with the phone: a walk, a stop, a walk back.
            d.item = Item::phone;
            // Between the lamp and the side table, out of the way of the rug and the sofa.
            const int x0 = 104, x1 = 134;
            const uint32_t k = (abs_ms + static_cast<uint32_t>(who) * 4500) % 9000;
            if (k < 3000) {
                d.pose = Pose::walk;
                d.face = Face::right;
                d.x = x0 + static_cast<int>((x1 - x0) * static_cast<int>(k) / 3000);
                d.frame = static_cast<int>(abs_ms / 150);
            } else if (k < 4500) {
                d.pose = Pose::phone_call;
                d.face = Face::front;
                d.x = x1;
                d.frame = static_cast<int>(abs_ms / 400);
            } else if (k < 7500) {
                d.pose = Pose::walk;
                d.face = Face::left;
                d.x = x1 - static_cast<int>((x1 - x0) * static_cast<int>(k - 4500) / 3000);
                d.frame = static_cast<int>(abs_ms / 150);
            } else {
                d.pose = r > 70 ? Pose::laugh : Pose::phone_call;
                d.face = Face::front;
                d.x = x0;
                d.frame = static_cast<int>(abs_ms / 300);
                if (d.pose == Pose::laugh) d.item = Item::none;
            }
            d.y = 104;
            break;
        }
        case a_dance: {
            static const Face sides[3] = {Face::front, Face::right, Face::left};
            d.face = sides[slot % 3];
            d.pose = Pose::dance;
            d.frame = static_cast<int>(abs_ms / 250);
            d.eyes = Eyes::happy;
            d.mouth = Mouth::open;
            if (r < 20) {
                d.pose = Pose::clap;
                d.frame = static_cast<int>(abs_ms / 220);
            } else if (r < 32) {
                d.pose = Pose::jump;
                d.frame = static_cast<int>(abs_ms / 120);
            } else if (r > 90) {
                d.pose = Pose::bow;
                d.face = Face::front;
            }
            if ((ms / 700) % 3 != 0) {
                h.emote = Emote::note;
                h.emote_age = ms % 2100;
            }
            break;
        }
        case a_floor:
            d.pose = Pose::sit_floor;
            d.face = Face::front;
            if (r < 40) {
                d.item = Item::phone;
                d.eyes = Eyes::closed;
            } else if (r < 60) {
                d.eyes = (abs_ms / 1500) % 2 ? Eyes::side_left : Eyes::side_right;
            } else if (r > 88) {
                d.eyes = Eyes::happy;
                d.mouth = Mouth::open;
            }
            break;
        case a_away:
        default:
            h.visible = false;
            break;
    }
}

enum class Chore : uint8_t { tea, snack, table, stretch, pillow, mirror, laundry, meme };

struct HomeMoment {
    Chore chore;
    Spot place;
    const char *doing;
    uint8_t seconds;
};

constexpr HomeMoment home_moments[] = {
    {Chore::tea, Spot::k_counter, "заваривает чай", 56},
    {Chore::snack, Spot::k_chair_l, "перекусывает", 66},
    {Chore::table, Spot::k_table, "вытирает стол", 36},
    {Chore::stretch, Spot::h_rug_r, "разминает спину", 49},
    {Chore::pillow, Spot::h_sofa_front, "поправляет подушку", 25},
    {Chore::mirror, Spot::b_sink, "поправляет причёску", 35},
    {Chore::laundry, Spot::b_laundry, "складывает полотенце", 42},
    {Chore::meme, Spot::h_sofa_front, "показывает мем", 28},
};
constexpr uint32_t home_moment_interval = 210000;
constexpr unsigned home_moment_count = sizeof(home_moments) / sizeof(*home_moments);
static_assert(home_moment_count == 8);  // the odd stride below gives a full permutation

bool can_take_break(uint8_t act) {
    return act == a_work || act == a_read || act == a_sofa || act == a_phone || act == a_floor || act == a_tea;
}

void play_moment(const HomeMoment &moment, int who, uint32_t since, Hero &hero) {
    const SpotInfo &target = info(moment.place);
    ActorDraw &draw = hero.draw;
    draw.x = target.x;
    draw.y = target.y;
    draw.face = target.face;
    draw.pose = Pose::stand;
    draw.eyes = Eyes::open;
    draw.mouth = Mouth::smile;
    draw.item = Item::none;
    draw.frame = static_cast<int>(since / 280);
    draw.lift = 0;
    draw.hat = 0;
    hero.room = target.room;
    hero.visible = true;
    hero.doing = moment.doing;
    hero.emote = Emote::none;
    const uint32_t phase = since % 6400;
    auto emote = [&](Emote effect) {
        hero.emote = effect;
        hero.emote_age = phase;
    };
    switch (moment.chore) {
        case Chore::tea:
            draw.pose = since < 1900 ? Pose::reach : Pose::hold;
            draw.face = since < 1900 ? Face::left : Face::front;
            draw.item = who == 0 ? Item::mug_s : Item::mug_i;
            if (phase >= 1900 && phase < 3800) emote(Emote::steam);
            if (phase > 3800) draw.eyes = Eyes::closed;
            break;
        case Chore::snack:
            draw.pose = Pose::sit_eat;
            draw.item = Item::toast;
            draw.eyes = phase < 2000 ? Eyes::happy : Eyes::open;
            break;
        case Chore::table:
            draw.pose = phase < 5100 ? Pose::type : Pose::hold;
            draw.item = Item::towel;
            if (phase >= 5100) emote(Emote::spark);
            break;
        case Chore::stretch:
            draw.face = Face::front;
            draw.pose = phase < 3300 ? Pose::stretch : phase < 4900 ? Pose::bow : Pose::stand;
            draw.eyes = phase < 3300 ? Eyes::closed : Eyes::open;
            break;
        case Chore::pillow:
            draw.face = Face::back;
            draw.pose = since < 2700 ? Pose::hold : since < 13500 ? Pose::pat : Pose::stand;
            if (since < 2700) {
                draw.face = Face::left;
                draw.item = Item::pillow;
            } else if (since >= 13500) {
                draw.face = Face::front;
                draw.eyes = Eyes::happy;
            }
            if (since >= 13500 && since < 15500) {
                hero.emote = Emote::spark;
                hero.emote_age = since - 13500;
            }
            break;
        case Chore::mirror:
            draw.pose = phase < 3650 ? Pose::scratch : Pose::think;
            if (phase > 4500) {
                draw.face = Face::front;
                draw.eyes = Eyes::happy;
            }
            break;
        case Chore::laundry:
            draw.face = Face::front;
            draw.pose = phase < 3900 ? Pose::type : Pose::hold;
            draw.item = Item::towel;
            if (phase > 4400) emote(Emote::spark);
            break;
        case Chore::meme:
            draw.face = Face::front;
            draw.pose = phase < 3300 ? Pose::hand_out : Pose::laugh;
            if (phase < 3300) draw.item = Item::phone;
            else draw.eyes = Eyes::happy;
            break;
    }
}

int apply_home_moment(const Slot &s, uint32_t into_ms, uint32_t settled_ms, uint32_t seed, World &world) {
    if (world.minute < 7 * 60 || world.minute >= 23 * 60) return -1;
    const bool can[2] = {!s.pj_start[0] && can_take_break(s.act[0]), !s.pj_start[1] && can_take_break(s.act[1])};
    if (!can[0] && !can[1]) return -1;

    const uint32_t window = into_ms / home_moment_interval;
    const uint32_t luck = hash3(seed, window, 103);
    const uint32_t start = window * home_moment_interval + 24000 + luck % 37000;
    if (start < settled_ms + 9000 || into_ms < start) return -1;
    const uint32_t elapsed = into_ms - start;
    constexpr uint32_t travel_budget = 36000;  // time to walk out and back through the hall
    if (elapsed >= 84000 + travel_budget) return -1;  // longest snack plus the duration variation

    const int who = can[0] && can[1] ? static_cast<int>((seed + window) % 2) : can[0] ? 0 : 1;
    const Spot base = act_spot(static_cast<Act>(s.act[who]), who, s.act[1 - who]);
    const Spot partner = act_spot(static_cast<Act>(s.act[1 - who]), 1 - who, s.act[who]);
    const auto &base_pos = info(base);
    const auto &other_pos = info(partner);
    const bool other_on_sofa = partner == Spot::h_sofa_l || partner == Spot::h_sofa_r;
    auto place_for = [&](const HomeMoment &moment) {
        if (other_on_sofa && (moment.chore == Chore::meme || moment.chore == Chore::pillow))
            return partner == Spot::h_sofa_l ? Spot::h_sofa_show_r : Spot::h_sofa_show_l;
        return moment.place;
    };
    const HomeMoment *choices[home_moment_count];
    unsigned count = 0;
    for (unsigned i = 0; i < home_moment_count; ++i) {
        const auto &moment = home_moments[(seed + i * ((seed >> 8) | 1u)) % home_moment_count];
        const Spot place = place_for(moment);
        const auto &target = info(place);
        const int dx = target.x - other_pos.x, dy = target.y - other_pos.y;
        if (place == base || (target.room == other_pos.room && dx * dx + dy * dy < 14 * 14)) continue;
        if (moment.chore == Chore::meme && !other_on_sofa) continue;
        choices[count++] = &moment;
    }
    if (!count) return -1;
    HomeMoment moment = *choices[(can[0] && can[1] ? window / 2 : window) % count];
    moment.place = place_for(moment);
    const uint32_t hold = moment.seconds * 1000u + (luck >> 8) % 18000;
    if (elapsed >= hold + travel_budget || start + hold + travel_budget > (s.end - s.start) * 1000u) return -1;

    Hero &hero = world.hero[who];
    Hero origin = hero;
    origin.room = base_pos.room;
    origin.draw.x = base_pos.x;
    origin.draw.y = base_pos.y;
    origin.draw.item = Item::none;
    origin.draw.lift = 0;
    origin.emote = Emote::none;
    Hero target = origin;
    play_moment(moment, who, 0, target);
    Hero sample;
    const uint32_t departure = sample_walk(origin, target, elapsed, sample);
    if (elapsed < departure + hold && s.act[who] == a_work) world.props.laptop_on = false;
    if (elapsed < departure) {
        hero = sample;
        hero.doing = "идёт";
    } else if (elapsed < departure + hold) {
        play_moment(moment, who, elapsed - departure, hero);
        Hero &other = world.hero[1 - who];
        if (moment.chore == Chore::meme && other.visible && other.room == hero.room && pose_seated(other.draw.pose)) {
            if (hero.draw.pose == Pose::hand_out) {
                hero.draw.face = other.draw.x < hero.draw.x ? Face::left : Face::right;
            } else {
                other.draw.eyes = Eyes::happy;
                other.draw.mouth = Mouth::grin;
            }
        }
        return who;
    } else if (elapsed - departure - hold < sample_walk(target, origin, elapsed - departure - hold, sample)) {
        hero = sample;
        hero.doing = "идёт";
        if (s.act[who] == a_work) world.props.laptop_on = false;
    }
    return -1;
}

uint32_t act_arrive(const Slot &s, int who) {
    const Act act = static_cast<Act>(s.act[who]);
    return path_ms(s.start_pos[who], pos_of(act_spot(act, who, s.act[1 - who])));
}

Plan cached;

void ensure_plan(const Clock &clock, const Config &config) {
    const int64_t day = clock.seconds >= 0 ? clock.seconds / 86400 : (clock.seconds - 86399) / 86400;
    if (!cached.valid || cached.day != day || cached.seed != config.seed ||
        std::memcmp(&cached.config, &config, sizeof(config)) != 0)
        build_plan(cached, day, clock.weekday, config);
}

// Daylight in Moscow by the day of the year: sunrise about 9:00 in December
// and 3:45 in June, sunset 16:00 to 21:15.
// A few conversational turns while both are in the same room and settled.
void ambient_dialogue(World &world, uint32_t since, uint32_t seed) {
    constexpr uint32_t first = 1400, turn = 2400;
    if (since < first || since >= first + 3 * turn || seed % 3 == 0) return;
    Hero &sofa = world.hero[0];
    Hero &igor = world.hero[1];
    if (!sofa.visible || !igor.visible || sofa.room != igor.room ||
        (sofa.room != kitchen && sofa.room != hall)) return;
    for (const auto &hero : world.hero) {
        const auto pose = hero.draw.pose;
        if (pose == Pose::walk || pose == Pose::lie || pose == Pose::sit_doze || hero.busy) return;
    }
    static const char *const hall_lines[][3] = {
        {"Как прошёл день?", "Скучаю по тебе.", "Я тоже."},
        {"Побудешь со мной?", "Конечно.", "Вот и хорошо."},
        {"Чего улыбаешься?", "Да так, любуюсь.", "Понятно всё с тобой."},
    };
    static const char *const kitchen_lines[][3] = {
        {"По кружке чая?", "Мне без сахара.", "Договорились."},
        {"Чем помочь?", "Достань две тарелки.", "Сейчас."},
        {"Пахнет вкусно.", "Оставлю тебе кусочек.", "Я запомню!"},
    };
    const auto &lines = (sofa.room == hall ? hall_lines : kitchen_lines)[(seed >> 3) % 3];
    const uint32_t elapsed = since - first;
    const int speaker = static_cast<int>(((seed >> 7) + elapsed / turn) % 2);
    world.bubble = {speaker, lines[elapsed / turn], elapsed % turn, turn};
}

void show_exchange(World &world) {
    const int speaker = world.bubble.who;
    if (speaker < 0) return;
    auto &hero = world.hero[speaker];
    auto &other = world.hero[1 - speaker];
    if (!hero.visible || !other.visible || hero.room != other.room) return;
    if ((world.bubble.age / 180) % 2 == 0) hero.draw.mouth = Mouth::open;
    if (other.draw.face == Face::front && other.draw.eyes == Eyes::open)
        other.draw.eyes = hero.draw.x < other.draw.x ? Eyes::side_left : Eyes::side_right;
}

void daylight(int doy, int minute, int &day, int &dusk) {
    // cos approximation around the summer solstice (day 172).
    int k = doy - 172;
    if (k < 0) k = -k;
    if (k > 183) k = 366 - k;
    const int sunrise = 225 + (540 - 225) * k / 183;
    const int sunset = 1275 - (1275 - 960) * k / 183;
    auto ramp = [](int v, int a, int b) { return v <= a ? 0 : v >= b ? 1000 : (v - a) * 1000 / (b - a); };
    day = minute < 720 ? ramp(minute, sunrise - 30, sunrise + 60) : 1000 - ramp(minute, sunset - 40, sunset + 50);
    const int around = minute < 720 ? minute - sunrise : minute - sunset;
    const int dist = around < 0 ? -around : around;
    dusk = dist < 90 ? (90 - dist) * 1000 / 90 : 0;
}

}  // namespace

const char *spot_name(Spot spot) { return info(spot).name; }
Room spot_room(Spot spot) { return info(spot).room; }
bool life_story_dated(int story) {
    return story == st_decorate_tree || story == st_new_year || story == st_valentine || story == st_march8;
}

int life_stories_count() { return st_count; }
const char *life_story_name(int story) { return story >= 0 && story < st_count ? stories[story].name : "-"; }

Clock clock_from_local(int64_t local) {
    Clock c;
    c.seconds = local;
    c.ms = 0;
    const int64_t days = local >= 0 ? local / 86400 : (local - 86399) / 86400;
    c.weekday = static_cast<int>(((days % 7) + 7 + 3) % 7);  // 1970-01-01 was a Thursday
    // Day of the year from the civil date.
    int64_t z = days + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy_mar = doe - (365 * yoe + yoe / 4 - yoe / 100);  // from March 1
    c.day_of_year = static_cast<int>((doy_mar + 59) % 365);
    return c;
}

static void life_base(const Clock &clock, const Config &config, World &w) {
    ensure_plan(clock, config);
    const Plan &p = cached;
    w = World();
    // The season: the tree from Dec 20 to Jan 14, snow from December to February.
    w.props.tree = clock.day_of_year >= 353 || clock.day_of_year <= 13;
    w.props.snow = clock.day_of_year >= 334 || clock.day_of_year < 59;
    const int64_t day_start = (clock.seconds >= 0 ? clock.seconds / 86400 : (clock.seconds - 86399) / 86400) * 86400;
    const int32_t sec = static_cast<int32_t>(clock.seconds - day_start);
    w.minute = sec / 60;
    int idx = 0;
    while (idx + 1 < p.count && p.slots[idx].end <= sec) ++idx;
    const Slot &s = p.slots[idx];
    const uint32_t into_ms = static_cast<uint32_t>(sec - s.start) * 1000u + static_cast<uint32_t>(clock.ms);
    const uint32_t abs_ms = static_cast<uint32_t>(clock.seconds % 100000) * 1000u + static_cast<uint32_t>(clock.ms);
    const uint32_t slot_hash = hash3(p.seed, static_cast<uint32_t>(p.day), static_cast<uint32_t>(idx));

    // Traces from earlier slots today: the breakfast plates, the tea on the desk,
    // an unmade bed, groceries.
    for (int i = 0; i < idx; ++i) {
        const Slot &e = p.slots[i];
        if (e.story == st_breakfast) {
            w.props.plates = 2;
            w.props.pancake_left = true;
        }
        if (e.story == st_work_tea) w.props.mug_desk = true;
        if (e.story == st_pillow_fight) w.props.blanket = 3;
        if (e.story == st_welcome) w.props.bag_kitchen = true;
        if (e.act[0] == a_tidy || e.act[1] == a_tidy) {
            w.props.plates = 0;
            w.props.pancake_left = false;
            w.props.bag_kitchen = false;
        }
        if (e.act[0] == a_sleep && e.end <= sec && e.end > 4 * 3600) w.props.blanket = 3;
        if ((e.act[0] == a_dress || e.act[1] == a_dress) && e.end <= sec) w.props.blanket = 0;
    }
    if (sec >= 20 * 3600) w.props.bag_kitchen = false;

    bool pj[2] = {s.pj_start[0] != 0, s.pj_start[1] != 0};
    bool in_story = false;
    uint32_t settled_ms = 0;
    if (s.story >= 0) {
        StoryEval e;
        eval_story(s.story, s.swap, s.start_pos, pj, into_ms, e);
        if (into_ms < e.length) {
            in_story = true;
            w.story = s.story;
            w.story_t = into_ms;
            // Story props on top of the traces.
            Props &pr = w.props;
            const Props &sp = e.props;
            if (sp.plates) pr.plates = sp.plates;
            pr.pancake_left = pr.pancake_left || sp.pancake_left;
            pr.pancake_in_pan = sp.pancake_in_pan;
            if (sp.mug_desk) pr.mug_desk = true;
            pr.laptop_on = sp.laptop_on;
            if (s.story == st_blanket) pr.blanket = sp.blanket;
            pr.toilet_closed = sp.toilet_closed;
            pr.curtain_closed = pr.curtain_closed || sp.curtain_closed;
            pr.foam = pr.foam || sp.foam;
            pr.pizza = sp.pizza;
            pr.dim = sp.dim;
            pr.fridge_open = sp.fridge_open;
            pr.fireworks = sp.fireworks;
            pr.rain = sp.rain;
            pr.picnic_cups = sp.picnic_cups;
            pr.sofa_throw = sp.sofa_throw;
            if (s.story == st_pillow_fight && sp.blanket) pr.blanket = sp.blanket;
            pr.bag_kitchen = pr.bag_kitchen || sp.bag_kitchen;
            pr.front_open = sp.front_open;
            pr.flying = sp.flying;
            pr.fly_x = sp.fly_x;
            pr.fly_y = sp.fly_y;
            w.bubble = e.bubble;
            for (int r = 0; r < 2; ++r) {
                const int who = s.swap ? 1 - r : r;
                Hero &h = w.hero[who];
                const Sim &sim = e.sim[r];
                h.draw = sim.at_t;
                h.draw.who = who ? Who::igor : Who::sofa;
                h.room = sim.pos_t.room;
                h.visible = sim.visible_t && sim.pos_t.room != outside;
                h.busy = true;
                h.doing = stories[s.story].doing[r];
                if (sim.emote != Emote::none && into_ms - sim.emote_at < sim.emote_ms) {
                    h.emote = sim.emote;
                    h.emote_age = into_ms - sim.emote_at;
                }
                h.draw.hat = sim.hat_t;
            }
        } else {
            // After the story: walk from where it ended to the activity.
            Slot after = s;
            for (int r = 0; r < 2; ++r) {
                const int who = s.swap ? 1 - r : r;
                after.start_pos[who] = e.sim[r].pos;
            }
            Props story_props = e.props;
            if (story_props.plates) w.props.plates = story_props.plates;
            w.props.pancake_left = w.props.pancake_left || story_props.pancake_left;
            if (story_props.mug_desk) w.props.mug_desk = true;
            if (story_props.bag_kitchen) w.props.bag_kitchen = true;
            const uint32_t after_ms = into_ms - e.length;
            for (int who = 0; who < 2; ++who) {
                Hero &h = w.hero[who];
                const uint32_t arrive = act_arrive(after, who);
                if (e.length + arrive > settled_ms) settled_ms = e.length + arrive;
                h.draw.who = who ? Who::igor : Who::sofa;
                h.draw.pyjamas = pj[who];
                if (after_ms < arrive) {
                    Seg segs[8];
                    const Act act = static_cast<Act>(after.act[who]);
                    const int n = path(after.start_pos[who], pos_of(act_spot(act, who, after.act[1 - who])), segs);
                    uint32_t acc = 0;
                    for (int k = 0; k < n; ++k) {
                        if (after_ms < acc + segs[k].ms) {
                            Sim sim;
                            sim.d = h.draw;
                            apply_walk(sim, segs[k], after_ms - acc);
                            h.draw = sim.at_t;
                            h.room = segs[k].room;
                            h.visible = !segs[k].hidden;
                            if (segs[k].front) w.props.front_open = true;
                            break;
                        }
                        acc += segs[k].ms;
                    }
                    h.doing = "идёт";
                } else {
                    eval_activity(static_cast<Act>(after.act[who]), who, after.act[1 - who], slot_hash,
                                  after_ms - arrive, h, w.props, abs_ms);
                    h.draw.who = who ? Who::igor : Who::sofa;
                    h.draw.pyjamas = pj[who];
                }
            }
        }
    }
    if (!in_story && s.story < 0) {
        for (int who = 0; who < 2; ++who) {
            Hero &h = w.hero[who];
            const uint32_t arrive = act_arrive(s, who);
            if (arrive > settled_ms) settled_ms = arrive;
            h.draw.who = who ? Who::igor : Who::sofa;
            h.draw.pyjamas = pj[who];
            if (into_ms < arrive) {
                Seg segs[8];
                const Act act = static_cast<Act>(s.act[who]);
                const int n = path(s.start_pos[who], pos_of(act_spot(act, who, s.act[1 - who])), segs);
                uint32_t acc = 0;
                for (int k = 0; k < n; ++k) {
                    if (into_ms < acc + segs[k].ms) {
                        Sim sim;
                        sim.d = h.draw;
                        apply_walk(sim, segs[k], into_ms - acc);
                        h.draw = sim.at_t;
                        h.room = segs[k].room;
                        h.visible = !segs[k].hidden;
                        if (segs[k].front) w.props.front_open = true;
                        break;
                    }
                    acc += segs[k].ms;
                }
                h.doing = s.act[who] == a_away ? "уходит" : "идёт";
            } else {
                eval_activity(static_cast<Act>(s.act[who]), who, s.act[1 - who], slot_hash, into_ms - arrive, h,
                              w.props, abs_ms);
                h.draw.who = who ? Who::igor : Who::sofa;
                h.draw.pyjamas = pj[who];
            }
        }
    }
    const int moment_hero = in_story ? -1 : apply_home_moment(s, into_ms, settled_ms, slot_hash, w);
    for (int who = 0; who < 2; ++who)
        if (w.hero[who].room == outside) w.hero[who].visible = false;
    w.props.shoes_sofa = w.hero[0].room != outside;
    w.props.shoes_igor = w.hero[1].room != outside;
    if (w.hero[0].draw.pose != Pose::lie && w.hero[1].draw.pose != Pose::lie && w.props.blanket == 1) w.props.blanket = 3;
    if (w.hero[0].draw.pose != Pose::lie && w.hero[1].draw.pose != Pose::lie && w.props.blanket == 2) w.props.blanket = 3;

    // Glances: two heroes in one room, each busy with their own thing, look at
    // each other now and then; sometimes one of them blushes.
    if (!in_story) {
        Hero &a = w.hero[0], &b = w.hero[1];
        const bool together = a.visible && b.visible && a.room == b.room && a.room != outside &&
                              a.draw.pose != Pose::lie && b.draw.pose != Pose::lie;
        const uint32_t window = abs_ms / 8000, in = abs_ms % 8000;
        const uint32_t g = hash3(p.seed, static_cast<uint32_t>(p.day), window + 5000) % 100;
        if (together && g < 14 && in < 1800) {
            for (int who = 0; who < 2; ++who) {
                Hero &me = w.hero[who];
                const Hero &other = w.hero[1 - who];
                if (me.draw.eyes != Eyes::open || me.draw.face == Face::back) continue;
                const bool right = other.draw.x > me.draw.x;
                if (me.draw.face == Face::front) me.draw.eyes = right ? Eyes::side_right : Eyes::side_left;
                if (g < 4 && who == static_cast<int>(window % 2)) {
                    me.draw.blush = true;
                    me.draw.mouth = Mouth::cat;
                }
            }
        }
    }

    if (!in_story && moment_hero < 0 && into_ms >= settled_ms && w.minute >= 7 * 60 && w.minute < 23 * 60) {
        const uint32_t window = into_ms / home_moment_interval;
        const uint32_t at = into_ms - settled_ms < 9000
                                ? settled_ms : window * home_moment_interval + 184000;
        if (into_ms >= at && at + 9000 <= (s.end - s.start) * 1000u)
            ambient_dialogue(w, into_ms - at, hash3(slot_hash, window, 117));
    }
    if (!in_story || s.story >= st_toast_thief) show_exchange(w);

    // Light: daylight through the windows, a lamp where someone is awake.
    int day, dusk;
    daylight(clock.day_of_year, w.minute, day, dusk);
    const bool asleep0 = w.hero[0].draw.pose == Pose::lie && w.hero[0].room == hall;
    const bool asleep1 = w.hero[1].draw.pose == Pose::lie && w.hero[1].room == hall;
    for (int r = 0; r < room_count; ++r) {
        Light &l = w.light[r];
        l.day = day;
        l.dusk = dusk;
        bool someone = false;
        for (int who = 0; who < 2; ++who) {
            const bool asleep = who ? asleep1 : asleep0;
            if (w.hero[who].room == r && !asleep) someone = true;
        }
        l.lamp = someone && day < 800 ? 1000 : 0;
        if (r == hall && w.props.dim && l.lamp) l.lamp = 300;
        if (r == kitchen && w.props.fridge_open) l.lamp = l.lamp > 550 ? l.lamp : 550;
        // The blanket fight wakes them: a dim lamp so it can be seen.
        if (in_story && s.story == st_blanket && r == hall && day < 800) l.lamp = 450;
        if (r == hall && day < 800 && (!asleep0 || !asleep1) &&
            (w.hero[0].room != outside || w.hero[1].room != outside))
            l.garland = 1000;
        l.screen = w.props.laptop_on ? 1000 : 0;
    }
    // Where the interesting thing is.
    if (in_story) {
        w.focus = stories[s.story].room;
    } else if (moment_hero >= 0) {
        w.focus = w.hero[moment_hero].room;
    } else if (w.hero[0].room == w.hero[1].room && w.hero[0].room != outside) {
        w.focus = w.hero[0].room;
    } else {
        // The one doing something more visible, otherwise Sofa.
        auto score = [&](int who) {
            const Hero &h = w.hero[who];
            if (h.room == outside) return -1;
            if (!h.visible) return 0;
            return h.draw.pose == Pose::lie ? 1 : 2;
        };
        const int pick = score(1) > score(0) ? 1 : 0;
        w.focus = w.hero[pick].room == outside ? hall : w.hero[pick].room;
    }
}

uint32_t sample_walk(const Hero &from, const Hero &to, uint32_t elapsed, Hero &out) {
    Seg segments[8];
    const int count = path({from.room, from.draw.x, from.draw.y},
                           {to.room, to.draw.x, to.draw.y}, segments);
    uint32_t total = 0;
    out = to;
    for (int i = 0; i < count; ++i) {
        const Seg &segment = segments[i];
        if (elapsed >= total && elapsed - total < segment.ms) {
            Sim sim;
            sim.d = from.draw;
            sim.d.item = Item::none;
            apply_walk(sim, segment, elapsed - total);
            out = from;
            out.room = segment.room;
            out.draw = sim.at_t;
            out.visible = sim.visible_t;
            out.emote = Emote::none;
        }
        total += segment.ms;
    }
    return total;
}

bool BathroomVisit::start(const World &world, const Config &config, const Clock &clock, uint32_t now,
                          int who, bool together, Activity use) {
    if (phase(now) != idle || who < 0 || who >= 2 || world.hero[who].room == outside ||
        (together && world.hero[1 - who].room == outside))
        return false;
    *this = {};
    started = now;
    activity = use;
    participants = together ? 3u : 1u << who;
    for (int i = 0; i < 2; ++i) {
        if (!(participants & (1u << i))) continue;
        origin[i] = world.hero[i];
        Hero &arrival = at_fixture[i];
        arrival.room = bath;
        auto &draw = arrival.draw;
        draw.who = static_cast<Who>(i);
        draw.pyjamas = origin[i].draw.pyjamas;
        if (activity == shower) {
            draw.x = together ? (i == 0 ? 111 : 131) : 120;
            draw.y = 92;
        } else {
            const auto &sink = info(i ? Spot::b_brush_r : Spot::b_brush_l);
            draw.x = sink.x;
            draw.y = sink.y;
            draw.face = sink.face;
        }
        delay[i] = together && i != who ? 550 : 0;
        Hero scratch;
        const uint32_t duration = sample_walk(origin[i], arrival, 0, scratch) + delay[i];
        if (duration > arrive_ms) arrive_ms = duration;
    }
    World after;
    const Clock finish = clock_from_local(clock.seconds + (clock.ms + arrive_ms + use_ms()) / 1000);
    life_at(finish, config, after);
    for (int i = 0; i < 2; ++i) {
        if (!(participants & (1u << i))) continue;
        destination[i] = after.hero[i];
        Hero scratch;
        const uint32_t duration = sample_walk(at_fixture[i], destination[i], 0, scratch);
        if (duration > leave_ms) leave_ms = duration;
    }
    return true;
}

BathroomVisit::Phase BathroomVisit::phase(uint32_t now) const {
    if (!participants) return idle;
    const uint32_t elapsed = now - started;
    const uint32_t finish = arrive_ms + use_ms();
    return elapsed < arrive_ms ? approach : elapsed < finish ? using_fixture
         : elapsed < finish + leave_ms ? leave : idle;
}

BathroomVisit::Phase BathroomVisit::render(World &world, uint32_t now) {
    const Phase current = phase(now);
    if (current == idle) {
        participants = 0;
        return idle;
    }
    const uint32_t elapsed = now - started;
    world.focus = bath;
    world.bubble = {};
    if (activity == shower) world.props.curtain_closed = current == using_fixture;
    if (current == using_fixture) world.light[bath].lamp = 1000;
    for (int i = 0; i < 2; ++i) {
        if (!(participants & (1u << i))) continue;
        Hero &hero = world.hero[i];
        if (current == approach) {
            if (elapsed < delay[i]) hero = origin[i];
            else sample_walk(origin[i], at_fixture[i], elapsed - delay[i], hero);
        } else if (current == using_fixture) {
            hero = at_fixture[i];
            if (activity == shower) {
                hero.visible = false;
                hero.doing = "в душе";
            } else {
                hero.draw.pose = Pose::brush;
                hero.draw.item = Item::brush;
                hero.draw.frame = static_cast<int>((elapsed - arrive_ms) / 140);
                hero.emote = Emote::spark;
                hero.emote_age = (elapsed - arrive_ms) % 1400;
                hero.doing = "чистит зубы";
            }
        } else {
            sample_walk(at_fixture[i], destination[i], elapsed - arrive_ms - use_ms(), hero);
        }
        hero.busy = true;
    }
    return current;
}

bool BedVisit::start(const World &world, uint32_t now) {
    if (phase(now) != idle || world.hero[0].room == outside || world.hero[1].room == outside)
        return false;
    *this = {};
    started = now;
    started_once = true;
    for (int who = 0; who < 2; ++who) {
        origin[who] = world.hero[who];
        Hero &at = bedside[who];
        at.room = hall;
        at.busy = true;
        at.draw.who = static_cast<Who>(who);
        at.draw.x = info(who ? Spot::h_bed_r : Spot::h_bed_l).x;
        at.draw.y = bed_front + 4;
        at.draw.eyes = Eyes::happy;
        at.draw.mouth = Mouth::smile;
        Hero scratch;
        const uint32_t inbound = (sample_walk(origin[who], at, 0, scratch) + 1) / 2;
        const uint32_t outbound = (sample_walk(at, origin[who], 0, scratch) + 1) / 2;
        if (inbound > approach_ms) approach_ms = inbound;
        if (outbound > leave_ms) leave_ms = outbound;
    }
    return true;
}

BedVisit::Phase BedVisit::phase(uint32_t now) const {
    if (!started_once) return idle;
    uint32_t elapsed = now - started;
    if (elapsed < approach_ms) return approach;
    elapsed -= approach_ms;
    if (elapsed < transition_ms) return settle;
    elapsed -= transition_ms;
    if (elapsed < covered_ms) return covered;
    elapsed -= covered_ms;
    if (elapsed < transition_ms) return emerge;
    elapsed -= transition_ms;
    if (elapsed < reply_ms) return reply;
    return elapsed - reply_ms < leave_ms ? leave : idle;
}

void BedVisit::tap(uint32_t now) {
    if (phase(now) == covered && taps < 9999) ++taps;
}

BedVisit::Phase BedVisit::render(World &world, uint32_t now) const {
    const auto current = phase(now);
    if (current == idle) return idle;
    const uint32_t elapsed = now - started;
    const uint32_t cover_at = approach_ms + transition_ms;
    const uint32_t emerge_at = cover_at + covered_ms;
    const uint32_t leave_at = emerge_at + transition_ms + reply_ms;
    world.focus = hall;
    world.bubble = {};
    if (current == covered) {
        world.props.bed_hearts_ms = static_cast<int32_t>(elapsed - cover_at);
        world.props.bed_taps = taps;
    }
    for (int who = 0; who < 2; ++who) {
        Hero &hero = world.hero[who];
        if (current == approach) {
            sample_walk(origin[who], bedside[who], elapsed * 2, hero);
        } else if (current == leave) {
            sample_walk(bedside[who], origin[who], (elapsed - leave_at) * 2, hero);
        } else {
            hero = bedside[who];
            if (current == covered) {
                hero.visible = false;
            } else if (current == settle || current == emerge) {
                // Move through the foot of the bed, behind its blanket layer.
                const int step = current == settle ? static_cast<int>(elapsed - approach_ms)
                                                   : static_cast<int>(transition_ms - (elapsed - emerge_at));
                hero.draw.y -= 38 * step / static_cast<int>(transition_ms);
                hero.visible = hero.draw.y >= 82;
                hero.draw.face = current == settle ? Face::back : Face::front;
            } else {
                hero.emote = Emote::heart;
                hero.emote_age = elapsed - (emerge_at + transition_ms);
            }
        }
        hero.busy = true;
    }
    return current;
}

void evening_wall_photo(World &world, const Clock &clock) {
    // A small moment every other evening while the hall is quiet.
    if (world.story >= 0 || clock.day_of_year % 2 != 0) return;
    const int64_t elapsed = (clock.seconds % 86400 - (20 * 60 + 24) * 60) * 1000 + clock.ms;
    if (elapsed < 0 || elapsed > 20000) return;
    const int who = clock.day_of_year / 2 % 2;
    Hero &hero = world.hero[who];
    if (hero.room != hall || !hero.visible || !pose_seated(hero.draw.pose) ||
        hero.draw.x < 70 || hero.draw.x > 100 || hero.draw.y != 88)
        return;
    Hero seat = hero;
    Hero at_frame = hero;
    at_frame.draw.x = 53;
    at_frame.draw.y = 109;
    at_frame.draw.pose = Pose::stand;
    at_frame.draw.face = Face::back;
    at_frame.draw.item = Item::none;
    at_frame.emote = Emote::none;
    Hero sample;
    const uint32_t walk = sample_walk(seat, at_frame, static_cast<uint32_t>(elapsed), sample);
    if (elapsed < walk + 3200) {
        hero = sample;
        hero.doing = "смотрит на фото";
        if (elapsed >= walk + 700) {
            hero.emote = Emote::heart;
            hero.emote_age = static_cast<uint32_t>(elapsed) - walk - 700;
        }
    } else {
        sample_walk(at_frame, seat, static_cast<uint32_t>(elapsed) - walk - 3200, hero);
    }
}

int life_plan_text(const Clock &clock, const Config &config, char *out, int capacity) {
    ensure_plan(clock, config);
    int n = 0;
    for (int i = 0; i < cached.count && n < capacity - 1; ++i) {
        const Slot &s = cached.slots[i];
        const int written = std::snprintf(out + n, static_cast<size_t>(capacity - n), "%02d:%02d-%02d:%02d %s %s/%s\n",
                                          s.start / 3600, s.start / 60 % 60, s.end / 3600, s.end / 60 % 60,
                                          s.story >= 0 ? stories[s.story].name : "-", act_doing[s.act[0]],
                                          act_doing[s.act[1]]);
        if (written < 0) break;
        n += written;
    }
    if (n >= capacity) n = capacity - 1;
    return n;
}

}  // namespace home

// ---------------------------------------------------------------- commands

namespace home {
namespace {

// The day's lines from the server, 3 per command and hero.
char learned[command_count][2][3][64];
uint8_t learned_count[command_count][2];

const char *command_line(const Interrupt &cmd) {
    if (cmd.line && cmd.line[0]) return cmd.line;
    const uint32_t pick = static_cast<uint32_t>(cmd.start);
    const int n = learned_count[cmd.command][cmd.actor];
    // Mostly the fresh lines, now and then one of our own.
    if (n && pick % 4 != 0) return learned[cmd.command][cmd.actor][pick % n];
    return commands[cmd.command].lines[cmd.actor][pick % 3];
}

bool in_sight(const Hero &h) { return h.room != outside && h.visible; }

// Plays the command over a world computed without it.
void apply_command(const Clock &clock, const Config &config, const Interrupt &cmd, World &w) {
    if (cmd.command < 0 || cmd.command >= command_count) return;
    const int64_t now_ms = clock.seconds * 1000 + clock.ms;
    const int64_t start_ms = cmd.start * 1000 + cmd.start_ms;
    if (now_ms < start_ms) return;
    const uint32_t t = static_cast<uint32_t>(now_ms - start_ms > 3600000 ? 3600000 : now_ms - start_ms);
    Clock start = clock_from_local(cmd.start);
    start.ms = cmd.start_ms;
    World w0;
    life_base(start, config, w0);
    const CommandInfo &info = commands[cmd.command];
    if (!command_possible(w0, cmd.command, cmd.actor)) return;
    Pos pos[2];
    ActorDraw init[2];
    bool pj[2];
    for (int who = 0; who < 2; ++who) {
        pos[who] = {w0.hero[who].room, w0.hero[who].draw.x, w0.hero[who].draw.y};
        init[who] = w0.hero[who].draw;
        pj[who] = w0.hero[who].draw.pyjamas;
    }
    const char *lines[2] = {command_line(cmd), laugh_lines[static_cast<uint32_t>(cmd.start / 7) % 3]};
    StoryEval e;
    eval_steps(Script{info.steps, info.count, lines}, cmd.actor == 1, pos, pj, init, t, e);
    if (t < e.length) {
        for (int r = 0; r < 2; ++r) {
            const int who = cmd.actor == 1 ? 1 - r : r;
            if (r == 1 && !info.needs_partner) continue;
            Hero &h = w.hero[who];
            const Sim &sim = e.sim[r];
            h.draw = sim.at_t;
            h.draw.who = who ? Who::igor : Who::sofa;
            h.draw.pyjamas = pj[who];
            h.room = sim.pos_t.room;
            h.visible = sim.visible_t && sim.pos_t.room != outside;
            h.busy = true;
            h.emote = Emote::none;
            if (sim.emote != Emote::none && t - sim.emote_at < sim.emote_ms) {
                h.emote = sim.emote;
                h.emote_age = t - sim.emote_at;
            }
        }
        if (e.props.foam) w.props.foam = true;
        if (cmd.command == static_cast<int>(Command::tidy) && t > e.length / 2) {
            w.props.plates = 0;
            w.props.pancake_left = false;
            w.props.foam = false;
        }
        if (e.bubble.who >= 0) w.bubble = e.bubble;
        w.focus = w.hero[cmd.actor].room == outside ? w.focus : w.hero[cmd.actor].room;
        // The light goes on where the hero walks in the dark.
        for (int who = 0; who < 2; ++who) {
            const Room r = w.hero[who].room;
            if (r < room_count && w.light[r].day < 800) w.light[r].lamp = 1000;
        }
        return;
    }
    // Afterwards each one walks back to what the plan has them doing now.
    const uint32_t after = t - e.length;
    for (int r = 0; r < 2; ++r) {
        if (r == 1 && !info.needs_partner) continue;
        const int who = cmd.actor == 1 ? 1 - r : r;
        Hero &h = w.hero[who];
        if (h.room == outside) continue;
        const Pos from = e.sim[r].pos;
        const Pos to = {h.room, h.draw.x, h.draw.y};
        Seg segs[8];
        const int n = path(from, to, segs);
        uint32_t acc = 0;
        for (int k = 0; k < n; ++k) {
            if (after < acc + segs[k].ms) {
                Sim sim;
                sim.d = h.draw;
                sim.d.pose = Pose::stand;
                sim.d.item = Item::none;
                apply_walk(sim, segs[k], after - acc);
                h.draw = sim.at_t;
                h.room = segs[k].room;
                h.visible = !segs[k].hidden;
                break;
            }
            acc += segs[k].ms;
        }
    }
    if (cmd.command == static_cast<int>(Command::tidy)) {
        w.props.plates = 0;
        w.props.pancake_left = false;
    }
}

}  // namespace

void command_learn_line(int command, int hero, const char *line) {
    if (command < 0 || command >= command_count || hero < 0 || hero > 1 || !line || !line[0]) return;
    uint8_t &n = learned_count[command][hero];
    if (n >= 3) return;
    std::snprintf(learned[command][hero][n], sizeof(learned[command][hero][n]), "%s", line);
    ++n;
}

void command_forget_lines() { std::memset(learned_count, 0, sizeof(learned_count)); }

const char *command_title(int command) {
    return command >= 0 && command < command_count ? commands[command].title : "";
}

void command_notice(int command, int actor, char *out, int capacity) {
    if (command < 0 || command >= command_count || capacity <= 0) return;
    const CommandInfo &info = commands[command];
    const char *name = actor ? "Игорь" : "Софа";
    if (info.object[actor][0]) std::snprintf(out, static_cast<size_t>(capacity), "%s %s %s", name, info.done[actor], info.object[actor]);
    else std::snprintf(out, static_cast<size_t>(capacity), "%s %s", name, info.done[actor]);
}

bool command_possible(const World &w, int command, int actor) {
    if (command < 0 || command >= command_count || actor < 0 || actor > 1) return false;
    const Hero &me = w.hero[actor], &other = w.hero[1 - actor];
    if (!in_sight(me) || me.draw.pose == Pose::lie) return false;
    if (commands[command].needs_partner && !in_sight(other)) return false;
    return true;
}

uint32_t command_length(const Clock &start, const Config &config, const Interrupt &cmd) {
    if (cmd.command < 0 || cmd.command >= command_count) return 0;
    World w0;
    life_base(start, config, w0);
    Pos pos[2];
    ActorDraw init[2];
    bool pj[2];
    for (int who = 0; who < 2; ++who) {
        pos[who] = {w0.hero[who].room, w0.hero[who].draw.x, w0.hero[who].draw.y};
        init[who] = w0.hero[who].draw;
        pj[who] = w0.hero[who].draw.pyjamas;
    }
    const CommandInfo &info = commands[cmd.command];
    const char *lines[2] = {"", ""};
    StoryEval e;
    eval_steps(Script{info.steps, info.count, lines}, cmd.actor == 1, pos, pj, init, UINT32_MAX, e);
    return e.length;
}

void life_at(const Clock &clock, const Config &config, World &w, const Interrupt *command) {
    life_base(clock, config, w);
    if (command) apply_command(clock, config, *command, w);
}

}  // namespace home
