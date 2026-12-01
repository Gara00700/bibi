#include "pet_link.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_port_bsp.h"
#include "photo_sync.h"

namespace {

constexpr const char *TAG = "PET_LINK";
constexpr int queue_capacity = 8;
constexpr int max_actions = 200;  // one page of GET pet/family
constexpr TickType_t report_every = pdMS_TO_TICKS(30 * 60 * 1000);

struct Profile {
    int phase = -1, stage = -1, form = -1, generation = -1;
    uint32_t genes = 0;
    char name[32] = "";
    bool operator==(const Profile &other) const {
        return phase == other.phase && stage == other.stage && form == other.form && generation == other.generation &&
               genes == other.genes && std::strcmp(name, other.name) == 0;
    }
};

struct Queued {
    family::Pending action;
    uint32_t n;  // the server's number once posted, 0 before
};

// Everything below is shared between the LVGL task and the sync task and is
// only touched with the LVGL lock held.
Profile wanted, reported;
TickType_t reported_at;
PetRequest request = PetRequest::none;
uint32_t request_arg;
char family_name[32];
bool family_name_waiting;
uint32_t seen_event;
Queued queue[queue_capacity];
int queued;
uint32_t family_id, family_applied;

// Sync task only.
char reply[64];
char page[96 + max_actions * 32];
family::Action actions[max_actions];

void to_hex(const char *text, char *out, size_t capacity) {
    static const char digits[] = "0123456789abcdef";
    size_t n = 0;
    for (const unsigned char *c = reinterpret_cast<const unsigned char *>(text); *c && n + 2 < capacity; ++c) {
        out[n++] = digits[*c >> 4];
        out[n++] = digits[*c & 15];
    }
    out[n] = '\0';
}

// "-" or hex of UTF-8 bytes; false for anything else.
bool from_hex(const char *hex, char *out, size_t capacity) {
    out[0] = '\0';
    if (std::strcmp(hex, "-") == 0) return true;
    size_t n = 0;
    for (const char *c = hex; c[0] && c[1]; c += 2) {
        auto value = [](char d) { return d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1; };
        const int hi = value(c[0]), lo = value(c[1]);
        if (hi < 0 || lo < 0 || n + 1 >= capacity) return false;
        out[n++] = static_cast<char>(hi << 4 | lo);
    }
    out[n] = '\0';
    return std::strlen(hex) % 2 == 0;
}

bool call(const char *path, bool post, char *out, size_t capacity) {
    size_t received = 0;
    if (!bibi_device_call(path, post, out, capacity, received)) return false;
    out[received] = '\0';
    return true;
}

void drop_confirmed() {
    int kept = 0;
    for (int i = 0; i < queued; ++i)
        if (!queue[i].n || queue[i].n > family_applied) queue[kept++] = queue[i];
    queued = kept;
}

// Fetches the family's actions after `after` and hands them to the app.
// Returns false when the server could not be reached.
bool fetch_family(uint32_t id, uint32_t after) {
    for (int pages = 0; pages < 10; ++pages) {
        char path[48];
        std::snprintf(path, sizeof(path), "pet/family?after=%" PRIu32, after);
        if (!call(path, false, page, sizeof(page))) return false;
        char *line = page;
        char *end = std::strchr(line, '\n');
        if (!end) return false;
        *end = '\0';
        family::Header header;
        if (!family::parse_header(line, header)) return false;
        if (header.id != id) after = 0;  // a new family starts from its first action
        FamilyNames names = {};
        line = end + 1;
        if (std::strncmp(line, "NAMES ", 6) == 0 && (end = std::strchr(line, '\n'))) {
            *end = '\0';
            char a[72] = "", b[72] = "", c[72] = "";
            if (std::sscanf(line + 6, "%71s %71s %71s", a, b, c) == 3) {
                from_hex(a, names.pet, sizeof(names.pet));
                from_hex(b, names.mother, sizeof(names.mother));
                from_hex(c, names.father, sizeof(names.father));
            }
            line = end + 1;
        }
        int count = 0;
        for (; *line && count < max_actions; line = end + 1) {
            end = std::strchr(line, '\n');
            if (!end) break;
            *end = '\0';
            if (!family::parse_action(line, actions[count])) return false;
            ++count;
        }
        if (!lvgl_lock(1000)) return false;
        bibi_pet_actions(header, names, actions, count);  // calls pet_link_family()
        drop_confirmed();
        id = family_id;
        after = family_applied;
        lvgl_unlock();
        if (count < max_actions) return true;
    }
    return true;
}

}  // namespace

void pet_link_report(int phase, int stage, int form, int generation, uint32_t genes, const char *name) {
    wanted.phase = phase;
    wanted.stage = stage;
    wanted.form = form;
    wanted.generation = generation;
    wanted.genes = genes;
    std::snprintf(wanted.name, sizeof(wanted.name), "%s", name ? name : "");
}

void pet_link_name_family(const char *name) {
    std::snprintf(family_name, sizeof(family_name), "%s", name);
    family_name_waiting = true;
}

bool pet_link_request(PetRequest kind, uint32_t arg) {
    if (request != PetRequest::none || kind == PetRequest::none) return false;
    request = kind;
    request_arg = arg;
    return true;
}

void pet_link_seen(uint32_t event) {
    if (event > seen_event) seen_event = event;
}

bool pet_link_act(const family::Pending &action) {
    if (queued >= queue_capacity) return false;
    queue[queued++] = {action, 0};
    return true;
}

int pet_link_pending(family::Pending *out, int capacity) {
    int count = 0;
    for (int i = 0; i < queued && count < capacity; ++i)
        if (!queue[i].n || queue[i].n > family_applied) out[count++] = queue[i].action;  // not in the checkpoint yet
    return count;
}

void pet_link_family(uint32_t id, uint32_t applied) {
    if (id != family_id) queued = 0;  // actions for another family are void
    family_id = id;
    family_applied = applied;
}

bool pet_link_parse(const char *line, PetStatus &status) {
    PetStatus parsed = {};
    unsigned long genes, family, actions, event, arg;
    int used = 0;
    if (std::sscanf(line, "PET %d %d %d %d %lu %lu %lu %lu %11s %lu%n", &parsed.love, &parsed.partner_phase,
                    &parsed.partner_stage, &parsed.partner_form, &genes, &family, &actions, &event, parsed.kind, &arg,
                    &used) != 10 || (line[used] && line[used] != '\n'))
        return false;
    if (parsed.love < 0 || parsed.love > 4 || genes > UINT32_MAX || family > UINT32_MAX || actions > UINT32_MAX ||
        event > UINT32_MAX || arg > UINT32_MAX)
        return false;
    parsed.partner_genes = genes::valid(static_cast<uint32_t>(genes)) ? static_cast<uint32_t>(genes) : 0;
    parsed.arg = static_cast<uint32_t>(arg);
    parsed.family = static_cast<uint32_t>(family);
    parsed.actions = static_cast<uint32_t>(actions);
    parsed.event = static_cast<uint32_t>(event);
    status = parsed;
    return true;
}

bool pet_link_parse_partner(const char *line, PetStatus &status) {
    char hex[72] = "";
    if (std::sscanf(line, "PARTNER %71s", hex) != 1) return false;
    return from_hex(hex, status.partner_name, sizeof(status.partner_name));
}

void pet_link_run(const PetStatus &status) {
    // What to do, decided under the lock; the requests run without it.
    Profile profile;
    bool report = false;
    PetRequest ask = PetRequest::none;
    uint32_t ask_arg = 0;
    char rename[32] = "";
    uint32_t ack = 0, id = 0, applied = 0;
    if (!lvgl_lock(1000)) return;
    bibi_pet_status(status);
    profile = wanted;
    report = wanted.phase >= 0 && (!(wanted == reported) || xTaskGetTickCount() - reported_at >= report_every);
    ask = request;
    ask_arg = request_arg;
    if (family_name_waiting) std::snprintf(rename, sizeof(rename), "%s", family_name);
    ack = seen_event;
    id = family_id;
    applied = family_applied;
    lvgl_unlock();

    char path[128];
    char hex[72];
    if (report) {
        to_hex(profile.name, hex, sizeof(hex));
        std::snprintf(path, sizeof(path), "pet/me/%d/%d/%d/%d/%" PRIu32 "%s%s", profile.phase, profile.stage,
                      profile.form, profile.generation, profile.genes, hex[0] ? "/" : "", hex);
        if (call(path, true, reply, sizeof(reply)) && lvgl_lock(1000)) {
            reported = profile;
            reported_at = xTaskGetTickCount();
            lvgl_unlock();
        }
    }
    if (ack) {
        std::snprintf(path, sizeof(path), "pet/seen/%" PRIu32, ack);
        if (call(path, true, reply, sizeof(reply)) && lvgl_lock(1000)) {
            if (seen_event == ack) seen_event = 0;
            lvgl_unlock();
        }
    }
    if (rename[0]) {
        to_hex(rename, hex, sizeof(hex));
        std::snprintf(path, sizeof(path), "pet/name/%s", hex);
        if (call(path, true, reply, sizeof(reply)) && lvgl_lock(1000)) {
            if (std::strcmp(family_name, rename) == 0) family_name_waiting = false;
            lvgl_unlock();
        }
    }
    if (ask != PetRequest::none) {
        switch (ask) {
            case PetRequest::visit: std::snprintf(path, sizeof(path), "pet/visit/%" PRIu32, ask_arg); break;
            case PetRequest::propose: std::snprintf(path, sizeof(path), "pet/propose/%" PRIu32, ask_arg); break;
            case PetRequest::answer_yes:
                std::snprintf(path, sizeof(path), "pet/answer/yes/%" PRIu32, ask_arg);
                break;
            case PetRequest::gift: std::snprintf(path, sizeof(path), "pet/gift/%" PRIu32, ask_arg); break;
            case PetRequest::wave: std::snprintf(path, sizeof(path), "pet/wave"); break;
            case PetRequest::score: std::snprintf(path, sizeof(path), "pet/score/%" PRIu32, ask_arg); break;
            default: std::snprintf(path, sizeof(path), "pet/answer/no"); break;
        }
        const bool ok = call(path, true, reply, sizeof(reply));
        if (lvgl_lock(1000)) {
            request = PetRequest::none;
            bibi_pet_reply(ask, ok ? reply : nullptr);
            lvgl_unlock();
        }
    }

    // The shared puppy: send what was done here, then fetch what is new.
    bool posted = false;
    if (id && status.family == id) {
        for (int sent = 0; sent < queue_capacity; ++sent) {
            family::Pending next = {};
            bool found = false;
            if (!lvgl_lock(1000)) break;
            for (int i = 0; i < queued; ++i)
                if (!queue[i].n) {
                    next = queue[i].action;
                    found = true;
                    break;
                }
            lvgl_unlock();
            if (!found) break;
            std::snprintf(path, sizeof(path), "pet/act/%d/%lld", static_cast<int>(next.care),
                          static_cast<long long>(next.at));
            const bool ok = call(path, true, reply, sizeof(reply));
            unsigned long n = 0;
            const bool parsed = ok && std::sscanf(reply, "ACT %lu", &n) == 1 && n;
            if (!parsed && ok) ESP_LOGW(TAG, "Unexpected reply: %s", reply);
            if (!ok) break;  // offline: try again after the next poll
            if (!lvgl_lock(1000)) break;
            for (int i = 0; i < queued; ++i)
                if (!queue[i].n && queue[i].action.at == next.at && queue[i].action.care == next.care) {
                    if (parsed) {
                        queue[i].n = static_cast<uint32_t>(n);
                    } else {  // refused by the server: forget it
                        for (int j = i + 1; j < queued; ++j) queue[j - 1] = queue[j];
                        --queued;
                    }
                    break;
                }
            lvgl_unlock();
            posted = true;
        }
    }
    if (status.family && (status.family != id || status.actions > applied || posted))
        fetch_family(id, status.family == id ? applied : 0);
}
