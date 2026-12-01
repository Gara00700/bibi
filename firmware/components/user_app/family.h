#pragma once
// The couple's shared puppy.
//
// After the wedding the server keeps one list of care actions for the couple,
// each with a number and a time (vps-api/pets.py). Both keychains start from
// the same egg (the family's seed and the parents' forms) and apply the same
// actions in the same order with the rules of tama.cpp, so they show the same
// puppy without the server knowing the rules. Times on the server never go
// backwards, so applying an action never needs to undo an earlier one.
//
// Actions made on this keychain show at once (Pending) and are replaced by the
// server's copy when it comes back.

#include <cstdint>
#include "tama.h"

namespace family {

struct Header {
    uint32_t id;
    int64_t started;
    uint32_t seed;
    uint8_t generation;
    uint8_t mother, father;  // tama::Form of the two parents
};

struct Action {
    uint32_t n;      // 1, 2, 3, ... per family
    int64_t at;
    tama::Care care;
};

struct Pending {
    int64_t at;
    tama::Care care;
};

struct Family {
    uint16_t version;
    Header header;
    uint32_t applied;        // number of the last action in checkpoint
    tama::State checkpoint;  // the puppy right after that action
};

constexpr uint16_t family_version = 1;

Family start(const Header &header);
// Applies the next action from the server. False when it is not the next one
// (then nothing changes).
bool apply(Family &family, const Action &action);
// What the screen shows: the checkpoint, the local actions on top, moved to now.
tama::State view(const Family &family, const Pending *pending, int count, int64_t now);
bool valid(const Family &family);

// Lines of GET pet/family: "FAMILY <id> <started> <seed> <generation> <mother> <father>"
// and "<n> <at> <care>".
bool parse_header(const char *line, Header &header);
bool parse_action(const char *line, Action &action);

}  // namespace family
