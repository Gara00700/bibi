#include "genes.h"

namespace genes {
namespace {

struct Color { const char *name; uint32_t rgb; Rarity rarity; };

constexpr Color colors[color_count] = {
    {"Рыжий", 0xE8964E, Rarity::common},
    {"Кремовый", 0xF2D7AE, Rarity::common},
    {"Коричневый", 0x9A6440, Rarity::common},
    {"Белый", 0xF7F2EB, Rarity::common},
    {"Чёрный", 0x4A4044, Rarity::common},
    {"Серый", 0xA4A6B0, Rarity::common},
    {"Золотой", 0xF4BE58, Rarity::uncommon},
    {"Шоколадный", 0x7A4C33, Rarity::uncommon},
    {"Серебристый", 0xD0D4DE, Rarity::uncommon},
    {"Персиковый", 0xFFB496, Rarity::uncommon},
    {"Огненный", 0xE8743A, Rarity::uncommon},
    {"Мятный", 0x9DE2C6, Rarity::rare},
    {"Лавандовый", 0xC3A6EF, Rarity::rare},
    {"Розовый", 0xF5A6C3, Rarity::rare},
    {"Голубой", 0x9AC6F3, Rarity::rare},
    {"Полночный", 0x3C4878, Rarity::epic},
    {"Вишнёвый", 0xB8435C, Rarity::epic},
    {"Солнечный", 0xFFD95A, Rarity::epic},
    {"Радужный", 0xFF8A8A, Rarity::legendary},
    {"Звёздный", 0x2E3466, Rarity::legendary},
    {"Призрачный", 0xE6EEFF, Rarity::legendary},
};

// Natural colours of each species: common for it whatever their global rarity.
constexpr uint8_t natural[species_count][6] = {
    /* dog   */ {0, 1, 2, 3, 4, 5},
    /* cat   */ {5, 0, 4, 3, 1, 2},
    /* fox   */ {10, 10, 10, 10, 3, 8},
    /* bunny */ {3, 5, 2, 1, 3, 5},
    /* panda */ {3, 3, 3, 3, 3, 3},
};
constexpr uint8_t uncommon_colors[] = {6, 7, 8, 9, 10};
constexpr uint8_t rare_colors[] = {11, 12, 13, 14};
constexpr uint8_t epic_colors[] = {15, 16, 17};
constexpr uint8_t legendary_colors[] = {rainbow, starry, ghost};

int roll(uint32_t &seed, int luck) {
    int r = static_cast<int>(next(seed) % 1000) + luck;
    if (r > 999) r = 999;
    if (r < 0) r = 0;
    return r < 600 ? 0 : r < 860 ? 1 : r < 960 ? 2 : r < 992 ? 3 : 4;
}

template <unsigned N> uint8_t pick(const uint8_t (&list)[N], uint32_t &seed) { return list[next(seed) % N]; }

bool is_natural(Species species, uint8_t color) {
    for (uint8_t c : natural[static_cast<int>(species)])
        if (c == color) return true;
    return false;
}

uint32_t luma(uint32_t rgb) { return ((rgb >> 16) * 3 + ((rgb >> 8) & 0xFF) * 6 + (rgb & 0xFF)) / 10; }

uint8_t random_color(Species species, uint32_t &seed, int luck) {
    switch (roll(seed, luck)) {
        case 0: return pick(natural[static_cast<int>(species)], seed);
        case 1: return pick(uncommon_colors, seed);
        case 2: return pick(rare_colors, seed);
        case 3: return pick(epic_colors, seed);
        default: return pick(legendary_colors, seed);
    }
}

uint8_t random_marking(Species species, uint8_t base, uint32_t &seed, int luck) {
    if (species == Species::panda || species == Species::fox) {
        // Panda patches and fox socks are dark unless a rare roll says otherwise.
        const int tier = roll(seed, luck / 2);
        if (tier >= 2) return tier == 2 ? pick(rare_colors, seed) : pick(epic_colors, seed);
        return species == Species::panda ? 4 : (next(seed) % 2 ? 4 : 2);
    }
    for (int tries = 0; tries < 6; ++tries) {
        const int tier = roll(seed, luck / 2);
        uint8_t color = tier == 0 ? (luma(colors[base].rgb) > 150 ? (next(seed) % 2 ? 4 : 2) : (next(seed) % 2 ? 3 : 1))
                                  : random_color(species, seed, luck / 2);
        if (color != base && color < rainbow) return color;
    }
    return base == 3 ? 4 : 3;
}

Pattern random_pattern(Species species, uint32_t &seed, int luck) {
    if (roll(seed, luck) >= 3 && next(seed) % 2) return Pattern::heart;
    struct Weight { Pattern pattern; int weight; };
    static constexpr Weight dog[] = {{Pattern::solid, 30}, {Pattern::spots, 20}, {Pattern::socks, 20},
                                     {Pattern::mask, 15}, {Pattern::saddle, 15}};
    static constexpr Weight cat[] = {{Pattern::solid, 25}, {Pattern::stripes, 35}, {Pattern::socks, 20},
                                     {Pattern::spots, 10}, {Pattern::mask, 10}};
    static constexpr Weight fox[] = {{Pattern::socks, 70}, {Pattern::solid, 20}, {Pattern::mask, 10}};
    static constexpr Weight bunny[] = {{Pattern::solid, 50}, {Pattern::spots, 30}, {Pattern::socks, 20}};
    static constexpr Weight panda[] = {{Pattern::solid, 100}};
    const Weight *list = dog;
    int count = 5;
    switch (species) {
        case Species::cat: list = cat; count = 5; break;
        case Species::fox: list = fox; count = 3; break;
        case Species::bunny: list = bunny; count = 3; break;
        case Species::panda: list = panda; count = 1; break;
        default: break;
    }
    int total = 0;
    for (int i = 0; i < count; ++i) total += list[i].weight;
    int r = static_cast<int>(next(seed) % static_cast<uint32_t>(total));
    for (int i = 0; i < count; ++i) {
        if (r < list[i].weight) return list[i].pattern;
        r -= list[i].weight;
    }
    return Pattern::solid;
}

Coat random_coat(Species species, uint32_t &seed) {
    const uint32_t r = next(seed) % 100;
    switch (species) {
        case Species::dog: return r < 40 ? Coat::smooth : r < 70 ? Coat::fluffy : r < 85 ? Coat::curly : Coat::shaggy;
        case Species::cat: return r < 60 ? Coat::smooth : Coat::fluffy;
        case Species::bunny: return r < 40 ? Coat::smooth : Coat::fluffy;
        default: return Coat::fluffy;
    }
}

Rarity pattern_rarity(Pattern pattern) {
    return pattern == Pattern::heart ? Rarity::epic :
           pattern == Pattern::mask || pattern == Pattern::saddle ? Rarity::uncommon : Rarity::common;
}

Rarity coat_rarity(Coat coat) { return coat == Coat::curly || coat == Coat::shaggy ? Rarity::uncommon : Rarity::common; }

Rarity color_for(Species species, uint8_t color) {
    return is_natural(species, color) ? Rarity::common : colors[color].rarity;
}

bool native_parts(const Genes &g) {
    if (g.species == Species::dog)
        return g.ears <= Ears::dog_fluffy && g.tail <= Tail::dog_short;
    return g.ears == native_ears(g.species) && g.tail == native_tail(g.species);
}

Rarity max(Rarity a, Rarity b) { return a > b ? a : b; }

}  // namespace

uint32_t next(uint32_t &seed) {
    uint32_t x = seed ? seed : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    seed = x;
    return x;
}

uint32_t pack(const Genes &g) {
    return static_cast<uint32_t>(g.species) | static_cast<uint32_t>(g.ears) << 3 |
           static_cast<uint32_t>(g.tail) << 6 | static_cast<uint32_t>(g.coat) << 9 |
           static_cast<uint32_t>(g.base) << 11 | static_cast<uint32_t>(g.marking) << 16 |
           static_cast<uint32_t>(g.pattern) << 21 | static_cast<uint32_t>(g.eyes) << 24 |
           static_cast<uint32_t>(g.long_body) << 27;
}

Genes unpack(uint32_t p) {
    return {static_cast<Species>(p & 7), static_cast<Ears>(p >> 3 & 7), static_cast<Tail>(p >> 6 & 7),
            static_cast<Coat>(p >> 9 & 3), static_cast<uint8_t>(p >> 11 & 31), static_cast<uint8_t>(p >> 16 & 31),
            static_cast<Pattern>(p >> 21 & 7), static_cast<Eyes>(p >> 24 & 7), (p >> 27 & 1) != 0};
}

bool valid(uint32_t p) {
    const Genes g = unpack(p);
    return (p >> 28) == 0 && (!g.long_body || g.species == Species::dog) && static_cast<int>(g.species) < species_count && static_cast<int>(g.ears) < ears_count &&
           static_cast<int>(g.tail) < tail_count && g.base < color_count && g.marking < color_count &&
           static_cast<int>(g.pattern) < pattern_count && static_cast<int>(g.eyes) < eyes_count;
}

Ears native_ears(Species species) {
    switch (species) {
        case Species::cat: return Ears::cat;
        case Species::fox: return Ears::fox;
        case Species::bunny: return Ears::bunny;
        case Species::panda: return Ears::panda;
        default: return Ears::dog_pointy;
    }
}

Tail native_tail(Species species) {
    switch (species) {
        case Species::cat: return Tail::cat;
        case Species::fox: return Tail::fox;
        case Species::bunny: return Tail::bunny;
        case Species::panda: return Tail::panda;
        default: return Tail::dog_curl;
    }
}

Genes random(Species species, uint32_t &seed, int luck) {
    // A common pet first; then the pet's rarity is rolled once and one gene
    // shows it, so most pets are common and few are legendary.
    Genes g = {};
    g.species = species;
    if (species == Species::dog) {
        g.ears = static_cast<Ears>(next(seed) % 3);
        g.tail = static_cast<Tail>(next(seed) % 3);
    } else {
        g.ears = native_ears(species);
        g.tail = native_tail(species);
    }
    g.coat = random_coat(species, seed);
    if (coat_rarity(g.coat) != Rarity::common) g.coat = Coat::fluffy;
    g.base = pick(natural[static_cast<int>(species)], seed);
    do g.pattern = random_pattern(species, seed, -1000);
    while (pattern_rarity(g.pattern) != Rarity::common);
    g.marking = random_marking(species, g.base, seed, -1000);
    g.eyes = Eyes::brown;
    const uint32_t which = next(seed) % 4;
    switch (roll(seed, luck)) {
        case 1:
            if (which == 0) g.base = pick(uncommon_colors, seed);
            else if (which == 1 && species == Species::dog) g.coat = next(seed) % 2 ? Coat::curly : Coat::shaggy;
            else if (which == 2 && species != Species::panda && species != Species::bunny)
                g.pattern = next(seed) % 2 ? Pattern::mask : Pattern::saddle;
            else g.eyes = Eyes::blue;
            break;
        case 2:
            if (which <= 1) g.base = pick(rare_colors, seed);
            else if (which == 2 && g.pattern != Pattern::solid) g.marking = pick(rare_colors, seed);
            else g.eyes = Eyes::green;
            break;
        case 3:
            if (which <= 1) g.base = pick(epic_colors, seed);
            else if (which == 2) g.pattern = Pattern::heart;
            else g.eyes = Eyes::odd;
            break;
        case 4:
            if (which <= 2) g.base = pick(legendary_colors, seed);
            else g.eyes = Eyes::gold;
            break;
        default:
            break;
    }
    if (g.marking == g.base) g.marking = g.base == 3 ? 4 : 3;
    // Rolled last, so the other genes stay what they were before dachshunds.
    if (species == Species::dog) g.long_body = next(seed) % 10 == 0;
    return g;
}

Genes inherit(const Genes &mother, const Genes &father, uint32_t &seed, int luck) {
    auto from = [&](auto a, auto b) { return next(seed) % 2 ? a : b; };
    Genes g = {};
    g.species = from(mother.species, father.species);
    g.ears = from(mother.ears, father.ears);
    g.tail = from(mother.tail, father.tail);
    g.coat = from(mother.coat, father.coat);
    g.base = from(mother.base, father.base);
    g.marking = from(mother.marking, father.marking);
    g.pattern = from(mother.pattern, father.pattern);
    g.eyes = from(mother.eyes, father.eyes);
    // Mutations: each gene has a small chance to come out new.
    const Genes fresh = random(g.species, seed, luck + 60);
    auto mutate = [&](auto &gene, auto value) { if (next(seed) % 100 < 7) gene = value; };
    mutate(g.base, fresh.base);
    mutate(g.marking, fresh.marking);
    mutate(g.pattern, fresh.pattern);
    mutate(g.eyes, fresh.eyes);
    mutate(g.coat, fresh.coat);
    if (g.marking == g.base) g.marking = g.base == 3 ? 4 : 3;
    // Rolled last, like in random(); only a dog has the long body.
    g.long_body = from(mother.long_body, father.long_body) && g.species == Species::dog;
    return g;
}

bool glow_up(Genes &g, uint32_t &seed) {
    const Rarity before = rarity(g);
    Genes tried = g;
    switch (next(seed) % 3) {
        case 0: tried.base = random_color(g.species, seed, 150); break;
        case 1: tried.pattern = random_pattern(g.species, seed, 150); break;
        default: tried.eyes = static_cast<Eyes>(roll(seed, 150)); break;
    }
    if (tried.marking == tried.base) tried.marking = tried.base == 3 ? 4 : 3;
    if (rarity(tried) <= before) return false;
    g = tried;
    return true;
}

Rarity color_rarity(uint8_t color) { return color < color_count ? colors[color].rarity : Rarity::common; }

Rarity rarity(const Genes &g) {
    Rarity r = color_for(g.species, g.base);
    const bool marked = g.pattern != Pattern::solid || g.species == Species::panda || g.species == Species::fox;
    if (marked) r = max(r, g.marking < rainbow ? color_for(g.species, g.marking) : Rarity::epic);
    r = max(r, pattern_rarity(g.pattern));
    r = max(r, static_cast<Rarity>(g.eyes));
    r = max(r, coat_rarity(g.coat));
    if (!native_parts(g)) r = max(r, Rarity::rare);
    return r;
}

uint32_t color_rgb(uint8_t color) { return color < color_count ? colors[color].rgb : 0xE8964E; }

const char *color_name(uint8_t color) { return color < color_count ? colors[color].name : "?"; }

const char *species_name(Species species) {
    static const char *const names[] = {"Щенок", "Котёнок", "Лисёнок", "Зайчик", "Панда"};
    return names[static_cast<int>(species) % species_count];
}

const char *rarity_name(Rarity rarity) {
    static const char *const names[] = {"Обычный", "Необычный", "Редкий", "Эпический", "Легендарный"};
    return names[static_cast<int>(rarity) % rarity_count];
}

const char *pattern_name(Pattern pattern) {
    static const char *const names[] = {"Однотонный", "Пятнистый", "В носочках", "В маске", "С чепраком",
                                        "Полосатый", "С сердечком"};
    return names[static_cast<int>(pattern) % pattern_count];
}

const char *eyes_name(Eyes eyes) {
    static const char *const names[] = {"Карие", "Голубые", "Зелёные", "Разные", "Золотые"};
    return names[static_cast<int>(eyes) % eyes_count];
}

const char *breed_name(const Genes &g) {
    if (!native_parts(g)) return "Гибрид";
    if (g.species != Species::dog) return species_name(g.species);
    if (g.long_body) return "Такса";
    if (g.coat == Coat::curly && g.ears == Ears::dog_floppy) return "Пудель";
    if (g.pattern == Pattern::spots && g.base == 3 && g.ears == Ears::dog_floppy) return "Далматинец";
    switch (g.ears) {
        case Ears::dog_pointy:
            return g.tail == Tail::dog_curl ? "Сиба-ину" : g.tail == Tail::dog_short ? "Корги" :
                   g.pattern == Pattern::mask ? "Хаски" : "Лайка";
        case Ears::dog_floppy:
            return g.tail == Tail::dog_short ? "Бигль" : g.tail == Tail::dog_curl ? "Мопсик" : "Спаниель";
        default:
            return g.tail == Tail::dog_short ? "Пушистик" : "Шпиц";
    }
}

uint32_t eye_rgb(Eyes eyes, int side) {
    switch (eyes) {
        case Eyes::blue: return 0x3C6FB8;
        case Eyes::green: return 0x3E8F5A;
        case Eyes::odd: return side < 0 ? 0x3C6FB8 : 0xB8862E;
        case Eyes::gold: return 0xD9A520;
        default: return 0x2A1C24;
    }
}

}  // namespace genes
