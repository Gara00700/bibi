#include "shop.h"

namespace shop {
namespace {

using tama::Care;

constexpr Info items[item_count] = {
    {"Стейк", "Сытный обед", 12, Kind::food, Care::steak},
    {"Торт", "Много радости, но полнит", 18, Kind::food, Care::cake},
    {"Мороженое", "Радость и немного сытости", 8, Kind::food, Care::ice_cream},
    {"Витамины", "Здоровье, даже без болезни", 20, Kind::food, Care::vitamins},
    {"Бантик", "Надеть на ушко", 30, Kind::wear, Care::meal},
    {"Колпак", "Праздничный колпачок", 45, Kind::wear, Care::meal},
    {"Очки", "Модные очки", 60, Kind::wear, Care::meal},
    {"Корона", "Для настоящего короля", 150, Kind::wear, Care::meal},
    {"Кольцо", "Для предложения руки и лапы", 100, Kind::ring, Care::meal},
};

}  // namespace

const Info &info(Item item) { return items[static_cast<int>(item)]; }

Wallet new_wallet() {
    Wallet wallet = {};
    wallet.version = wallet_version;
    wallet.coins = start_coins;
    wallet.worn = nothing_worn;
    wallet.gift_day = -1;
    return wallet;
}

bool valid(const Wallet &wallet) {
    if (wallet.version != wallet_version || wallet.coins > most_coins) return false;
    for (uint8_t count : wallet.stock)
        if (count > most_food) return false;
    if (wallet.owned >> item_count) return false;
    if (wallet.worn != nothing_worn &&
        (wallet.worn >= item_count || info(static_cast<Item>(wallet.worn)).kind != Kind::wear ||
         !has(wallet, static_cast<Item>(wallet.worn))))
        return false;
    return true;
}

Buy buy(Wallet &wallet, Item item) {
    const Info &about = info(item);
    const int index = static_cast<int>(item);
    if (about.kind == Kind::wear && has(wallet, item)) return Buy::have_it;
    if (about.kind == Kind::ring && wallet.stock[index] >= 1) return Buy::have_it;
    if (about.kind == Kind::food && wallet.stock[index] >= most_food) return Buy::bag_full;
    if (wallet.coins < about.price) return Buy::too_poor;
    wallet.coins -= about.price;
    if (about.kind == Kind::wear) wallet.owned |= 1u << index;
    else ++wallet.stock[index];
    return Buy::done;
}

bool take(Wallet &wallet, Item item) {
    uint8_t &count = wallet.stock[static_cast<int>(item)];
    if (info(item).kind == Kind::wear || !count) return false;
    --count;
    return true;
}

bool wear(Wallet &wallet, Item item) {
    if (info(item).kind != Kind::wear || !has(wallet, item)) return false;
    const auto index = static_cast<uint8_t>(item);
    wallet.worn = wallet.worn == index ? nothing_worn : index;
    return true;
}

void earn(Wallet &wallet, int coins) {
    if (coins <= 0) return;
    const int total = wallet.coins + coins;
    wallet.coins = static_cast<uint16_t>(total > most_coins ? most_coins : total);
    wallet.earned += static_cast<uint32_t>(coins);
}

int guess_coins(int wins, bool won) { return wins * 2 + (won ? 5 : 0); }

int catch_coins(int caught, bool won) { return caught / 2 + (won ? 5 : 0); }

int take_daily_gift(Wallet &wallet, int32_t day) {
    if (day <= wallet.gift_day) return 0;
    wallet.gift_day = day;
    earn(wallet, daily_gift);
    return daily_gift;
}

}  // namespace shop
