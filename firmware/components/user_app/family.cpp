#include "family.h"

#include <cinttypes>
#include <cstdio>

namespace family {

Family start(const Header &header) {
    Family family = {};
    family.version = family_version;
    family.header = header;
    family.checkpoint = tama::family_egg(header.started, header.generation, header.seed,
                                         static_cast<tama::Form>(header.mother),
                                         static_cast<tama::Form>(header.father));
    return family;
}

bool apply(Family &family, const Action &action) {
    if (action.n != family.applied + 1 || static_cast<int>(action.care) >= tama::care_count) return false;
    tama::care(family.checkpoint, action.care, action.at);
    family.applied = action.n;
    return true;
}

tama::State view(const Family &family, const Pending *pending, int count, int64_t now) {
    tama::State state = family.checkpoint;
    for (int i = 0; i < count; ++i)
        tama::care(state, pending[i].care, pending[i].at > state.updated ? pending[i].at : state.updated);
    tama::advance(state, now);
    return state;
}

bool valid(const Family &family) {
    return family.version == family_version && family.header.id && tama::valid(family.checkpoint) &&
           family.checkpoint.shared && family.header.mother < tama::form_count &&
           family.header.father < tama::form_count;
}

bool parse_header(const char *line, Header &header) {
    unsigned long id, seed;
    long long started;
    unsigned generation, mother, father;
    int used = 0;
    if (std::sscanf(line, "FAMILY %lu %lld %lu %u %u %u%n", &id, &started, &seed, &generation, &mother, &father,
                    &used) != 6 || (line[used] && line[used] != '\n'))
        return false;
    if (!id || id > UINT32_MAX || seed > UINT32_MAX || started <= 0 || !generation || generation > 255 ||
        mother >= tama::form_count || father >= tama::form_count)
        return false;
    header = {static_cast<uint32_t>(id), started, static_cast<uint32_t>(seed), static_cast<uint8_t>(generation),
              static_cast<uint8_t>(mother), static_cast<uint8_t>(father)};
    return true;
}

bool parse_action(const char *line, Action &action) {
    unsigned long n;
    long long at;
    unsigned care;
    int used = 0;
    if (std::sscanf(line, "%lu %lld %u%n", &n, &at, &care, &used) != 3 || (line[used] && line[used] != '\n'))
        return false;
    if (!n || n > UINT32_MAX || at <= 0 || care >= static_cast<unsigned>(tama::care_count)) return false;
    action = {static_cast<uint32_t>(n), at, static_cast<tama::Care>(care)};
    return true;
}

}  // namespace family
