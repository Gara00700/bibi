// Host tests for the pet rules (tama.cpp), the shop (shop.cpp) and the
// couple's shared puppy (family.cpp) in components/user_app.
//
//   python3 firmware/tools/tama/run_tests.py
#include <cstring>
#include <cmath>
#include <cstdio>
#include <string>

#include "album.h"
#include "family.h"
#include "goals.h"
#include "shop.h"
#include "tama.h"

using namespace tama;

static int failures;
#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

constexpr int64_t t0 = 1'780'000'000;
constexpr int64_t minute = 60, hour = 3600, day = 86400;

static State hatched(uint32_t seed = 1234) {
    State s = new_egg(t0, 1, seed);
    CHECK(care(s, Care::hatch, t0) == Result::done);
    return s;
}

// A keeper who answers every call within a few minutes. Returns the state at `until`.
static void raise_well(State &s, int64_t until, bool discipline = true) {
    for (int64_t t = s.updated; t < until; t += 5 * minute) {
        advance(s, t);
        if (s.phase != Phase::alive) return;
        if (s.misbehaving && discipline) care(s, Care::scold, t);
        if (s.asleep && s.light_on) care(s, Care::sleep, t);
        if (s.asleep) continue;
        if (sick(s)) care(s, Care::heal, t);
        if (level(s, Need::food) < 50) care(s, Care::meal, t);
        if (level(s, Need::fun) < 50) care(s, Care::game_won, t);
        if (s.poops) care(s, Care::flush, t);
        if (level(s, Need::clean) < 50) care(s, Care::wash, t);
        if (level(s, Need::energy) < 25) care(s, Care::sleep, t);
    }
    advance(s, until);
}

static void egg_hatches_as_a_baby() {
    State s = new_egg(t0);
    CHECK(s.phase == Phase::egg && s.generation == 1);
    CHECK(care(s, Care::meal, t0) == Result::unavailable);
    advance(s, t0 + 100 * hour);  // an egg does not starve
    CHECK(s.phase == Phase::egg);
    CHECK(care(s, Care::hatch, t0 + 100 * hour) == Result::done);
    CHECK(s.phase == Phase::alive && s.stage == Stage::baby && s.form == Form::baby);
    CHECK(s.born == t0 + 100 * hour);
}

static void grows_through_stages() {
    State s = hatched();
    raise_well(s, t0 + 2 * hour);
    CHECK(s.stage == Stage::child && s.form == Form::child);
    raise_well(s, t0 + 25 * hour);
    CHECK(s.stage == Stage::teen);
    CHECK(s.form == Form::teen_good);
    raise_well(s, t0 + 73 * hour);
    CHECK(s.stage == Stage::adult);
    CHECK(s.form == Form::adult_golden || s.form == Form::adult_spotty);
    CHECK(s.lifespan >= 14 * day && s.lifespan <= 21 * day);
    CHECK(std::fabs(s.weight - ideal_weight(s)) < ideal_weight(s) * 0.35f);
}

static void good_care_lives_two_to_three_weeks() {
    State s = hatched(99);
    raise_well(s, t0 + 30 * day);
    CHECK(s.phase == Phase::dead);
    CHECK(s.death == Death::old_age);
    CHECK(s.died - s.born >= 14 * day && s.died - s.born <= 21 * day);
    CHECK(care(s, Care::hatch, t0 + 30 * day) == Result::done);
    CHECK(s.phase == Phase::egg && s.generation == 2);
}

static void no_discipline_grows_a_different_adult() {
    State s = hatched(77);
    raise_well(s, t0 + 74 * hour, false);
    CHECK(s.stage == Stage::adult);
    CHECK(s.discipline == 0);
    CHECK(s.form != Form::adult_golden);
    CHECK(s.mistakes > 0);  // ignored mischief counts as a mistake
}

static void neglect_kills_and_makes_mistakes() {
    State s = hatched();
    advance(s, t0 + 6 * hour);
    CHECK(s.phase == Phase::alive);
    CHECK(s.mistakes >= 1);  // the baby was left hungry for more than 15 minutes
    advance(s, t0 + 3 * day);
    CHECK(s.phase == Phase::dead);
    CHECK(s.death != Death::old_age && s.death != Death::none);
}

static void poops_appear_and_flush() {
    State s = hatched();
    CHECK(care(s, Care::flush, t0) == Result::nothing);
    advance(s, t0 + 45 * minute);
    CHECK(s.poops >= 1);
    CHECK(care(s, Care::flush, t0 + 45 * minute) == Result::done);
    CHECK(s.poops == 0);
}

static void treats_make_it_fat() {
    State s = hatched();
    raise_well(s, t0 + 26 * hour);
    const float before = s.weight;
    for (int i = 0; i < 6; ++i) {
        const int64_t t = t0 + 26 * hour + i * 4 * hour;
        advance(s, t);
        s.misbehaving = false;
        while (care(s, Care::treat, t) == Result::done) {}
    }
    CHECK(s.weight > before);
    State t = hatched();
    raise_well(t, t0 + 26 * hour);
    while (care(t, Care::treat, t0 + 26 * hour) == Result::done) {}
    CHECK(care(t, Care::treat, t0 + 26 * hour) == Result::not_hungry);
}

static void mischief_and_scolding() {
    State s = hatched();
    raise_well(s, t0 + 2 * hour);
    CHECK(care(s, Care::scold, t0 + 2 * hour) == Result::unfair);
    // Run until it misbehaves.
    int64_t t = t0 + 2 * hour;
    while (!s.misbehaving && t < t0 + 20 * hour) {
        t += 10 * minute;
        advance(s, t);
        if (s.asleep) care(s, Care::wake, t);
        if (level(s, Need::food) < 40) care(s, Care::meal, t);
    }
    CHECK(s.misbehaving);
    CHECK(calling(s));
    const float food = level(s, Need::food);
    if (food < 90) CHECK(care(s, Care::meal, t) == Result::naughty);
    CHECK(care(s, Care::scold, t) == Result::done);
    CHECK(s.discipline == 25);
    CHECK(!s.misbehaving);
}

static void sleep_and_the_light() {
    State s = hatched();
    raise_well(s, t0 + 5 * hour);
    CHECK(care(s, Care::sleep, t0 + 5 * hour) == Result::not_tired || s.asleep);
    // Let it tire itself out.
    State t = s;
    int64_t when = t0 + 5 * hour;
    if (t.asleep) care(t, Care::wake, when);
    while (!t.asleep && when < t0 + 40 * hour) {
        when += 10 * minute;
        advance(t, when);
        if (t.misbehaving) care(t, Care::scold, when);
        if (level(t, Need::food) < 40) care(t, Care::meal, when);
        if (level(t, Need::fun) < 40) care(t, Care::treat, when);
    }
    CHECK(t.asleep && t.light_on);
    CHECK(calling(t));
    const int mistakes = t.mistakes;
    advance(t, when + 20 * minute);  // nobody turned the light off
    CHECK(t.mistakes == mistakes + 1);
    CHECK(care(t, Care::sleep, when + 20 * minute) == Result::done);
    CHECK(!t.light_on && t.asleep);
    CHECK(!calling(t));
}

static void medicine_cures() {
    State s = hatched();
    raise_well(s, t0 + 30 * hour);
    s.need[static_cast<int>(Need::health)] = 10;
    CHECK(sick(s));
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::still_sick);
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::done);
    CHECK(!sick(s));
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::not_sick);
}

static void same_seed_same_pet() {
    State a = hatched(5), b = hatched(5);
    raise_well(a, t0 + 80 * hour);
    raise_well(b, t0 + 80 * hour);
    CHECK(a.form == b.form && a.poops == b.poops && a.mistakes == b.mistakes);
    for (int i = 0; i < need_count; ++i) CHECK(a.need[i] == b.need[i]);
}

static void one_jump_equals_many_small_steps() {
    State a = hatched(), b = hatched();
    advance(a, t0 + 20 * hour);
    for (int64_t t = t0; t <= t0 + 20 * hour; t += 7) advance(b, t);
    for (int i = 0; i < need_count; ++i) CHECK(std::fabs(a.need[i] - b.need[i]) < 1.0f);
    CHECK(a.poops == b.poops);
}

static void petting_is_throttled() {
    State s = hatched();
    CHECK(care(s, Care::pet, t0 + 10) == Result::done);
    CHECK(care(s, Care::pet, t0 + 20) == Result::too_soon);
    CHECK(care(s, Care::pet, t0 + 41) == Result::done);
}

static void loaded_states_are_checked() {
    State s = hatched();
    CHECK(valid(s));
    s.need[0] = 140;
    CHECK(!valid(s));
    s = hatched();
    s.version = 1;
    CHECK(!valid(s));
    s = hatched();
    s.poops = 9;
    CHECK(!valid(s));
}

static void shop_food() {
    State s = hatched();
    advance(s, t0 + 2 * hour);
    s.need[0] = 20;
    CHECK(care(s, Care::steak, s.updated) == Result::done);
    CHECK(level(s, Need::food) >= 89);
    CHECK(care(s, Care::steak, s.updated) == Result::done);  // 90 %: still room
    CHECK(care(s, Care::steak, s.updated) == Result::not_hungry);
    s.need[0] = 50;
    s.need[1] = 30;
    const float weight = s.weight;
    CHECK(care(s, Care::cake, s.updated) == Result::done);
    CHECK(level(s, Need::fun) >= 64 && s.weight > weight);
    CHECK(care(s, Care::ice_cream, s.updated) == Result::done);
    s.need[4] = 100;
    CHECK(care(s, Care::vitamins, s.updated) == Result::not_sick);
    s.need[4] = 60;  // not sick yet, but vitamins still help
    CHECK(care(s, Care::vitamins, s.updated) == Result::done && level(s, Need::health) >= 84);
    s.need[1] = 40;
    CHECK(care(s, Care::visit, s.updated) == Result::done && level(s, Need::fun) >= 54);
}

static const uint32_t mom = genes::pack({genes::Species::cat, genes::Ears::cat, genes::Tail::cat,
                                          genes::Coat::smooth, 5, 4, genes::Pattern::stripes, genes::Eyes::green, false});
static const uint32_t dad = genes::pack({genes::Species::dog, genes::Ears::dog_floppy, genes::Tail::dog_short,
                                          genes::Coat::fluffy, 0, 3, genes::Pattern::socks, genes::Eyes::brown, false});

static State family_puppy(uint32_t seed = 77) {
    State s = family_egg(t0, 2, seed, mom, dad);
    CHECK(s.shared && s.parent_genes[0] == mom && genes::valid(s.genes));
    CHECK(care(s, Care::hatch, t0) == Result::done);
    return s;
}

// Raised until just before growing up, then grown with the given record.
static void grow_with(State &s, int stage_mistakes, float discipline) {
    raise_well(s, t0 + 71 * hour);
    CHECK(s.stage == Stage::teen);
    s.stage_mistakes = static_cast<uint8_t>(stage_mistakes);
    s.discipline = discipline;
    s.misbehaving = false;
    advance(s, t0 + 72 * hour + minute);
    CHECK(s.stage == Stage::adult);
}

static void shared_pet_takes_after_its_parents() {
    State best = family_puppy();
    grow_with(best, 0, 80);
    CHECK(best.form == Form::adult_cupid);
    // Every gene comes from one of the parents (or, rarely, a mutation).
    int from_parents = 0, total = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const genes::Genes g = looks(family_puppy(seed));
        const genes::Genes a = genes::unpack(mom), b = genes::unpack(dad);
        CHECK(g.species == a.species || g.species == b.species);
        CHECK(g.ears == a.ears || g.ears == b.ears);
        from_parents += (g.base == a.base || g.base == b.base) + (g.eyes == a.eyes || g.eyes == b.eyes);
        total += 2;
    }
    CHECK(from_parents * 100 >= total * 80);
    State neglected = family_puppy();
    grow_with(neglected, 6, 0);
    CHECK(neglected.form != Form::adult_cupid);
    // A pet of its own never becomes a Cupid.
    State own = hatched();
    grow_with(own, 0, 80);
    CHECK(own.form == Form::adult_golden);
    // Two keepers: a few more days of life; the family goes on after it.
    const int64_t own_life = 21 * day - best.mistakes * 12 * hour;
    CHECK(best.lifespan == (own_life < 14 * day ? 14 * day : own_life) + 3 * day);
    CHECK(can_marry(own) && !can_marry(best));
    advance(best, best.born + best.lifespan + hour);
    CHECK(best.phase == Phase::dead);
    CHECK(care(best, Care::hatch, best.updated) == Result::done);
    CHECK(best.phase == Phase::egg && best.shared && best.generation == 3 && best.parent_genes[1] == dad);
}

static void dachshunds() {
    using namespace genes;
    uint32_t seed = 4242;
    int long_dogs = 0;
    for (int i = 0; i < 1000; ++i) {
        const Genes g = random(Species::dog, seed);
        long_dogs += g.long_body;
        CHECK(unpack(pack(g)).long_body == g.long_body && valid(pack(g)));
        if (g.long_body && g.ears != Ears::dog_floppy) CHECK(std::strcmp(breed_name(g), "Такса") == 0);
    }
    CHECK(long_dogs > 50 && long_dogs < 160);   // about one dog in ten
    CHECK(random(Species::cat, seed).long_body == false);
    Genes cat = random(Species::cat, seed);
    cat.long_body = true;
    CHECK(!valid(pack(cat)));                    // only dogs have it
    CHECK(!valid(1u << 28));
    // Two dachshunds have dachshund pups; a cat pup never gets the long body.
    Genes mom = random(Species::dog, seed), dad = random(Species::dog, seed);
    mom.long_body = dad.long_body = true;
    for (int i = 0; i < 50; ++i) {
        const Genes pup = inherit(mom, dad, seed);
        CHECK(pup.long_body == (pup.species == Species::dog));
    }
    album::Album a = album::empty();
    Genes taksa = random(Species::dog, seed);
    taksa.long_body = true;
    taksa.ears = Ears::dog_floppy;
    taksa.tail = Tail::dog_short;
    CHECK(album::breed_index(taksa) == 12 && album::discover(a, pack(taksa)) > 0);
    Genes dalmatian = taksa;
    dalmatian.long_body = false;
    dalmatian.base = 3;
    dalmatian.pattern = Pattern::spots;
    dalmatian.coat = Coat::smooth;
    CHECK(album::breed_index(dalmatian) == 11);
}

static void genes_and_rarity() {
    using namespace genes;
    uint32_t seed = 99;
    int counts[rarity_count] = {};
    bool hybrid = false;
    for (int i = 0; i < 3000; ++i) {
        const Genes g = random(static_cast<Species>(i % species_count), seed);
        const uint32_t packed = pack(g);
        CHECK(valid(packed));
        const Genes back = unpack(packed);
        CHECK(back.base == g.base && back.pattern == g.pattern && back.ears == g.ears && back.eyes == g.eyes);
        if (g.species != Species::dog) CHECK(g.ears == native_ears(g.species));
        ++counts[static_cast<int>(rarity(g))];
    }
    // Mostly common, legendary ones exist but are few.
    std::printf("rarity of 3000 random pets: %d %d %d %d %d\n", counts[0], counts[1], counts[2], counts[3], counts[4]);
    CHECK(counts[0] > counts[1] && counts[1] > counts[3] && counts[4] > 0 && counts[4] < 150);
    for (int i = 0; i < 200; ++i) {
        const Genes kid = inherit(unpack(mom), unpack(dad), seed);
        hybrid |= std::string(breed_name(kid)) == "Гибрид";
    }
    CHECK(hybrid);  // a cat with dog ears, or the other way round
    CHECK(!valid(1u << 30) && !valid(7));
    const Genes shiba = {Species::dog, Ears::dog_pointy, Tail::dog_curl, Coat::smooth, 0, 3, Pattern::solid, Eyes::brown, false};
    CHECK(std::string(breed_name(shiba)) == "Сиба-ину" && rarity(shiba) == Rarity::common);
    Genes star = shiba;
    star.base = starry;
    CHECK(rarity(star) == Rarity::legendary);
    // Luck makes rare rolls more likely.
    uint32_t a = 5, b = 5;
    int plain = 0, lucky = 0;
    for (int i = 0; i < 1000; ++i) {
        plain += rarity(random(Species::dog, a)) >= Rarity::rare;
        lucky += rarity(random(Species::dog, b, 200)) >= Rarity::rare;
    }
    CHECK(lucky > plain);
}

static void species_personality_and_tricks() {
    State s = new_egg(t0, 1, 321);
    choose_species(s, genes::Species::panda);
    CHECK(s.chosen && looks(s).species == genes::Species::panda && looks(s).ears == genes::Ears::panda);
    CHECK(care(s, Care::hatch, t0) == Result::done);
    choose_species(s, genes::Species::cat);  // too late: it hatched
    CHECK(looks(s).species == genes::Species::panda);
    advance(s, t0 + 2 * hour);
    s.need[2] = 80;
    for (int i = 0; i < 3; ++i) {
        CHECK(care(s, Care::train_spin, s.updated + i) == Result::done);
        s.need[2] = 80;
    }
    CHECK(knows(s, 2) && !knows(s, 0));
    // A glutton gets hungry faster than a lazy one.
    State glutton = hatched(), lazy = hatched();
    glutton.personality = Personality::glutton;
    lazy.personality = Personality::lazy;
    advance(glutton, t0 + 2 * hour);
    advance(lazy, t0 + 2 * hour);
    CHECK(level(glutton, Need::food) < level(lazy, Need::food));
    CHECK(level(lazy, Need::energy) > level(glutton, Need::energy));
    // After death the next egg of its own keeps the species.
    State old = hatched();
    choose_species(old, genes::Species::fox);
    old.phase = Phase::dead;
    old.genes = genes::pack(genes::random(genes::Species::fox, old.seed));
    CHECK(care(old, Care::hatch, t0 + day) == Result::done && looks(old).species == genes::Species::fox);
}

static void special_eggs() {
    State s = new_egg(t0, 1, 99, genes::Species::bunny);
    const genes::Rarity before = genes::rarity(looks(s));
    CHECK(special_egg(s, 1234, true));
    CHECK(looks(s).species == genes::Species::bunny && looks(s).pattern == genes::Pattern::heart);
    CHECK(genes::rarity(looks(s)) >= before && genes::valid(s.genes) && looks(s).marking != looks(s).base);
    // Every special egg is rare or better.
    int rare = 0;
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        State e = new_egg(t0, 1, seed, genes::Species::dog);
        special_egg(e, seed * 7919, false);
        rare += genes::rarity(looks(e)) >= genes::Rarity::rare;
    }
    CHECK(rare == 200);
    // Not for a hatched pet or a shared egg.
    CHECK(care(s, Care::hatch, t0) == Result::done);
    CHECK(!special_egg(s, 5, false));
    State shared = family_egg(t0, 2, 7, s.genes, s.genes);
    CHECK(!special_egg(shared, 5, false));
    // A shared egg takes the care action instead: the same on both keychains.
    State other = shared;
    CHECK(care(shared, Care::heart_egg, t0 + 10) == Result::done);
    CHECK(care(other, Care::heart_egg, t0 + 10) == Result::done && other.genes == shared.genes);
    CHECK(looks(shared).pattern == genes::Pattern::heart && genes::rarity(looks(shared)) >= genes::Rarity::rare);
    CHECK(looks(shared).species == genes::Species::bunny);   // both parents are bunnies
    CHECK(care(s, Care::rare_egg, t0 + 10) == Result::unavailable);   // hatched already
}

// The care of two keepers over three days, as the server would list it.
static int keeper_actions(family::Action *out, int capacity, int64_t started) {
    int count = 0;
    auto add = [&](int64_t at, Care care) {
        if (count < capacity) out[count] = {static_cast<uint32_t>(count + 1), at, care}, ++count;
    };
    add(started + minute, Care::hatch);
    for (int64_t t = started + 20 * minute; t < started + 75 * hour; t += 47 * minute) {
        add(t, Care::meal);
        add(t + 5, Care::flush);
        add(t + 9, Care::game_won);
        if ((t / minute) % 5 == 0) add(t + 12, Care::scold);
        if ((t / minute) % 3 == 0) add(t + 20, Care::wash);
    }
    return count;
}

static bool same_puppy(const State &a, const State &b) {
    for (int i = 0; i < need_count; ++i)
        if (a.need[i] != b.need[i]) return false;
    return a.phase == b.phase && a.stage == b.stage && a.form == b.form && a.poops == b.poops &&
           a.mistakes == b.mistakes && a.seed == b.seed && a.updated == b.updated && a.weight == b.weight &&
           a.discipline == b.discipline && a.misbehaving == b.misbehaving && a.asleep == b.asleep;
}

static void both_keychains_show_the_same_shared_puppy() {
    const family::Header header = {9, t0, 4242, 3, mom, dad};
    static family::Action actions[600];
    const int count = keeper_actions(actions, 600, t0);
    CHECK(count > 100);
    // One keychain gets everything at once; the other in small pieces, looking
    // at the puppy (with its own unconfirmed action on top) in between.
    family::Family a = family::start(header), b = family::start(header);
    for (int i = 0; i < count; ++i) CHECK(family::apply(a, actions[i]));
    for (int i = 0; i < count; ++i) {
        if (i % 9 == 0) {
            const family::Pending mine = {actions[i].at, actions[i].care};
            const State shown = family::view(b, &mine, 1, actions[i].at + 30);
            CHECK(shown.phase != Phase::dead);
        }
        CHECK(family::apply(b, actions[i]));
    }
    CHECK(same_puppy(a.checkpoint, b.checkpoint));
    CHECK(a.checkpoint.phase == Phase::alive && a.checkpoint.stage == Stage::adult && a.checkpoint.shared);
    // A pending action shows the same as the confirmed one.
    family::Family c = family::start(header);
    for (int i = 0; i + 1 < count; ++i) family::apply(c, actions[i]);
    const family::Pending last = {actions[count - 1].at, actions[count - 1].care};
    CHECK(same_puppy(family::view(c, &last, 1, t0 + 80 * hour), family::view(a, nullptr, 0, t0 + 80 * hour)));
    // Out of order or unknown actions are refused.
    family::Family d = family::start(header);
    CHECK(!family::apply(d, actions[1]));
    CHECK(!family::apply(d, {1, t0, static_cast<Care>(40)}));
    CHECK(d.applied == 0 && family::valid(d));
}

static void server_lines_are_parsed() {
    family::Header header;
    CHECK(family::parse_header("FAMILY 3 1780000000 123456 2 8 9\n", header));
    CHECK(header.id == 3 && header.started == 1780000000 && header.seed == 123456 && header.generation == 2 &&
          header.mother == 8 && header.father == 9);
    CHECK(!family::parse_header("FAMILY 3 1780000000 123456 2 8 7\n", header));  // species 7 does not exist
    CHECK(!family::parse_header("FAMILY 3 1780000000 123456 2 6\n", header));
    CHECK(!family::parse_header("FAMILY 3 1780000000 123456 2 6 5 x\n", header));
    family::Action action;
    CHECK(family::parse_action("17 1780000060 9\n", action) && action.n == 17 && action.care == Care::game_won);
    CHECK(family::parse_action("17 1780000060 23\n", action) && action.care == Care::heart_egg);
    CHECK(!family::parse_action("17 1780000060 24\n", action));
    CHECK(!family::parse_action("0 1780000060 1\n", action));
}

static void shop_and_coins() {
    using namespace shop;
    Wallet w = new_wallet();
    CHECK(valid(w) && w.coins == start_coins && w.worn == nothing_worn);
    CHECK(buy(w, Item::ring) == Buy::too_poor && w.coins == start_coins);
    CHECK(buy(w, Item::steak) == Buy::done && w.coins == start_coins - 12 && has(w, Item::steak));
    CHECK(take(w, Item::steak) && !take(w, Item::steak));
    earn(w, 500);
    CHECK(buy(w, Item::bow) == Buy::done && buy(w, Item::bow) == Buy::have_it);
    CHECK(wear(w, Item::bow) && w.worn == static_cast<uint8_t>(Item::bow));
    CHECK(wear(w, Item::bow) && w.worn == nothing_worn);
    CHECK(!wear(w, Item::crown));
    CHECK(buy(w, Item::ring) == Buy::done && buy(w, Item::ring) == Buy::have_it);
    for (int i = 0; i < 9; ++i) buy(w, Item::ice_cream);
    CHECK(buy(w, Item::ice_cream) == Buy::bag_full);
    CHECK(valid(w));
    CHECK(take_daily_gift(w, 20000) == daily_gift && take_daily_gift(w, 20000) == 0);
    CHECK(take_daily_gift(w, 20001) == daily_gift);
    CHECK(guess_coins(4, true) == 13 && catch_coins(11, true) == 10 && catch_coins(3, false) == 1);
    earn(w, 20000);
    CHECK(w.coins == most_coins && valid(w));
    w.worn = static_cast<uint8_t>(Item::crown);  // not bought
    CHECK(!valid(w));
    for (int i = 0; i < item_count; ++i)
        CHECK(info(static_cast<Item>(i)).price > 0 || static_cast<Item>(i) == Item::room_home);
    // Rooms and furniture.
    Wallet r = new_wallet();
    CHECK(has(r, Item::room_home) && !has(r, Item::room_space) && r.room == 0);
    CHECK(!choose_room(r, Item::room_space) && !place(r, Item::rug));
    earn(r, 500);
    CHECK(buy(r, Item::room_space) == Buy::done && buy(r, Item::room_space) == Buy::have_it);
    CHECK(choose_room(r, Item::room_space) && r.room == 5);
    CHECK(buy(r, Item::rug) == Buy::done && place(r, Item::rug) && placed(r, Item::rug));
    CHECK(place(r, Item::rug) && !placed(r, Item::rug) && valid(r));
    CHECK(!take(r, Item::rug));
    // Later goods: the bowl stands in the room, eggs are kept in the bag.
    CHECK(buy(r, Item::bowl) == Buy::done && place(r, Item::bowl) && placed(r, Item::bowl) && valid(r));
    CHECK(buy(r, Item::rare_egg) == Buy::done && has(r, Item::rare_egg) && take(r, Item::rare_egg));
    CHECK(!has(r, Item::rare_egg) && first_of(Kind::egg) == Item::rare_egg && first_of(Kind::wear) == Item::bow);
    CHECK(buy(r, Item::santa_hat) == Buy::done && wear(r, Item::santa_hat) && valid(r));
    // An old wallet keeps its coins and clothes.
    struct { uint16_t version, coins; uint8_t stock[9]; uint16_t owned; uint8_t worn; int32_t gift_day;
             uint32_t earned; } old = {1, 321, {2, 0, 0, 0, 0, 0, 0, 0, 1}, 1u << 6, 6, 20000, 900};
    Wallet moved;
    CHECK(from_version_1(&old, sizeof(old), moved) && moved.coins == 321 && moved.stock[0] == 2 &&
          moved.stock[8] == 1 && has(moved, Item::glasses) && moved.worn == 6 && has(moved, Item::room_home) &&
          valid(moved));
    CHECK(info(Item::cake).care == Care::cake);
}

static void album_collects_finds_and_history() {
    album::Album a = album::empty();
    CHECK(album::valid(a) && album::progress(a).found == 0 && album::progress(a).total == 51);
    CHECK(album::discover(a, mom) >= 4);   // a striped grey cat with green eyes
    CHECK(album::discover(a, mom) == 0);   // nothing new the second time
    const int before = album::progress(a).found;
    CHECK(album::discover(a, dad) > 0 && album::progress(a).found > before);
    CHECK(album::breed_index(genes::unpack(dad)) == 4);  // floppy ears and a short tail: a beagle
    CHECK(album::breed_index(genes::unpack(mom)) == -1);
    for (int i = 0; i < 14; ++i) {
        album::Past pet = {mom, "Мурка", static_cast<uint8_t>(i + 1), 18, 4, 0};
        album::remember(a, pet);
    }
    CHECK(a.count == album::history_size && a.history[0].generation == 14 && a.history[9].generation == 5);
    CHECK(std::string(a.history[0].name) == "Мурка" && album::valid(a));
}

static void goals_walks_and_holidays() {
    goals::Progress p = goals::fresh();
    CHECK(goals::valid(p));
    goals::Facts f = {};
    CHECK(goals::check(p, f) == 0);
    f.hatched = f.adult = true;
    const uint32_t first = goals::check(p, f);
    CHECK(first == 3u && goals::check(p, f) == 0);  // first egg and grown up, once
    int coins = 0;
    CHECK(goals::add_steps(p, 250, 100, coins) == 0 && coins == 0);
    CHECK(goals::add_steps(p, 400, 100, coins) == 2 && coins == 2 && p.steps_today == 650);
    goals::add_steps(p, 30000, 100, coins);
    CHECK(p.step_coins_today == goals::walk_coins_a_day);  // the coin limit of a day
    goals::add_steps(p, 300, 101, coins);
    CHECK(coins == 1 && p.steps_today == 300 && p.steps_total == 30950);
    CHECK(goals::check(p, f) == 1u << static_cast<int>(goals::Goal::walker));
    CHECK(goals::holiday(12, 31) == goals::Holiday::new_year && goals::holiday(1, 5) == goals::Holiday::new_year);
    CHECK(goals::holiday(2, 14) == goals::Holiday::valentine && goals::holiday(7, 1) == goals::Holiday::none);
    CHECK(goals::celebrate(p, goals::Holiday::valentine, 2027) && !goals::celebrate(p, goals::Holiday::valentine, 2027));
    CHECK(goals::celebrate(p, goals::Holiday::valentine, 2028));
    for (int i = 0; i < goals::goal_count; ++i) CHECK(goals::reward(static_cast<goals::Goal>(i)) > 0);
}

int main() {
    egg_hatches_as_a_baby();
    grows_through_stages();
    good_care_lives_two_to_three_weeks();
    no_discipline_grows_a_different_adult();
    neglect_kills_and_makes_mistakes();
    poops_appear_and_flush();
    treats_make_it_fat();
    mischief_and_scolding();
    sleep_and_the_light();
    medicine_cures();
    same_seed_same_pet();
    one_jump_equals_many_small_steps();
    petting_is_throttled();
    loaded_states_are_checked();
    shop_food();
    shared_pet_takes_after_its_parents();
    genes_and_rarity();
    dachshunds();
    species_personality_and_tricks();
    special_eggs();
    both_keychains_show_the_same_shared_puppy();
    server_lines_are_parsed();
    shop_and_coins();
    album_collects_finds_and_history();
    goals_walks_and_holidays();
    std::printf(failures ? "%d check(s) failed\n" : "all pet, shop and family tests passed\n", failures);
    return failures ? 1 : 0;
}
