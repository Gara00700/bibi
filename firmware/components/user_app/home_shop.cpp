#include "home_shop.h"

#include "home_gfx.h"

namespace home {
namespace {

struct Look {
    uint8_t index[6];
    uint32_t rgb[6];
    uint8_t count;
};

#define WALL_HALL {HC_PLUM, HC_PLUM_D, HC_PLUM_L, HC_PLUM_LZ, HC_PLUM_DLZ, HC_PLUM_LLZ}
#define THREE(a, b, c) {a, b, c, a, b, c}

const ShopItem items[shop_items] = {
    {"Мятные стены", 0, 1, 15}, {"Персиковые стены", 0, 1, 15}, {"Стены ночное небо", 0, 1, 15},
    {"Лимонная кухня", 1, 0, 15}, {"Розовая кухня", 1, 0, 15}, {"Сливочная кухня", 1, 0, 15},
    {"Сиреневая плитка", 2, 2, 15}, {"Мятная плитка", 2, 2, 15}, {"Персиковая плитка", 2, 2, 15},
    {"Лавандовый свитер Софы", 3, 1, 20}, {"Жёлтый свитер Софы", 3, 1, 20}, {"Мятный свитер Софы", 3, 1, 20},
    {"Синий кардиган Игоря", 4, 1, 20}, {"Бордовый кардиган Игоря", 4, 1, 20}, {"Горчичный кардиган Игоря", 4, 1, 20},
    {"Одеяло-небо", 5, 1, 40}, {"Розовое одеяло", 5, 1, 40}, {"Мятное одеяло", 5, 1, 40},
    {"Синий диван", 6, 1, 30}, {"Зелёный диван", 6, 1, 30},
    {"Мятные кружки", 7, 1, 10}, {"Жёлтые кружки", 7, 1, 10},
    {"Черничный диван", 6, 1, 30}, {"Плед Какао", 5, 1, 40},
    {"Лавандовая кухня", 1, 0, 15}, {"Плитка Море", 2, 2, 15},
    {"Свитер Клубника", 3, 1, 20}, {"Свитер Черника", 3, 1, 20},
    {"Кардиган Лес", 4, 1, 20}, {"Кардиган Космос", 4, 1, 20},
};

const Look looks[shop_items] = {
    {WALL_HALL, THREE(0x5E8F84, 0x4B7469, 0x6FA295), 6},
    {WALL_HALL, THREE(0xC98B73, 0xA9705C, 0xDB9E86), 6},
    {WALL_HALL, THREE(0x3E4A7A, 0x2F3A63, 0x4F5C8F), 6},
    {{HC_TEAL, HC_TEAL_D, HC_TEAL_L}, {0xC9B45E, 0xA8943F, 0xDBC872}, 3},
    {{HC_TEAL, HC_TEAL_D, HC_TEAL_L}, {0xC97E8E, 0xA86273, 0xDB93A1}, 3},
    {{HC_TEAL, HC_TEAL_D, HC_TEAL_L}, {0xD9C7A6, 0xBFAE8C, 0xE8D8BA}, 3},
    {{HC_TILE, HC_TILE_D, HC_TILE_L}, {0xC3B4E0, 0xA595C9, 0xDCD0F0}, 3},
    {{HC_TILE, HC_TILE_D, HC_TILE_L}, {0xB2E3C8, 0x92C9AA, 0xCDEFDB}, 3},
    {{HC_TILE, HC_TILE_D, HC_TILE_L}, {0xF2C9B0, 0xDCAE92, 0xF8DCCB}, 3},
    {{HC_PINK, HC_PINK_D}, {0xB79BE0, 0x9478C4}, 2},
    {{HC_PINK, HC_PINK_D}, {0xF6D365, 0xD9B240}, 2},
    {{HC_PINK, HC_PINK_D}, {0x8FD6B4, 0x6CB894}, 2},
    {{HC_GREEN, HC_GREEN_D}, {0x5B83C9, 0x4466A8}, 2},
    {{HC_GREEN, HC_GREEN_D}, {0xA8465C, 0x863247}, 2},
    {{HC_GREEN, HC_GREEN_D}, {0xC99A3E, 0xA67C2A}, 2},
    {{HC_BLANKET, HC_BLANKET_D, HC_BLANKET_L}, {0x7FA7D9, 0x5F86BA, 0xA6C4E8}, 3},
    {{HC_BLANKET, HC_BLANKET_D, HC_BLANKET_L}, {0xF2A0B5, 0xD47E96, 0xF8C2D0}, 3},
    {{HC_BLANKET, HC_BLANKET_D, HC_BLANKET_L}, {0x8FD1B0, 0x6DB390, 0xB4E3CB}, 3},
    {{HC_SOFA, HC_SOFA_D, HC_SOFA_L}, {0x5F7FC4, 0x4A65A3, 0x7E9AD6}, 3},
    {{HC_SOFA, HC_SOFA_D, HC_SOFA_L}, {0x5FA37A, 0x4A8562, 0x7FBB96}, 3},
    {{HC_MUG_S, HC_MUG_I}, {0x8FD6B4, 0x6CB894}, 2},
    {{HC_MUG_S, HC_MUG_I}, {0xF6D365, 0xD9B240}, 2},
    {{HC_SOFA, HC_SOFA_D, HC_SOFA_L}, {0x795C9D, 0x584271, 0x9A7CBC}, 3},
    {{HC_BLANKET, HC_BLANKET_D, HC_BLANKET_L}, {0xA96B53, 0x804936, 0xDBA88A}, 3},
    {{HC_TEAL, HC_TEAL_D, HC_TEAL_L}, {0xAA90C8, 0x8169A2, 0xCFB7E7}, 3},
    {{HC_TILE, HC_TILE_D, HC_TILE_L}, {0x80C7D1, 0x569EAD, 0xBCEAF0}, 3},
    {{HC_PINK, HC_PINK_D}, {0xEE819F, 0xBB4168}, 2},
    {{HC_PINK, HC_PINK_D}, {0x777EDF, 0x484EA5}, 2},
    {{HC_GREEN, HC_GREEN_D}, {0x3F7972, 0x24534D}, 2},
    {{HC_GREEN, HC_GREEN_D}, {0x554A81, 0x372C5A}, 2},
};

}  // namespace

const ShopItem &shop_item(int item) { return items[item >= 0 && item < shop_items ? item : 0]; }

bool shop_is_clothing(int item) {
    const auto slot = shop_item(item).slot;
    return slot == 3 || slot == 4;
}

void shop_apply(const int8_t worn[shop_slots], int preview) {
    clear_palette_overrides();
    for (int slot = 0; slot < shop_slots; ++slot) {
        int item = worn[slot];
        if (preview >= 0 && preview < shop_items && items[preview].slot == slot) item = preview;
        if (item < 0 || item >= shop_items || items[item].slot != slot) continue;
        const Look &look = looks[item];
        for (int i = 0; i < look.count; ++i) set_palette_override(look.index[i], look.rgb[i]);
    }
}

}  // namespace home
