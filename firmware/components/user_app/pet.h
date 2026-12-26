#pragma once
// The puppy on BIBI's main screen.
//
// Fur layers come from pet_art.c; the face is drawn live, so every mood has
// its own eyes, brows and mouth. Head, ears and tail hang on springs: tilting
// BIBI leans the puppy, shaking it makes the ears flop and the head wobble.
// Call pet_update() regularly (every 20-40 ms) with the LVGL lock held.

#include <cstdint>
#include "lvgl.h"

enum class PetMood : uint8_t {
    idle,       // looks around, blinks, wags a little
    happy,      // being petted: smiling eyes, blush, fast wag
    excited,    // hops, sparkles, tongue out
    love,       // heart eyes, floating hearts
    sleepy,     // heavy eyelids, droopy ears
    surprised,  // round eyes, small mouth, ears up
    dizzy,      // after a shake: spiral eyes, stars, wobbly head
    grumpy,     // shaken too often: frown, ears back
    curious,    // head tilt, one ear up, question mark
    sad,        // lonely: big shiny eyes, droopy ears
    hot,        // panting with a sweat drop
    cold,       // shivering
    boop,       // nose was tapped: eyes squeezed shut
    hungry,     // pleading eyes, ears down
    sick,       // heavy eyes, thermometer
    eating,     // happy eyes, chewing, head down to the bowl
    refuse,     // shakes the head: does not want that now
    bath,       // squeezed eyes, wet ears, foam
    playing,    // chases the ball
    healed,     // medicine helped: happy with green sparkles
    naughty,    // misbehaving: cheeky squint, tongue out
};

// Baby and child have big eyes, an old dog grey brows and whiskers.
enum class PetAge : uint8_t { young, grown, old };

// Things the puppy uses while a care action plays.
enum class PetProp : uint8_t { none, bowl, bone, ball };

void pet_init(lv_obj_t *parent);
void pet_set_visible(bool visible);
// Mood the puppy returns to when no temporary emotion is showing.
void pet_set_base(PetMood mood);
// Shows an emotion for duration_ms, then returns to the base mood.
void pet_show(PetMood mood, uint32_t duration_ms);
PetMood pet_current_mood();
// Gaze towards a point on the screen while a finger is on it.
void pet_look(int screen_x, int screen_y);
void pet_release_look();
// Accelerometer tilt, -100..100 on each axis; the puppy leans with it.
void pet_lean(int x, int y);
// Sudden movement, 0..100. Strong shakes make the puppy dizzy.
void pet_shake(int strength);
// sleep: 0 awake .. 1000 fully asleep (drives eyelids and breathing).
void pet_update(uint32_t now, int sleep);
// True when a screen point is on the puppy's nose.
bool pet_is_nose(int screen_x, int screen_y);
// Shows a prop for duration_ms; the bowl and the bone empty over that time.
void pet_prop(PetProp prop, uint32_t duration_ms);
// Thought bubble with a care icon (icons::Icon as int), or -1 for none.
void pet_want(int icon);
// True when a screen point is on the thought bubble.
bool pet_is_want(int screen_x, int screen_y);
// 0 clean .. 100 very dirty: muddy spots on the fur.
void pet_set_dirt(int dirt);
// Egg instead of the puppy; cracks 0..4. pet_egg_tap() makes it wobble.
void pet_set_egg(bool egg, int cracks);
void pet_egg_tap();
// Looks of the pet: its genes (genes.h), its size for the stage and a few
// touches from how it was raised.
enum : uint8_t { pet_look_shine = 1, pet_look_shaggy = 2, pet_look_cupid = 4 };
struct PetLook {
    uint32_t genes;
    uint16_t scale_milli;  // 900 grown up; 580 baby, 700 child, 800 teen
    uint8_t flags;
};
// Colours and scales the pieces of the new look; on failure the old look stays.
void pet_set_look(const PetLook &look);
void pet_set_age(PetAge age);
// Poops next to the puppy, 0..4.
void pet_set_poops(int poops);
// Clothes from the shop (shop::Item as int: bow, party hat, glasses, crown), -1 for none.
void pet_set_wear(int item);
// Moves the puppy sideways, to make room for a guest. 0 is the middle.
void pet_set_offset(int dx);
// A still, smiling puppy in any form: the partner's puppy on a visit and both
// puppies at the wedding. parent nullptr: on the home screen next to the puppy.
// slot 0..6 (3..6: the grandparents in the tree); cx is the head's middle, ground the line
// under the paws, size relative to the puppy on the home screen. love: heart eyes.
void pet_portrait_show(int slot, lv_obj_t *parent, const PetLook &look, int cx, int ground, float size, bool love);
void pet_portrait_move(int slot, int cx, int ground);
// Hides it and frees its fur layers.
void pet_portrait_hide(int slot);
