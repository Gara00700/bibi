#pragma once
// Coins and the shop. The wallet belongs to the keychain, not to the puppy:
// coins and clothes stay when a puppy dies or the couple's puppy takes over.
//
// Coins come from the mini-games, a daily gift, growing up and visits. They buy
// food that does more than the plain bowl, clothes the puppy wears, and the
// ring a grown-up puppy needs to propose. Pure logic, tested on the host.

#include <cstdint>
#include "tama.h"

namespace shop {

// Never renumber: the bag is stored by these numbers.
enum class Item : uint8_t {
    steak, cake, ice_cream, vitamins, bow, party_hat, glasses, crown, ring,
    // Rooms, in room::Place order.
    room_home, room_forest, room_park, room_beach, room_snow, room_space, room_cafe,
    // Furniture, in room::Furniture order.
    bed, rug, plant, floor_lamp, picture, toys, fir_tree, bowl,
    // Added later; numbers are kept, so sections are not in one run.
    santa_hat, rare_egg, heart_egg,
};
constexpr int item_count = 27;
constexpr uint8_t nothing_worn = 0xFF;
constexpr int first_room = static_cast<int>(Item::room_home), room_count = 7;
constexpr int first_furniture = static_cast<int>(Item::bed), furniture_count = 8;

enum class Kind : uint8_t { food, wear, ring, room, furniture, egg };
// The shop's sections, in this order.
constexpr int category_count = 6;
const char *category_name(Kind kind);

struct Info {
    const char *name;
    const char *about;  // one short line for the shop screen
    uint16_t price;
    Kind kind;
    tama::Care care;    // what feeding it does (food only)
};

const Info &info(Item item);

struct Wallet {
    uint16_t version;
    uint16_t coins;
    uint8_t stock[32];          // food, rings and eggs in the bag, by Item
    uint32_t owned;             // clothes, rooms and furniture bought, one bit per Item
    uint8_t worn;               // Item, or nothing_worn
    uint8_t room;               // the room shown: 0..room_count-1
    bool dark;                  // a black background instead of the room (saves battery)
    uint8_t placed;             // furniture standing in the room, one bit each
    int32_t gift_day;           // day number of the last daily gift
    uint32_t earned;            // all coins ever earned
};

constexpr uint16_t wallet_version = 2;
constexpr uint16_t most_coins = 9999;
constexpr uint8_t most_food = 9;
constexpr int start_coins = 20;
constexpr int daily_gift = 10;
constexpr int grow_reward = 10;
constexpr int visit_reward = 3;
constexpr int meet_reward = 5;    // the keychains met nearby (near.cpp), once in three hours

Wallet new_wallet();
bool valid(const Wallet &wallet);
// A wallet saved by the first version (only food, clothes and the ring).
bool from_version_1(const void *blob, unsigned size, Wallet &wallet);

enum class Buy : uint8_t { done, too_poor, have_it, bag_full };
Buy buy(Wallet &wallet, Item item);
// Kept in the bag and counted, like food.
inline bool counted(Kind kind) { return kind == Kind::food || kind == Kind::ring || kind == Kind::egg; }
// Takes one food, ring or egg out of the bag. False when there is none.
bool take(Wallet &wallet, Item item);
inline bool has(const Wallet &wallet, Item item) {
    const Kind kind = info(item).kind;
    return counted(kind) ? wallet.stock[static_cast<int>(item)] > 0
                                                     : (wallet.owned >> static_cast<int>(item)) & 1;
}
// Puts on a bought piece of clothing, or takes it off when it is worn.
bool wear(Wallet &wallet, Item item);
// Shows a bought room.
bool choose_room(Wallet &wallet, Item item);
// Puts bought furniture into the room, or takes it out.
bool place(Wallet &wallet, Item item);
inline bool placed(const Wallet &wallet, Item item) {
    return (wallet.placed >> (static_cast<int>(item) - first_furniture)) & 1;
}
void earn(Wallet &wallet, int coins);

// The first item of a shop section.
Item first_of(Kind kind);
// Coins for a finished game.
int guess_coins(int wins, bool won);
int catch_coins(int caught, bool won);
// The first time BIBI is used each day (day = local days since 1970). Returns
// the coins given, 0 when today's gift was already taken.
int take_daily_gift(Wallet &wallet, int32_t day);

}  // namespace shop
