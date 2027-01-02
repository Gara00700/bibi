#pragma once
// Sofa and Igor, assembled each frame from pixel parts: head, torso, legs,
// arms (short thick lines, so a hand can reach a mug's handle) and Sofa's braid.

#include <cstdint>
#include "home_gfx.h"

namespace home {

enum class Who : uint8_t { sofa, igor };
enum class Face : uint8_t { front, right, left, back };

enum class Pose : uint8_t {
    stand,
    walk,       // frame cycles the legs
    sit,        // on the sofa or the bed edge, facing the viewer
    sit_side,   // on a chair, legs forward
    lie,        // in bed: only the head on the pillow, the blanket is a prop
    wave,
    point_up,
    cheer,      // both arms up
    hold,       // carries the held item in front
    reach,      // one arm forward and up (stove, door, shelf)
    type,       // hands on a table in front
    hug,        // arms around the other hero (side view)
    hips,       // hands on hips, a pout
    brush,      // a hand by the mouth (teeth, hair)
    stretch,    // arms up, on tiptoe
    knock,      // knuckles on the glass (prologue)
    shrug,
    hand_out,   // offers something
    dance,
    pat,        // hand down and to the side (pat the seat)
    sit_lean,   // sitting, head tilted onto the other's shoulder
    sit_eat,    // on a chair at the table, a hand going to the mouth
    sit_type,   // sitting at the desk, typing
    sit_read,   // sitting, holding a book or a phone
    // Added for livelier days (keep the order: scripts store these numbers).
    yawn,         // a hand over the mouth; eyes shut unless set
    think,        // a hand at the chin
    facepalm,     // a hand over the eyes
    clap,         // frame claps
    heart_hands,  // both hands over the head in a heart
    scratch,      // scratches the back of the head (embarrassed)
    blow_kiss,    // hand to the lips, then out (frame)
    phone_call,   // phone at the ear
    cross_arms,   // arms folded: a sulk
    laugh,        // hands on the belly, shaking (frame)
    jump,         // arms up, hops (frame)
    point,        // points forward
    sit_floor,    // cross-legged on the rug
    sit_doze,     // sitting, the head nodding off (frame)
    tickle,       // wiggling fingers forward (frame)
    pillow_swing, // swings the held pillow (frame)
    high_five,    // a raised palm
    bow,          // a little bow
};

enum class Eyes : uint8_t { open, blink, happy, closed, wide, side_left, side_right, sad, wink,
                            heart, angry, star, dizzy, teary };
enum class Mouth : uint8_t { smile, open, flat, o, grin, pout, tongue, cat, wobble, kiss, yawn };

enum class Item : uint8_t { none, plate, pancake, pan, mug_s, mug_i, book, bag, brush, pillow, key, toast, pizza, phone,
                            gift, flowers, towel, toast_half, folded_blanket };

struct ActorDraw {
    Who who = Who::sofa;
    int x = 0, y = 0;   // feet (or the pillow spot when lying), world pixels
    Face face = Face::front;
    Pose pose = Pose::stand;
    int frame = 0;      // animation step for walk, wave, type...
    Eyes eyes = Eyes::open;
    Mouth mouth = Mouth::smile;
    bool pyjamas = false;
    bool fit_bottom = false;  // fitting-room preview reveals the skirt or shorts under a dress
    bool blush = false;
    Item item = Item::none;
    int braid_lag = 0;  // Sofa's braid trails behind fast moves
    int lift = 0;       // jump or bob, pixels up
    bool shadow = true;
    uint8_t hat = 0;    // 1: a pancake on the head, 2: a foam moustache, 3: a crumb
};

// Seated poses (on a seat or the floor): no legs standing, a lower head.
bool pose_seated(Pose pose);

// Draws a hero. `t` is milliseconds for idle breathing and blinking.
void draw_actor(Frame &f, const ActorDraw &a, uint32_t t);

// Top of the hero's head in world pixels, for speech bubbles and emotes.
int actor_top(const ActorDraw &a);

int item_sprite(Item item);

}  // namespace home
