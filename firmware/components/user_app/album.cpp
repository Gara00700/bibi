#include "album.h"

#include <cstring>

namespace album {
namespace {

const char *const breeds[breed_count] = {"Сиба-ину", "Корги", "Хаски",  "Лайка",      "Бигль", "Мопсик",
                                         "Спаниель", "Шпиц",  "Пушистик", "Пудель", "Гибрид",
                                         "Далматинец", "Такса"};
// "Далматинец" is spotted white spaniel; it counts as a spaniel-type find.

int bits(uint32_t value) {
    int n = 0;
    for (; value; value &= value - 1) ++n;
    return n;
}

template <typename T> bool add(T &field, int bit) {
    const T mask = static_cast<T>(1u << bit);
    if (field & mask) return false;
    field = static_cast<T>(field | mask);
    return true;
}

}  // namespace

const char *breed(int index) { return index >= 0 && index < breed_count ? breeds[index] : ""; }

int breed_index(const genes::Genes &g) {
    const char *name = genes::breed_name(g);
    for (int i = 0; i < breed_count; ++i)
        if (std::strcmp(name, breeds[i]) == 0) return i;
    return -1;
}

Album empty() {
    Album album = {};
    album.version = album_version;
    return album;
}

bool valid(const Album &album) {
    return album.version == album_version && album.count <= history_size && album.colors >> genes::color_count == 0;
}

int discover(Album &album, uint32_t packed) {
    if (!genes::valid(packed)) return 0;
    const genes::Genes g = genes::unpack(packed);
    int found = 0;
    found += add(album.colors, g.base);
    if (g.pattern != genes::Pattern::solid || g.species == genes::Species::panda || g.species == genes::Species::fox)
        found += add(album.colors, g.marking);
    found += add(album.patterns, static_cast<int>(g.pattern));
    found += add(album.eyes, static_cast<int>(g.eyes));
    found += add(album.species, static_cast<int>(g.species));
    const int index = breed_index(g);
    if (index >= 0) found += add(album.breeds, index);
    add(album.rarities, static_cast<int>(genes::rarity(g)));
    return found;
}

void remember(Album &album, const Past &pet) {
    const int keep = album.count < history_size ? album.count : history_size - 1;
    std::memmove(&album.history[1], &album.history[0], sizeof(Past) * keep);
    album.history[0] = pet;
    album.history[0].name[sizeof(pet.name) - 1] = '\0';
    album.count = static_cast<uint8_t>(keep + 1);
}

Progress progress(const Album &album) {
    return {bits(album.colors) + bits(album.patterns) + bits(album.eyes) + bits(album.species) + bits(album.breeds),
            genes::color_count + genes::pattern_count + genes::eyes_count + genes::species_count + breed_count};
}

}  // namespace album
