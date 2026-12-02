#pragma once
// The keychain's album: every colour, pattern, eye colour, species and breed
// its pets have shown, and the pets it raised before. Kept by the keychain
// like the wallet, so it grows across generations. Pure logic.

#include <cstdint>
#include "genes.h"

namespace album {

constexpr int breed_count = 13;  // twelve dog breeds and the hybrid; new ones go at the end
const char *breed(int index);
// The breed of a dog or a hybrid; -1 for other species.
int breed_index(const genes::Genes &g);

struct Past {
    uint32_t genes;
    char name[24];
    uint8_t generation;
    uint8_t days;     // how long it lived
    uint8_t title;    // tama::Form
    uint8_t shared;   // the couple's pet
};

constexpr int history_size = 10;

struct Album {
    uint16_t version;
    uint32_t colors;     // one bit per genes colour
    uint8_t patterns;
    uint8_t eyes;
    uint8_t species;
    uint16_t breeds;
    uint8_t rarities;    // the rarest each pet reached, one bit per genes::Rarity
    uint8_t count;       // pets in history
    Past history[history_size];  // newest first
};

constexpr uint16_t album_version = 1;

Album empty();
bool valid(const Album &album);
// Adds what a pet shows; returns how many new things it found.
int discover(Album &album, uint32_t genes);
void remember(Album &album, const Past &pet);

// Found and total, for the album's pages.
struct Progress { int found, total; };
Progress progress(const Album &album);

}  // namespace album
