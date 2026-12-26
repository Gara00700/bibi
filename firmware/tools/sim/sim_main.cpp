// Desktop preview of BIBI's round screen. Renders scenes into raw RGB565
// frames that build.py turns into PNG and GIF files.
//
//   bibi_sim <out-dir> [scene ...]

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "catch_game.h"
#include "icons.h"
#include "genes.h"
#include "room.h"
#include "minigames.h"
#include "together.h"
#include "power_fx.h"
#include "update_fx.h"
#include "lvgl.h"
#include "pet.h"
#include "photo_reactions.h"
#include "ui.h"
#include "home_view.h"

namespace {
constexpr int side = 466;
uint16_t framebuffer[side * side];
uint32_t sim_ms = 1000;
std::string out_dir;

uint32_t tick() { return sim_ms; }

// Pixels LVGL redrew, to compare how much work a scene costs.
uint64_t drawn_pixels;
void flush(lv_display_t *display, const lv_area_t *area, uint8_t *) {
    drawn_pixels += static_cast<uint64_t>(lv_area_get_width(area)) * lv_area_get_height(area);
    lv_display_flush_ready(display);
}

void save(const std::string &scene, int index) {
    const std::string folder = out_dir + "/" + scene;
    mkdir(folder.c_str(), 0755);
    char name[32];
    std::snprintf(name, sizeof(name), "/%04d.rgb565", index);
    FILE *file = std::fopen((folder + name).c_str(), "wb");
    std::fwrite(framebuffer, sizeof(framebuffer), 1, file);
    std::fclose(file);
}

// Runs the pet for `frames` frames of 40 ms, calling `step` before each frame.
void run(const std::string &scene, int frames, const std::function<void(int)> &step) {
    drawn_pixels = 0;
    for (int i = 0; i < frames; ++i) {
        step(i);
        for (int sub = 0; sub < 2; ++sub) {
            sim_ms += 20;
            pet_update(sim_ms, 0);
            lv_timer_handler();
        }
        lv_refr_now(nullptr);
        save(scene, i);
    }
    std::printf("cost %s: %.1f%% of the screen redrawn per frame\n", scene.c_str(),
                100.0 * drawn_pixels / frames / (side * side));
}

void mood_scene(const char *name, PetMood mood, int frames = 75) {
    pet_show(mood, 60000);
    run(name, frames, [](int) {});
}

// Shows one full-screen panel (or none) and renders a short clip.
void panel_scene(const char *name, lv_obj_t *panel, int frames = 20) {
    for (lv_obj_t *other : {ui::settings_panel, ui::reset_panel, ui::pairing_panel, ui::wifi_panel,
                            ui::update_panel, ui::welcome_panel, ui::care_panel, ui::memorial_panel,
                            ui::status_panel, ui::games_panel, ui::shop_panel, ui::proposal_panel, ui::wedding_panel,
                            ui::species_panel, ui::name_panel, ui::letters_panel, ui::passport_panel,
                            ui::album_panel, ui::tree_panel})
        lv_obj_set_hidden(other, other != panel);
    if (panel) lv_obj_move_foreground(panel);
    run(name, frames, [](int) {});
}

// A sample look of a species: a fixed seed per variant.
PetLook look(genes::Species species, uint32_t variant) {
    uint32_t seed = 77 + variant * 131 + static_cast<uint32_t>(species) * 7;
    return {genes::pack(genes::random(species, seed)), 900, 0};
}

// The flat at a local time (seconds since 1970, Moscow), advancing with sim_ms.
int64_t flat_base;
uint32_t flat_ms0;
bool flat_time(int64_t &seconds, int &ms) {
    const uint32_t e = sim_ms - flat_ms0;
    seconds = flat_base + e / 1000;
    ms = static_cast<int>(e % 1000);
    return true;
}

int64_t local_at(int y, int mo, int d, int h, int mi) {
    y -= mo <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (static_cast<int64_t>(era) * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60;
}

void flat_scene(const char *name, int64_t at, int frames, int every = 1, const char *clock = "") {
    flat_base = at;
    flat_ms0 = sim_ms;
    lv_label_set_text(ui::clock_label, clock);
    for (lv_obj_t *other : {ui::settings_panel, ui::reset_panel, ui::pairing_panel, ui::wifi_panel,
                            ui::update_panel, ui::welcome_panel})
        lv_obj_set_hidden(other, true);
    lv_obj_set_hidden(ui::battery_ring, false);
    home_view_set_visible(true);
    home_view_wake();
    drawn_pixels = 0;
    int saved = 0;
    for (int i = 0; i < frames; ++i) {
        for (int sub = 0; sub < 2; ++sub) {
            sim_ms += 20;
            lv_timer_handler();
        }
        lv_refr_now(nullptr);
        if (i % every == 0) save(name, saved++);
    }
    home_view_set_visible(false);
    lv_obj_set_hidden(ui::battery_ring, true);
    std::printf("cost %s: %.1f%% of the screen redrawn per frame\n", name, 100.0 * drawn_pixels / frames / (side * side));
}

struct Scene {
    const char *name;
    std::function<void()> play;
};

}  // namespace

void ui::action(ui::Action) {}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <out-dir> [scene ...]\n", argv[0]);
        return 1;
    }
    out_dir = argv[1];
    std::srand(4);
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *display = lv_display_create(side, side);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, framebuffer, nullptr, sizeof(framebuffer), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush);
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    pet_init(screen);
    room::init(screen);
    pet_set_visible(false);
    {
        HomeHooks hooks;
        hooks.local_time = flat_time;
        hooks.needs_wifi = [] { return false; };
        home_view_init(screen, hooks);
    }
    ui::build_home(screen);
    ui::build_panels(screen, "https://bibi.example/");
    catch_game_init(screen);
    minigames_init(screen);
    lv_obj_set_hidden(ui::battery_ring, true);  // shown only in the home scenes
    static const int healthy[5] = {82, 64, 71, 90, 100};
    ui::set_needs(healthy);
    lv_obj_set_hidden(ui::needs_layer, true);
    lv_obj_set_hidden(ui::care_hint, true);

    const std::vector<Scene> scenes = {
        {"flat-breakfast", [] { flat_scene("flat-breakfast", local_at(2026, 12, 28, 7, 51) + 5, 300, 2, "07:51"); }},
        {"flat-work-tea", [] { flat_scene("flat-work-tea", local_at(2026, 12, 29, 14, 56) + 50, 300, 2, "14:57"); }},
        {"flat-bath", [] { flat_scene("flat-bath", local_at(2026, 12, 30, 8, 8) + 40, 300, 2, "08:09"); }},
        {"flat-evening", [] { flat_scene("flat-evening", local_at(2026, 12, 28, 20, 10), 50, 2, "20:10"); }},
        {"flat-night", [] { flat_scene("flat-night", local_at(2026, 12, 28, 2, 30), 50, 2, "02:30"); }},
        {"prologue", [] {
            flat_base = local_at(2026, 12, 31, 19, 0);
            flat_ms0 = sim_ms;
            lv_label_set_text(ui::clock_label, "");
            home_view_start_prologue(true, 0);
            int saved = 0;
            for (int i = 0; i < 700 && home_view_prologue_active(); ++i) {
                for (int sub = 0; sub < 2; ++sub) {
                    sim_ms += 20;
                    lv_timer_handler();
                }
                lv_refr_now(nullptr);
                if (i % 3 == 0) save("prologue", saved++);
            }
        }},
        {"idle", [] { pet_set_base(PetMood::idle); run("idle", 120, [](int) {}); }},
        {"happy", [] { mood_scene("happy", PetMood::happy); }},
        {"excited", [] { mood_scene("excited", PetMood::excited); }},
        {"love", [] { mood_scene("love", PetMood::love); }},
        {"sleepy", [] { mood_scene("sleepy", PetMood::sleepy); }},
        {"sleeping", [] {
            pet_show(PetMood::idle, 1);
            run("sleeping", 90, [](int) {});  // warm up
        }},
        {"surprised", [] { mood_scene("surprised", PetMood::surprised); }},
        {"dizzy", [] {
            pet_show(PetMood::dizzy, 60000);
            run("dizzy", 90, [](int i) { if (i % 12 == 0 && i < 40) pet_shake(100); });
        }},
        {"grumpy", [] { mood_scene("grumpy", PetMood::grumpy); }},
        {"curious", [] { mood_scene("curious", PetMood::curious); }},
        {"sad", [] { mood_scene("sad", PetMood::sad); }},
        {"hot", [] { mood_scene("hot", PetMood::hot); }},
        {"cold", [] { mood_scene("cold", PetMood::cold); }},
        {"boop", [] { mood_scene("boop", PetMood::boop, 40); }},
        {"home", [] {
            pet_show(PetMood::idle, 60000);
            lv_label_set_text(ui::clock_label, "14:32");
            ui::set_battery(76);
            lv_obj_set_hidden(ui::battery_ring, false);
            ui::set_couple_line("Мы вместе 128 дней", 1);
            panel_scene("home", nullptr, 40);
        }},
        {"notice", [] {
            pet_show(PetMood::love, 60000);
            ui::show_notice("Думаю о тебе", nullptr, true);
            panel_scene("notice", nullptr, 30);
            ui::hide_notice();
        }},
        {"settings", [] {
            lv_label_set_text(ui::vibration_value, "Средне");
            lv_label_set_text(ui::background_value, "Комната");
            lv_label_set_text(ui::near_value, "Половинка рядом");
            lv_label_set_text(ui::wifi_value, "Телефон: iPhone Ани");
            for (lv_obj_t *other : {ui::reset_panel, ui::pairing_panel, ui::wifi_panel, ui::update_panel,
                                    ui::welcome_panel, ui::care_panel, ui::memorial_panel, ui::status_panel,
                                    ui::games_panel})
                lv_obj_set_hidden(other, true);
            lv_obj_set_hidden(ui::settings_panel, false);
            lv_obj_move_foreground(ui::settings_panel);
            lv_obj_update_layout(ui::settings_panel);
            ui::scroll_settings_to(3, false);
            panel_scene("settings", ui::settings_panel, 10);
        }},
        {"pairing", [] {
            ui::set_steps(ui::pairing_steps, 2, 2);
            lv_label_set_text(ui::pairing_title, "Активация");
            lv_label_set_text(ui::pairing_instruction, "Наведи камеру на QR");
            lv_qrcode_set_data(ui::pairing_qr, "https://bibi.example/#pair=7KQ2M9XP");
            lv_label_set_text(ui::pairing_code_label, "7KQ2-M9XP");
            lv_label_set_text(ui::pairing_hint, "Или введи код на сайте");
            panel_scene("pairing", ui::pairing_panel, 10);
        }},
        {"wifi", [] {
            ui::set_steps(ui::wifi_steps, 1, 2);
            lv_label_set_text(ui::wifi_title, "Wi-Fi");
            lv_label_set_text(ui::wifi_instruction, "Подключи телефон по QR");
            lv_qrcode_set_data(ui::wifi_qr, "WIFI:T:WPA;S:BIBI-Setup;P:48213077;;");
            lv_label_set_text(ui::wifi_label, "BIBI-Setup");
            lv_label_set_text(ui::wifi_hint, "Пароль 48213077");
            lv_label_set_text(ui::wifi_footer, "Биби продолжит сам");
            panel_scene("wifi", ui::wifi_panel, 10);
        }},
        {"reset", [] { panel_scene("reset", ui::reset_panel, 10); }},
        {"welcome", [] { ui::play_welcome(); panel_scene("welcome", ui::welcome_panel, 30); }},
        {"reactions", [] {
            static lv_obj_t *photo = nullptr;
            if (!photo) {
                photo = lv_obj_create(lv_screen_active());
                lv_obj_remove_style_all(photo);
                lv_obj_set_size(photo, 466, 466);
                lv_obj_set_style_bg_opa(photo, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(photo, lv_color_hex(0x5B8FD9), 0);
                lv_obj_set_style_bg_grad_color(photo, lv_color_hex(0xF4B08C), 0);
                lv_obj_set_style_bg_grad_dir(photo, LV_GRAD_DIR_VER, 0);
                photo_reactions_init(photo, [](PhotoReaction) {}, [] {});
            }
            panel_scene("reactions", nullptr, 1);
            lv_obj_set_hidden(photo, false);
            lv_obj_move_foreground(photo);
            photo_reactions_open();
            run("reactions", 12, [](int) {});
            lv_obj_set_hidden(photo, true);
        }},
        {"notice-reaction", [] {
            pet_show(PetMood::love, 60000);
            ui::show_notice("Реакция на твоё фото", photo_reaction_icon(PhotoReaction::kiss));
            panel_scene("notice-reaction", nullptr, 20);
            ui::hide_notice();
        }},
        {"care", [] {
            ui::set_care({{34, 72, 18, 55, 38}, false, true, true, true, 2, 50});
            lv_label_set_text(ui::care_name, "Рыжик");
            lv_label_set_text(ui::care_age, "Взрослый, 5 дней");
            lv_label_set_text(ui::care_status, "Болеет");
            lv_obj_set_style_text_color(ui::care_status, lv_color_hex(ui::love), 0);
            panel_scene("care", ui::care_panel, 10);
            ui::set_care({{82, 64, 71, 90, 100}, false, true, false, false, 0, 0});
        }},
        {"status", [] {
            ui::set_status({"Пятныш", "Взрослый, 6 дней", "10,4 кг", 62, 88, 75, 2, 3, 146, 3, nullptr});
            panel_scene("status", ui::status_panel, 10);
        }},
        {"games", [] { panel_scene("games", ui::games_panel, 10); }},
        {"status-family", [] {
            ui::set_status({"Амурчик", "Взрослый, 4 дня", "9,6 кг", 88, 75, 80, 3, 0, 212, 4,
                            "Родители: Рыжик и Пятныш"});
            panel_scene("status-family", ui::status_panel, 10);
        }},
        {"shop", [] {
            ui::set_shop({1, "Еда", 2, 4, 146, "В сумке: 2", true, true, "Дать", true});
            panel_scene("shop", ui::shop_panel, 10);
            ui::set_shop({7, "Одежда", 4, 4, 46, "Нужно 150 монет", true, false, nullptr});
            panel_scene("shop-crown", ui::shop_panel, 10);
            ui::set_shop({6, "Одежда", 3, 4, 146, "Надето", false, false, "Снять"});
            panel_scene("shop-glasses", ui::shop_panel, 10);
            ui::set_shop({8, "Особое", 1, 1, 46, "Симпатия 4 из 4", false, false, "Предложение"});
            panel_scene("shop-ring", ui::shop_panel, 10);
            ui::set_shop({14, "Комнаты", 6, 7, 146, "Нужно 120 монет", true, true, nullptr});
            panel_scene("shop-room", ui::shop_panel, 10);
            ui::set_shop({22, "Мебель", 7, 7, 146, "Стоит в комнате", false, false, "Убрать"});
            panel_scene("shop-furniture", ui::shop_panel, 10);
            ui::set_shop({26, "Яйца", 2, 2, 246, "В сумке: 1", true, true, "Подложить", false});
            panel_scene("shop-egg", ui::shop_panel, 10);
            ui::set_shop({24, "Одежда", 5, 5, 146, "Надето", false, false, "Снять", false});
            panel_scene("shop-hat", ui::shop_panel, 10);
        }},
        {"wear", [] {
            static const char *const names[] = {"wear-bow", "wear-hat", "wear-glasses", "wear-crown"};
            for (int i = 0; i < 4; ++i) {
                pet_set_wear(4 + i);
                mood_scene(names[i], PetMood::happy, 12);
            }
            pet_set_wear(-1);
        }},
        {"visit", [] {
            panel_scene("visit", nullptr, 1);
            pet_set_offset(-92);
            pet_portrait_show(0, nullptr, look(genes::Species::cat, 2), 332, 352, 0.62f, true);
            ui::show_notice("В гости пришёл Пятныш", nullptr, true);
            pet_show(PetMood::love, 60000);
            run("visit", 40, [](int i) { pet_portrait_move(0, 332, 352 - static_cast<int>(std::fabs(std::sin(i / 4.0)) * 14)); });
            ui::hide_notice();
            pet_portrait_hide(0);
            pet_set_offset(0);
        }},
        {"proposal", [] {
            lv_label_set_text(ui::proposal_text, "Пятныш зовёт Рыжика замуж");
            pet_set_visible(false);
            pet_portrait_show(0, ui::proposal_panel, look(genes::Species::cat, 2), 233, 340, 0.6f, true);
            panel_scene("proposal", ui::proposal_panel, 10);
            pet_portrait_hide(0);
            pet_set_visible(true);
        }},
        {"wedding", [] {
            lv_label_set_text(ui::wedding_text, "Рыжик и Пятныш теперь семья.\nСкоро у них будет щенок!");
            pet_set_visible(false);
            pet_portrait_show(0, ui::wedding_panel, look(genes::Species::dog, 1), 150, 322, 0.55f, true);
            pet_portrait_show(1, ui::wedding_panel, look(genes::Species::cat, 2), 316, 322, 0.55f, true);
            panel_scene("wedding", ui::wedding_panel, 1);
            run("wedding", 30, [](int i) {
                pet_portrait_move(0, 150, 322 - static_cast<int>(std::fabs(std::sin(i / 4.0)) * 12));
                pet_portrait_move(1, 316, 322 - static_cast<int>(std::fabs(std::cos(i / 4.0)) * 12));
            });
            pet_portrait_hide(0);
            pet_portrait_hide(1);
            pet_set_visible(true);
        }},
        {"catch", [] {
            panel_scene("catch", nullptr, 1);
            catch_game_start(nullptr, nullptr);
            run("catch", 120, [](int i) { catch_game_tilt(static_cast<int>(std::sin(i / 12.0) * 90)); });
            catch_game_stop();
            // "Ловля" together: waiting for the partner, then their score on top.
            catch_game_wait(nullptr);
            run("catch-wait", 6, [](int) {});
            catch_game_start(nullptr, nullptr, 12345);
            run("catch-together", 90, [](int i) {
                catch_game_tilt(static_cast<int>(std::sin(i / 12.0) * 90));
                catch_game_partner(i / 9, false);
            });
            catch_game_stop();
        }},
        {"guess", [] {
            lv_label_set_text(ui::game_label, "2 : 1");
            lv_obj_set_hidden(ui::game_label, false);
            lv_obj_set_hidden(ui::game_arrows, false);
            pet_show(PetMood::curious, 60000);
            panel_scene("guess", nullptr, 20);
            lv_obj_set_hidden(ui::game_label, true);
            lv_obj_set_hidden(ui::game_arrows, true);
        }},
        {"needs", [] {
            const int levels[5] = {16, 58, 74, 40, 100};
            ui::set_needs(levels);
            lv_obj_set_hidden(ui::needs_layer, false);
            lv_obj_set_hidden(ui::care_hint, false);
            lv_label_set_text(ui::clock_label, "09:05");
            ui::set_battery(64);
            lv_obj_set_hidden(ui::battery_ring, false);
            ui::set_couple_line("Мы вместе 128 дней", 1);
            pet_show(PetMood::hungry, 60000);
            pet_want(static_cast<int>(icons::Icon::bowl));
            panel_scene("needs", nullptr, 40);
            pet_want(-1);
            lv_obj_set_hidden(ui::needs_layer, true);
            lv_obj_set_hidden(ui::care_hint, true);
            lv_obj_set_hidden(ui::battery_ring, true);
            ui::set_couple_line("", 0);
            lv_label_set_text(ui::clock_label, "");
        }},
        {"eating", [] {
            pet_show(PetMood::eating, 60000);
            pet_prop(PetProp::bowl, 3000);
            run("eating", 80, [](int) {});
        }},
        {"treat", [] {
            pet_show(PetMood::eating, 60000);
            pet_prop(PetProp::bone, 2400);
            run("treat", 60, [](int) {});
        }},
        {"playing", [] {
            pet_show(PetMood::playing, 60000);
            pet_prop(PetProp::ball, 4000);
            run("playing", 100, [](int) {});
        }},
        {"bath", [] { mood_scene("bath", PetMood::bath, 70); }},
        {"sick", [] { pet_want(static_cast<int>(icons::Icon::medicine)); mood_scene("sick", PetMood::sick, 50); pet_want(-1); }},
        {"refuse", [] { mood_scene("refuse", PetMood::refuse, 40); }},
        {"healed", [] { mood_scene("healed", PetMood::healed, 50); }},
        {"dirty", [] { pet_set_dirt(90); pet_want(static_cast<int>(icons::Icon::bubbles)); mood_scene("dirty", PetMood::idle, 30); pet_set_dirt(0); pet_want(-1); }},
        {"egg", [] {
            pet_set_egg(true, 0);
            run("egg", 60, [](int i) {
                if (i % 12 == 0) pet_egg_tap();
                if (i % 12 == 0) pet_set_egg(true, i / 12);
            });
            pet_set_egg(false, 0);
            pet_show(PetMood::excited, 60000);
            run("hatch", 40, [](int) {});
        }},
        {"memorial", [] {
            pet_set_visible(false);
            lv_label_set_text(ui::memorial_title, "Биби на радуге");
            lv_label_set_text(ui::memorial_text, "Прожил 12 дней. Ему не хватило еды.");
            panel_scene("memorial", ui::memorial_panel, 10);
            pet_set_visible(true);
        }},
        {"species", [] {
            static const char *const names[] = {"species-dog", "species-cat", "species-fox", "species-bunny",
                                                "species-panda"};
            for (int i = 0; i < genes::species_count; ++i) {
                pet_set_look(look(static_cast<genes::Species>(i), 1));
                mood_scene(names[i], PetMood::idle, 10);
            }
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"stages", [] {
            static const char *const names[] = {"stage-baby", "stage-child", "stage-teen", "stage-adult"};
            static const uint16_t scales[] = {580, 700, 800, 900};
            for (int i = 0; i < 4; ++i) {
                PetLook l = look(genes::Species::fox, 1);
                l.scale_milli = scales[i];
                pet_set_look(l);
                pet_set_age(i < 2 ? PetAge::young : PetAge::grown);
                mood_scene(names[i], PetMood::happy, 10);
            }
            pet_set_age(PetAge::grown);
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"taksa", [] {
            // Dachshunds: the long body (genes bit 27) with floppy ears and a short tail.
            static const uint8_t colors[] = {2, 4, 0};
            static const char *const names[] = {"taksa-brown", "taksa-black", "taksa-red"};
            for (int i = 0; i < 3; ++i) {
                uint32_t seed = 31 + i;
                genes::Genes g = genes::random(genes::Species::dog, seed);
                g.long_body = true;
                g.ears = genes::Ears::dog_floppy;
                g.tail = genes::Tail::dog_short;
                g.base = colors[i];
                g.pattern = i == 1 ? genes::Pattern::socks : genes::Pattern::solid;
                g.marking = i == 1 ? 6 : 3;
                pet_set_look({genes::pack(g), 900, 0});
                mood_scene(names[i], PetMood::happy, 10);
            }
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"zoo", [] {
            // Random pets of every species, to see colours, patterns and rarities.
            uint32_t seed = 2024;
            for (int i = 0; i < 20; ++i) {
                const auto species = static_cast<genes::Species>(i % genes::species_count);
                genes::Genes g = genes::random(species, seed, i >= 15 ? 240 : 60);
                pet_set_look({genes::pack(g), 900, 0});
                char name[16];
                std::snprintf(name, sizeof(name), "zoo-%02d", i);
                std::printf("%s: %s %s, %s, %s, %s\n", name, genes::breed_name(g), genes::color_name(g.base),
                            genes::pattern_name(g.pattern), genes::eyes_name(g.eyes),
                            genes::rarity_name(genes::rarity(g)));
                mood_scene(name, PetMood::idle, 6);
            }
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"choose", [] { panel_scene("choose-species", ui::species_panel, 8); }},
        {"name", [] {
            lv_label_set_text(ui::name_label, "Бублик");
            lv_label_set_text(ui::name_gender, "Мальчик");
            panel_scene("name", ui::name_panel, 8);
            lv_label_set_text(ui::letters_name, "Ко");
            lv_label_set_text(ui::letters_letter, "т");
            panel_scene("name-letters", ui::letters_panel, 8);
        }},
        {"rooms", [] {
            static const char *const names[] = {"room-home", "room-forest", "room-park", "room-beach",
                                                "room-snow", "room-space", "room-cafe"};
            static const room::Weather weather[] = {room::Weather::none, room::Weather::butterflies,
                                                    room::Weather::butterflies, room::Weather::none,
                                                    room::Weather::snow, room::Weather::stars, room::Weather::none};
            for (int i = 0; i < room::place_count; ++i) {
                room::show(static_cast<room::Place>(i), room::Daytime::day, i == 0 ? 0x7F : 0x0A);
                room::set_weather(weather[i]);
                pet_set_look(look(static_cast<genes::Species>(i % genes::species_count), 1));
                run(names[i], 12, [](int) { room::tick(sim_ms); });
            }
            room::show(room::Place::home, room::Daytime::night, 0xDB);  // with the fir tree and the bowl
            room::set_weather(room::Weather::none);
            pet_set_wear(24);  // the New Year hat
            run("room-home-night", 8, [](int) {});
            pet_set_wear(-1);
            room::show(room::Place::forest, room::Daytime::night, 0);
            room::set_weather(room::Weather::fireflies);
            run("room-forest-night", 12, [](int) { room::tick(sim_ms); });
            room::show(room::Place::park, room::Daytime::evening, 0x02);
            room::set_weather(room::Weather::rain);
            run("room-park-rain", 12, [](int) { room::tick(sim_ms); });
            room::hide();
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"tree", [] {
            lv_label_set_text(ui::tree_names[0], "Ириска");
            lv_label_set_text(ui::tree_names[1], "Бублик");
            lv_label_set_text(ui::tree_names[2], "Пончик");
            lv_label_set_text(ui::tree_text, "Поколение 3, раньше Ириска");
            pet_portrait_show(0, ui::tree_panel, look(genes::Species::cat, 2), ui::tree_parent_x[0], ui::tree_parent_ground, 0.34f, false);
            pet_portrait_show(1, ui::tree_panel, look(genes::Species::dog, 1), ui::tree_parent_x[1], ui::tree_parent_ground, 0.34f, false);
            pet_portrait_show(2, ui::tree_panel, {look(genes::Species::cat, 5).genes, 700, 0}, 233, ui::tree_pet_ground, 0.42f, false);
            panel_scene("tree", ui::tree_panel, 6);
            const genes::Species grand[4] = {genes::Species::cat, genes::Species::fox, genes::Species::dog, genes::Species::bunny};
            for (int i = 0; i < 4; ++i)
                pet_portrait_show(3 + i, ui::tree_panel, look(grand[i], i), ui::tree_grand_x[i], ui::tree_grand_ground, 0.19f, false);
            ui::set_tree_ancestors(true);
            panel_scene("tree-grandparents", ui::tree_panel, 6);
            ui::set_tree_ancestors(false);
            for (int i = 0; i < 7; ++i) pet_portrait_hide(i);
        }},
        {"update", [] {
            static bool ready;
            if (!ready) {
                ready = true;
                update_fx_init(ui::update_panel);
            }
            panel_scene("update", ui::update_panel, 1);
            update_fx_start(static_cast<int>(genes::Species::dog));
            update_fx_active(true);
            run("update", 90, [](int f) {
                const int percent = f < 70 ? f * 100 / 70 : 100;
                ui::set_update_progress(percent);
                update_fx_progress(percent);
            });
            update_fx_stop();
            lv_obj_set_hidden(ui::update_panel, true);
        }},
        {"power", [] {
            static bool ready;
            if (!ready) {
                ready = true;
                power_fx_init(lv_screen_active());
            }
            power_fx_plugged(64);
            run("power-plugged", 110, [](int) {});
            power_fx_full();
            run("power-full", 60, [](int) {});
            power_fx_low(12);
            run("power-low", 60, [](int) {});
            power_fx_unplugged(80);
            run("power-unplugged", 40, [](int) {});
            power_fx_hide();
            power_fx_home(true, 64, true);
            run("power-home-charging", 40, [](int) {});
            power_fx_home(false, 8, true);
            run("power-home-low", 40, [](int) {});
            power_fx_home(false, 80, false);
        }},
        {"popin", [] {
            panel_scene("popin-care", ui::care_panel, 1);
            ui::pop_in(ui::care_panel);
            run("popin-care", 14, [](int) {});
            panel_scene("popin-games", ui::games_panel, 1);
            ui::pop_in(ui::games_panel);
            run("popin-games", 14, [](int) {});
            ui::float_text(lv_screen_active(), "+12", 0xFFC94D);
            run("float-coins", 40, [](int) {});
        }},
        {"together", [] {
            static bool ready;
            if (!ready) {
                ready = true;
                together_init(lv_screen_active(), TogetherHooks{});
            }
            together_open();
            run("together-menu", 6, [](int) {});
            PetLook partner = look(genes::Species::cat, 2);
            together_open_hand(look(genes::Species::dog, 1), &partner);
            run("together-hand", 6, [](int) {});
            together_hand_partner(true);
            run("together-hand-partner", 6, [](int) {});
            together_open_mood();
            run("together-mood", 6, [](int) {});
            together_open_draw();
            run("together-draw", 6, [](int) {});
            together_close();
        }},
        {"minigames", [] {
            static const char *const names[] = {"game-train", "game-bubbles", "game-jump",  "game-hide",
                                                "game-memory", "game-fishing", "game-maze", "game-snake"};
            for (int i = 0; i < minigame_count; ++i) {
                panel_scene(names[i], nullptr, 1);
                minigame_start(static_cast<MiniGame>(i), look(genes::Species::fox, 1), i == 0 ? "Учим: сидеть" : "",
                               nullptr);
                // Tilt games get a slow circular tilt, as if the keychain were swayed.
                static int game_index;
                game_index = i;
                run(names[i], i == 1 || i >= 5 ? 60 : i == 3 ? 70 : 24, [](int f) {
                    if (game_index >= 5) minigame_tilt(static_cast<int>(std::sin(f / 9.0) * 80), static_cast<int>(std::cos(f / 13.0) * 80));
                });
                minigame_stop();
            }
        }},
        {"album", [] {
            ui::set_album({1, 4, "Окрасы", "Открыто 23 из 49", 0x0C0F5Bu | 1u << genes::rainbow, nullptr});
            panel_scene("album-colors", ui::album_panel, 8);
            ui::set_album({3, 4, "Виды и породы", "Открыто 23 из 49", 0,
                           "Щенок   Котёнок   ???\n???   Панда\n\nСиба-ину   Корги   ???\nЛайка   ???   ???\n"
                           "Спаниель   ???   ???\n???   Гибрид   "});
            panel_scene("album-breeds", ui::album_panel, 8);
            ui::set_album({4, 4, "Наши питомцы", "Открыто 23 из 49", 0,
                           "Бублик, Корги, 19 дней\nИриска, Котёнок, 17 дней\nТофу, Панда, 3 дня"});
            panel_scene("album-history", ui::album_panel, 8);
        }},
        {"passport", [] {
            ui::PassportView view = {"Бублик", "Редкость: Редкий", 0x8FB8FF, 10,
                                     {{"Порода", "Корги"}, {"Пол", "Мальчик"}, {"Окрас", "Мятный"},
                                      {"Узор", "В носочках, Белый"}, {"Глаза", "Голубые"}, {"Характер", "Обжора"},
                                      {"Звание", "Золотце"}, {"Трюки", "сидеть, лапу"},
                                      {"Родители", "Пончик и Ириска"}, {"Поколение", "3, ошибок 1"}}};
            ui::set_passport(view);
            panel_scene("passport", ui::passport_panel, 8);
        }},
        {"poops", [] {
            pet_set_poops(3);
            pet_want(static_cast<int>(icons::Icon::broom));
            mood_scene("poops", PetMood::sad, 20);
            pet_set_poops(0);
            pet_want(-1);
        }},
        {"naughty", [] {
            pet_set_look(look(genes::Species::dog, 3));
            pet_want(static_cast<int>(icons::Icon::exclaim));
            mood_scene("naughty", PetMood::naughty, 30);
            pet_want(-1);
            pet_set_look(look(genes::Species::dog, 1));
        }},
        {"baby-eating", [] {
            pet_set_look({look(genes::Species::dog, 1).genes, 580, 0});
            pet_set_age(PetAge::young);
            pet_show(PetMood::eating, 60000);
            pet_prop(PetProp::bowl, 3000);
            run("baby-eating", 40, [](int) {});
            pet_set_look(look(genes::Species::dog, 1));
            pet_set_age(PetAge::grown);
        }},
        {"lean", [] {
            pet_show(PetMood::idle, 60000);
            run("lean", 100, [](int i) { pet_lean(i < 50 ? 90 : -90, 30); });
            pet_lean(0, 0);
        }},
    };
    for (const auto &scene : scenes) {
        bool wanted = argc == 2;
        // Every scene starts on the home screen.
        for (lv_obj_t *panel : {ui::settings_panel, ui::reset_panel, ui::pairing_panel, ui::wifi_panel,
                                ui::update_panel, ui::welcome_panel, ui::care_panel, ui::memorial_panel,
                                ui::status_panel, ui::games_panel, ui::shop_panel, ui::proposal_panel, ui::wedding_panel,
                            ui::species_panel, ui::name_panel, ui::letters_panel, ui::passport_panel,
                            ui::album_panel, ui::tree_panel})
            lv_obj_set_hidden(panel, true);
        for (int i = 2; i < argc; ++i) wanted |= std::strcmp(argv[i], scene.name) == 0;
        if (!wanted) continue;
        if (std::strcmp(scene.name, "sleeping") == 0) {
            pet_set_base(PetMood::idle);
            for (int i = 0; i < 90; ++i) {
                for (int sub = 0; sub < 2; ++sub) {
                    sim_ms += 20;
                    pet_update(sim_ms, 1000);
                    lv_timer_handler();
                }
                lv_refr_now(nullptr);
                save("sleeping", i);
            }
            continue;
        }
        scene.play();
    }
    return 0;
}
