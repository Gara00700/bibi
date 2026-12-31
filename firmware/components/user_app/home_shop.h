#pragma once
#include <cstdint>

namespace home {

constexpr int shop_items = 50;
constexpr int legacy_shop_slots = 8;
constexpr int shop_slots = 14;
static_assert(shop_items <= 64);

enum ShopSlot : uint8_t {
    hall_walls, kitchen_walls, bath_tiles, sofa_top, igor_top, blanket, couch, mugs,
    sofa_bottom, igor_bottom, sofa_sleepwear, igor_sleepwear, sofa_accessory, igor_accessory,
};

enum class Cut : uint8_t { original, dress, skirt, shorts, pajama, tee, bow, earrings, necklace, glasses, pin };

struct ShopItem {
    const char *name;
    uint8_t slot;
    uint8_t room;
    uint16_t price;
    Cut cut = Cut::original;
    uint8_t accent = 0;
};

struct ShopStyle {
    int coins = -1;
    uint64_t owned = 0;
    int8_t worn[shop_slots];
};

const ShopItem &shop_item(int item);
int shop_owner(int item);  // 0 Sofa, 1 Igor, -1 interior
bool shop_is_clothing(int item);
const ShopItem *shop_active(ShopSlot slot);
bool shop_parse_style(const char *line, ShopStyle &style);
void shop_apply(const int8_t worn[shop_slots], int preview);

}  // namespace home
