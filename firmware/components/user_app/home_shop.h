#pragma once
// The flat's shop on the keychain: what each item looks like. An item recolours
// a few palette entries (walls, a sweater, the blanket...), so a preview is
// just a relight. Numbers, slots and prices match vps-api/home_shop.py; new
// items go at the end.

#include <cstdint>

namespace home {

constexpr int shop_items = 30;
constexpr int shop_slots = 8;
static_assert(shop_items <= 32);

struct ShopItem {
    const char *name;
    uint8_t slot;     // 0 hall walls, 1 kitchen, 2 bathroom tiles, 3 Sofa's sweater, 4 Igor's cardigan,
                      // 5 blanket, 6 sofa, 7 mugs
    uint8_t room;     // where to show it: 0 kitchen, 1 hall, 2 bathroom
    uint16_t price;
};

const ShopItem &shop_item(int item);
bool shop_is_clothing(int item);

// The palette with these items on: worn[slot] = item or -1; preview overrides its slot.
void shop_apply(const int8_t worn[shop_slots], int preview);

}  // namespace home
