#include "goals.h"

namespace goals {
namespace {

struct Info { const char *name, *about; int reward; };

constexpr Info infos[goal_count] = {
    {"Первое яйцо", "Вырастить первого малыша", 10},
    {"Взрослый", "Довести питомца до взрослого", 20},
    {"Золотце", "Вырастить Золотце", 30},
    {"Амурчик", "Вырастить общего Амурчика", 50},
    {"Свадьба", "Поженить питомцев", 30},
    {"Гость", "Сходить в гости 10 раз", 20},
    {"Идеальная неделя", "Неделя без ошибок ухода", 40},
    {"Коллекционер", "25 находок в альбоме", 30},
    {"Редкость", "Редкий питомец или лучше", 20},
    {"Легенда", "Легендарный питомец", 100},
    {"Копилка", "Заработать 500 монет", 20},
    {"Путешественник", "Пройти 10 000 шагов", 30},
    {"Дрессировщик", "Выучить все 4 трюка", 30},
    {"Игроман", "Сыграть 30 игр", 20},
};

}  // namespace

Progress fresh() {
    Progress p = {};
    p.version = progress_version;
    p.steps_day = -1;
    p.new_year = p.valentine = p.halloween = -1;
    return p;
}

bool valid(const Progress &p) { return p.version == progress_version && p.done >> goal_count == 0; }

const char *name(Goal goal) { return infos[static_cast<int>(goal)].name; }
const char *about(Goal goal) { return infos[static_cast<int>(goal)].about; }
int reward(Goal goal) { return infos[static_cast<int>(goal)].reward; }

uint32_t check(Progress &p, const Facts &f) {
    const bool reached[goal_count] = {
        f.hatched, f.adult, f.golden, f.cupid, f.married, p.visits >= 10, f.perfect_week, f.album_found >= 25,
        f.rare, f.legendary, f.earned >= 500, p.steps_total >= 10000, f.all_tricks, p.games >= 30,
    };
    uint32_t fresh_goals = 0;
    for (int i = 0; i < goal_count; ++i)
        if (reached[i] && !(p.done >> i & 1)) fresh_goals |= 1u << i;
    p.done |= fresh_goals;
    return fresh_goals;
}

int add_steps(Progress &p, int steps, int32_t day, int &coins) {
    coins = 0;
    if (steps <= 0) return 0;
    if (day != p.steps_day) {
        p.steps_day = day;
        p.steps_today = 0;
        p.step_coins_today = 0;
    }
    p.steps_total += static_cast<uint32_t>(steps);
    const int today = p.steps_today + steps;
    p.steps_today = static_cast<uint16_t>(today > 65000 ? 65000 : today);
    int rest = p.step_rest + steps, walks = 0;
    while (rest >= steps_per_walk) {
        rest -= steps_per_walk;
        ++walks;
        if (p.step_coins_today < walk_coins_a_day) {
            ++p.step_coins_today;
            ++coins;
        }
    }
    p.step_rest = static_cast<uint16_t>(rest);
    return walks;
}

Holiday holiday(int month, int day) {
    if ((month == 12 && day >= 25) || (month == 1 && day <= 8)) return Holiday::new_year;
    if (month == 2 && day == 14) return Holiday::valentine;
    if (month == 10 && day == 31) return Holiday::halloween;
    return Holiday::none;
}

bool celebrate(Progress &p, Holiday h, int year) {
    // New Year started in December belongs to the coming year.
    int16_t *last = h == Holiday::new_year ? &p.new_year : h == Holiday::valentine ? &p.valentine :
                    h == Holiday::halloween ? &p.halloween : nullptr;
    if (!last || *last >= year) return false;
    *last = static_cast<int16_t>(year);
    return true;
}

int holiday_coins(Holiday h) { return h == Holiday::new_year ? 30 : h == Holiday::valentine ? 30 : h == Holiday::halloween ? 20 : 0; }

}  // namespace goals
