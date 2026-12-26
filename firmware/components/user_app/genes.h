#pragma once
// Looks of a pet: species, ears, tail, coat, colours, pattern and eyes.
//
// Genes are packed into 28 bits (32 with room to spare) so they fit in the pet state, the server's
// profile and the family header. A first egg gets random genes of the chosen
// species; a couple's egg takes each gene from the mother or the father, with
// a small chance of a mutation. Every gene has a rarity, and the pet's rarity
// is the rarest of them. Pure logic, the same on the keychain and in the tests.
//
// The fur pictures (pet_art.c) are painted in grey with colour regions; the
// keychain colours them from these genes when the pet hatches or grows, so
// colours and patterns cost no flash.

#include <cstdint>

namespace genes {

enum class Species : uint8_t { dog, cat, fox, bunny, panda };
constexpr int species_count = 5;

// Ears and tails of every species; a hybrid can wear another species' ears.
enum class Ears : uint8_t { dog_pointy, dog_floppy, dog_fluffy, cat, fox, bunny, panda };
constexpr int ears_count = 7;
enum class Tail : uint8_t { dog_curl, dog_fluffy, dog_short, cat, fox, bunny, panda };
constexpr int tail_count = 7;

enum class Coat : uint8_t { smooth, fluffy, curly, shaggy };
constexpr int coat_count = 4;

enum class Pattern : uint8_t { solid, spots, socks, mask, saddle, stripes, heart };
constexpr int pattern_count = 7;

enum class Eyes : uint8_t { brown, blue, green, odd, gold };
constexpr int eyes_count = 5;

// Colours, roughly from common to legendary. The last three are special:
// rainbow changes from head to paws, starry twinkles, ghost is see-through.
constexpr int color_count = 21;
constexpr uint8_t rainbow = 18, starry = 19, ghost = 20;

enum class Rarity : uint8_t { common, uncommon, rare, epic, legendary };
constexpr int rarity_count = 5;

struct Genes {
    Species species;
    Ears ears;
    Tail tail;
    Coat coat;
    uint8_t base;     // colour index
    uint8_t marking;  // colour of the pattern (and of panda patches, fox socks)
    Pattern pattern;
    Eyes eyes;
    bool long_body;   // a dachshund's long, low body (dogs only); bit 27
};

uint32_t pack(const Genes &g);
Genes unpack(uint32_t packed);
bool valid(uint32_t packed);

// xorshift32 as in tama.cpp; seed must not be 0.
uint32_t next(uint32_t &seed);

// luck 0..250 moves every roll towards the rarer end.
Genes random(Species species, uint32_t &seed, int luck = 0);
Genes inherit(const Genes &mother, const Genes &father, uint32_t &seed, int luck = 0);
// The glow-up of a well raised pet when it grows up: one of colour, pattern or
// eyes is rolled again, never worse than before. False when nothing changed.
bool glow_up(Genes &g, uint32_t &seed);

Rarity color_rarity(uint8_t color);
Rarity rarity(const Genes &g);
uint32_t color_rgb(uint8_t color);
const char *color_name(uint8_t color);
const char *species_name(Species species);   // "Щенок", "Котёнок", ...
const char *rarity_name(Rarity rarity);      // "Обычный", ..., "Легендарный"
const char *pattern_name(Pattern pattern);
const char *eyes_name(Eyes eyes);
// "Сиба", "Шпиц", ... for dogs, "Гибрид" when parts come from other
// species, otherwise the species.
const char *breed_name(const Genes &g);
uint32_t eye_rgb(Eyes eyes, int side);   // side -1 or 1 (odd eyes differ)

Ears native_ears(Species species);
Tail native_tail(Species species);

}  // namespace genes
