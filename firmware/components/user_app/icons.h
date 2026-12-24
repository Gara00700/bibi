#pragma once
// Care icons drawn with LVGL primitives: the care menu, the needs ring on the
// home screen and the puppy's thought bubbles share them.

#include <cstdint>
#include "lvgl.h"

namespace icons {

enum class Icon : uint8_t {
    bowl, bone, ball, bubbles, moon, sun, medicine, egg, heart, poop, broom, lamp, exclaim, games,
    // The shop: coins, its goods in shop::Item order, the bag and the visit house.
    coin, steak, cake, ice_cream, vitamins, bow, party_hat, glasses, crown, ring, bag, house,
    // Faces of the species, in genes::Species order.
    face_dog, face_cat, face_fox, face_bunny, face_panda,
    // Rooms (the home uses house) and furniture.
    forest, park, beach, snow, space, cafe, bed, rug, plant, floor_lamp, picture, toys, fir_tree,
    gift, tree, paw, jump, memory,
    santa_hat, rare_egg, heart_egg,
    fish, maze, snake, hand, pencil, mood,
};
constexpr Icon species_icon(int species) { return static_cast<Icon>(static_cast<int>(Icon::face_dog) + species); }
// The icon of a shop::Item (as int).
constexpr Icon item_icon(int item) {
    return item < 9 ? static_cast<Icon>(static_cast<int>(Icon::steak) + item) :
           item == 9 ? Icon::house : item <= 22 ? static_cast<Icon>(static_cast<int>(Icon::forest) + item - 10) :
           item == 23 ? Icon::bowl : static_cast<Icon>(static_cast<int>(Icon::santa_hat) + item - 24);
}

// Colours of the four needs (food, fun, energy, clean) and health.
constexpr uint32_t food_color = 0xFFB45B;
constexpr uint32_t fun_color = 0xFFD95B;
constexpr uint32_t energy_color = 0x9DB8FF;
constexpr uint32_t clean_color = 0x6FDCCB;
constexpr uint32_t health_color = 0xFF6F86;
constexpr uint32_t coin_color = 0xFFC94D;

// size is the side of the square the icon fills; behind is the colour under
// it (the moon cuts its crescent with it). opa fades the whole icon.
void draw(lv_layer_t *layer, Icon icon, float cx, float cy, float size, uint32_t behind,
          lv_opa_t opa = LV_OPA_COVER);

}  // namespace icons
