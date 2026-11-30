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

enum class Item : uint8_t { steak, cake, ice_cream, vitamins, bow, party_hat, glasses, crown, ring };
constexpr int item_count = 9;
constexpr uint8_t nothing_worn = 0xFF;

enum class Kind : uint8_t { food, wear, ring };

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
    uint8_t stock[item_count];  // food and rings in the bag
    uint16_t owned;             // clothes bought, one bit per Item
    uint8_t worn;               // Item, or nothing_worn
    int32_t gift_day;           // day number of the last daily gift
    uint32_t earned;            // all coins ever earned
};

constexpr uint16_t wallet_version = 1;
constexpr uint16_t most_coins = 9999;
constexpr uint8_t most_food = 9;
constexpr int start_coins = 20;
constexpr int daily_gift = 10;
constexpr int grow_reward = 10;
constexpr int visit_reward = 3;

Wallet new_wallet();
bool valid(const Wallet &wallet);

enum class Buy : uint8_t { done, too_poor, have_it, bag_full };
Buy buy(Wallet &wallet, Item item);
// Takes one food or ring out of the bag. False when there is none.
bool take(Wallet &wallet, Item item);
inline bool has(const Wallet &wallet, Item item) {
    return info(item).kind == Kind::wear ? (wallet.owned >> static_cast<int>(item)) & 1
                                         : wallet.stock[static_cast<int>(item)] > 0;
}
// Puts on a bought piece of clothing, or takes it off when it is worn.
bool wear(Wallet &wallet, Item item);
void earn(Wallet &wallet, int coins);

// Coins for a finished game.
int guess_coins(int wins, bool won);
int catch_coins(int caught, bool won);
// The first time BIBI is used each day (day = local days since 1970). Returns
// the coins given, 0 when today's gift was already taken.
int take_daily_gift(Wallet &wallet, int32_t day);

}  // namespace shop
