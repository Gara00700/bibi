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
    {"Дом", "Уютная комната", 0, Kind::room, Care::meal},
    {"Лес", "Ели, а ночью светлячки", 60, Kind::room, Care::meal},
    {"Парк", "Скамейка и бабочки", 50, Kind::room, Care::meal},
    {"Пляж", "Море и тёплый песок", 80, Kind::room, Care::meal},
    {"Зима", "Снег и ёлочки", 80, Kind::room, Care::meal},
    {"Космос", "Звёзды и планеты", 120, Kind::room, Care::meal},
    {"Кафе", "Кофе, булочки, уют", 70, Kind::room, Care::meal},
    {"Лежанка", "Мягкое место для сна", 40, Kind::furniture, Care::meal},
    {"Коврик", "Под лапки", 25, Kind::furniture, Care::meal},
    {"Цветок", "Зелень в комнате", 20, Kind::furniture, Care::meal},
    {"Торшер", "Тёплый свет", 35, Kind::furniture, Care::meal},
    {"Картина", "Красиво на стене", 30, Kind::furniture, Care::meal},
    {"Игрушки", "Коробка с мячиками", 30, Kind::furniture, Care::meal},
    {"Ёлка", "Новогодняя, с огоньками", 50, Kind::furniture, Care::meal},
    {"Миска", "Своя миска у лежанки", 15, Kind::furniture, Care::meal},
    {"Шапка", "Новогодняя, с помпоном", 60, Kind::wear, Care::meal},
    {"Редкое яйцо", "Яйцо станет редким питомцем", 150, Kind::egg, Care::meal},
    {"Сердечное яйцо", "Малыш с сердечком", 220, Kind::egg, Care::meal},
};

// The first version of the wallet, for loading old saves.
struct WalletV1 {
    uint16_t version;
    uint16_t coins;
    uint8_t stock[9];
    uint16_t owned;
    uint8_t worn;
    int32_t gift_day;
    uint32_t earned;
};

}  // namespace

const Info &info(Item item) { return items[static_cast<int>(item)]; }

const char *category_name(Kind kind) {
    static const char *const names[] = {"Еда", "Одежда", "Особое", "Комнаты", "Мебель", "Яйца"};
    return names[static_cast<int>(kind)];
}

Wallet new_wallet() {
    Wallet wallet = {};
    wallet.version = wallet_version;
    wallet.coins = start_coins;
    wallet.worn = nothing_worn;
    wallet.gift_day = -1;
    wallet.owned = 1u << first_room;  // the home comes free
    return wallet;
}

bool from_version_1(const void *blob, unsigned size, Wallet &wallet) {
    WalletV1 old;
    if (size != sizeof(old)) return false;
    __builtin_memcpy(&old, blob, sizeof(old));
    if (old.version != 1) return false;
    wallet = new_wallet();
    wallet.coins = old.coins > most_coins ? most_coins : old.coins;
    for (int i = 0; i < 9; ++i) wallet.stock[i] = old.stock[i] > most_food ? most_food : old.stock[i];
    wallet.owned |= old.owned & 0x1FF;
    wallet.worn = old.worn;
    wallet.gift_day = old.gift_day;
    wallet.earned = old.earned;
    if (!valid(wallet)) wallet.worn = nothing_worn;
    return true;
}

bool valid(const Wallet &wallet) {
    if (wallet.version != wallet_version || wallet.coins > most_coins) return false;
    for (uint8_t count : wallet.stock)
        if (count > most_food) return false;
    if (wallet.owned >> item_count || wallet.room >= room_count || wallet.placed >> furniture_count) return false;
    if (wallet.worn != nothing_worn &&
        (wallet.worn >= item_count || info(static_cast<Item>(wallet.worn)).kind != Kind::wear ||
         !has(wallet, static_cast<Item>(wallet.worn))))
        return false;
    return true;
}

Buy buy(Wallet &wallet, Item item) {
    const Info &about = info(item);
    const int index = static_cast<int>(item);
    if ((about.kind == Kind::wear || about.kind == Kind::room || about.kind == Kind::furniture) && has(wallet, item))
        return Buy::have_it;
    if (about.kind == Kind::ring && wallet.stock[index] >= 1) return Buy::have_it;
    if ((about.kind == Kind::food || about.kind == Kind::egg) && wallet.stock[index] >= most_food) return Buy::bag_full;
    if (wallet.coins < about.price) return Buy::too_poor;
    wallet.coins -= about.price;
    if (counted(about.kind)) ++wallet.stock[index];
    else wallet.owned |= 1u << index;
    return Buy::done;
}

bool take(Wallet &wallet, Item item) {
    uint8_t &count = wallet.stock[static_cast<int>(item)];
    if (!counted(info(item).kind) || !count) return false;
    --count;
    return true;
}

bool wear(Wallet &wallet, Item item) {
    if (info(item).kind != Kind::wear || !has(wallet, item)) return false;
    const auto index = static_cast<uint8_t>(item);
    wallet.worn = wallet.worn == index ? nothing_worn : index;
    return true;
}

bool choose_room(Wallet &wallet, Item item) {
    if (info(item).kind != Kind::room || !has(wallet, item)) return false;
    wallet.room = static_cast<uint8_t>(static_cast<int>(item) - first_room);
    wallet.dark = false;
    return true;
}

bool place(Wallet &wallet, Item item) {
    if (info(item).kind != Kind::furniture || !has(wallet, item)) return false;
    wallet.placed ^= static_cast<uint8_t>(1u << (static_cast<int>(item) - first_furniture));
    return true;
}

Item first_of(Kind kind) {
    for (int i = 0; i < item_count; ++i)
        if (items[i].kind == kind) return static_cast<Item>(i);
    return Item::steak;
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
