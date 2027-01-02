// Desktop preview of BIBI's round screen. Renders scenes into raw RGB565
// frames that build.py turns into PNG and GIF files.
//
//   bibi_sim <out-dir> [scene ...]

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "home_view.h"
#include "home_life.h"
#include "lvgl.h"
#include "photo_reactions.h"
#include "power_fx.h"
#include "together.h"
#include "ui.h"
#include "update_fx.h"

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

// Renders `frames` frames of 40 ms, calling `step` before each frame.
void run(const std::string &scene, int frames, const std::function<void(int)> &step) {
    drawn_pixels = 0;
    for (int i = 0; i < frames; ++i) {
        step(i);
        for (int sub = 0; sub < 2; ++sub) {
            sim_ms += 20;
            lv_timer_handler();
        }
        lv_refr_now(nullptr);
        save(scene, i);
    }
    std::printf("cost %s: %.1f%% of the screen redrawn per frame\n", scene.c_str(),
                100.0 * drawn_pixels / frames / (side * side));
}

// Shows one full-screen panel (or none) and renders a short clip.
void panel_scene(const char *name, lv_obj_t *panel, int frames = 20) {
    for (lv_obj_t *other : {ui::settings_panel, ui::reset_panel, ui::pairing_panel, ui::wifi_panel,
                            ui::update_panel, ui::welcome_panel})
        lv_obj_set_hidden(other, other != panel);
    if (panel) lv_obj_move_foreground(panel);
    run(name, frames, [](int) {});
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

void flat_moment_preview(const char *name, const char *doing) {
    const int64_t monday = local_at(2026, 12, 28, 0, 0);
    home::World world;
    home::Config config;
    for (int day = 0; day < 7; ++day) {
        for (int second = 9 * 3600; second < 23 * 3600; second += 2) {
            const auto at = monday + day * 86400 + second;
            home::life_at(home::clock_from_local(at), config, world);
            for (const auto &hero : world.hero) {
                if (std::strcmp(hero.doing, doing) != 0) continue;
                char clock[8];
                std::snprintf(clock, sizeof(clock), "%02d:%02d", second / 3600, second / 60 % 60);
                flat_scene(name, at, 160, 1, clock);
                return;
            }
        }
    }
    std::fprintf(stderr, "Moment not found: %s\n", name);
    std::exit(1);
}

void flat_dialogue_preview(const char *scene) {
    const int64_t first_evening = local_at(2026, 12, 28, 18, 0);
    home::World world;
    home::Config config;
    for (int day = 0; day < 7; ++day) {
        for (int second = 0; second < 5 * 3600; ++second) {
            const auto at = first_evening + day * 86400 + second;
            home::life_at(home::clock_from_local(at), config, world);
            if (std::strcmp(home::life_story_name(world.story), scene) != 0 || world.bubble.who < 0) continue;
            char clock[8];
            std::snprintf(clock, sizeof(clock), "%02d:%02d", 18 + second / 3600, second / 60 % 60);
            const std::string file = std::string("evening-") + scene;
            flat_scene(file.c_str(), at, 250, 1, clock);
            return;
        }
    }
    std::fprintf(stderr, "Dialogue not found: %s\n", scene);
    std::exit(1);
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
    {
        HomeHooks hooks;
        hooks.local_time = flat_time;
        hooks.needs_wifi = [] { return false; };
        home_view_init(screen, hooks);
    }
    ui::build_home(screen);
    ui::build_panels(screen, "https://bibi.example/");
    update_fx_init(ui::update_panel);
    power_fx_init(screen);
    lv_obj_set_hidden(ui::battery_ring, true);  // shown only in the home scenes
    TogetherHooks together = {};
    together_init(screen, together);

    const std::vector<Scene> scenes = {
        {"flat-breakfast", [] { flat_scene("flat-breakfast", local_at(2026, 12, 28, 7, 51) + 5, 300, 2, "07:51"); }},
        {"flat-work-tea", [] { flat_scene("flat-work-tea", local_at(2026, 12, 29, 14, 56) + 50, 300, 2, "14:57"); }},
        {"flat-bath", [] { flat_scene("flat-bath", local_at(2026, 12, 30, 8, 8) + 40, 300, 2, "08:09"); }},
        {"flat-evening", [] { flat_scene("flat-evening", local_at(2026, 12, 28, 20, 10), 50, 2, "20:10"); }},
        {"home-moments", [] {
            flat_moment_preview("home-moment-tea", "заваривает чай");
            flat_moment_preview("home-moment-snack", "перекусывает");
            flat_moment_preview("home-moment-laundry", "складывает полотенце");
            flat_moment_preview("home-moment-meme", "показывает мем");
        }},
        {"evening-dialogues", [] {
            for (const char *scene : {"toast_thief", "lost_phone", "floor_picnic", "rain_window", "missing_dessert"})
                flat_dialogue_preview(scene);
        }},
        {"flat-shake", [] {
            flat_base = local_at(2026, 12, 28, 20, 10);
            flat_ms0 = sim_ms;
            home_view_set_visible(true);
            home_view_wake();
            run("flat-shake", 95, [](int frame) {
                if (frame == 5) home_view_shake(sim_ms);
            });
            home_view_set_visible(false);
        }},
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
        {"commands", [] {
            flat_scene("commands-before", local_at(2026, 12, 29, 20, 30), 2, 1, "20:30");
            home_view_set_visible(true);
            home_view_open_commands(1);
            run("commands", 8, [](int) {});
            lv_obj_set_hidden(ui::battery_ring, false);
            home_view_give_command(0, 1);
            run("command-kiss", 150, [](int) {});
            home_view_set_visible(false);
        }},
        {"invites", [] {
            flat_scene("invites-before", local_at(2026, 12, 29, 20, 40), 2, 1, "20:40");
            home_view_set_visible(true);
            lv_obj_set_hidden(ui::battery_ring, false);
            home_view_box_arrived();
            run("box", 10, [](int) {});
            home_view_invitation(2);
            run("invite-question", 10, [](int) {});
            home_view_set_visible(false);
        }},
        {"shop", [] {
            flat_scene("shop-before", local_at(2026, 12, 29, 20, 40), 2, 1, "20:40");
            home_view_set_visible(true);
            lv_obj_set_hidden(ui::battery_ring, false);
            home::ShopStyle style;
            style.coins = 90;
            for (auto &item : style.worn) item = -1;
            home_view_shop_sync(style, true);
            home_view_open_shop();
            run("shop-interior", 24, [](int) {});
            auto wardrobe = [](int category, int item, const char *name) {
                home_view_shop_category_for_preview(-1);
                home_view_shop_category_for_preview(category);
                for (int i = 0; i < item; ++i)
                    if (home::shop_owner(i) == category) home_view_shop_step_for_preview(1);
                run(name, 24, [](int) {});
            };
            wardrobe(0, 30, "shop-sofa-dress");
            wardrobe(0, 32, "shop-sofa-skirt");
            wardrobe(0, 34, "shop-sofa-shorts");
            wardrobe(0, 36, "shop-sofa-pajama");
            style.coins = 54;
            style.worn[home::sofa_top] = 30;
            style.worn[home::sofa_accessory] = 38;
            style.owned = (UINT64_C(1) << 30) | (UINT64_C(1) << 38);
            home_view_shop_sync(style, false);
            wardrobe(0, 38, "shop-sofa-bow");
            wardrobe(0, 39, "shop-sofa-earrings");
            wardrobe(0, 40, "shop-sofa-necklace");
            style.worn[home::igor_top] = 41;
            style.owned |= UINT64_C(1) << 41;
            home_view_shop_sync(style, false);
            wardrobe(1, 41, "shop-igor-tee");
            wardrobe(1, 44, "shop-igor-shorts");
            wardrobe(1, 46, "shop-igor-pajama");
            wardrobe(1, 48, "shop-igor-glasses");
            wardrobe(1, 49, "shop-igor-pin");
            home_view_close_shop();
            run("shop-after", 10, [](int) {});
            home_view_set_visible(false);
        }},
        {"settings", [] {
            lv_label_set_text(ui::volume_value, "Громко");
            lv_label_set_text(ui::vibration_value, "В сценках");
            lv_label_set_text(ui::me_value, "Игорь");
            lv_label_set_text(ui::near_value, "Половинка рядом");
            lv_label_set_text(ui::wifi_value, "Телефон: iPhone Ани");
            lv_label_set_text(ui::update_value, "Сборка 24, проверить");
            lv_obj_set_hidden(ui::settings_panel, false);
            lv_obj_update_layout(ui::settings_panel);
            ui::scroll_settings_to(1, false);
            panel_scene("settings", ui::settings_panel, 10);
            ui::scroll_settings_to(3, false);
            panel_scene("settings-motor", ui::settings_panel, 10);
        }},
        {"pairing", [] {
            ui::set_steps(ui::pairing_steps, 3, 3);
            lv_label_set_text(ui::pairing_title, "Софа");
            lv_label_set_text(ui::pairing_instruction, "Сканируй и войди на сайт");
            lv_qrcode_set_data(ui::pairing_qr, "https://bibi.example/#pair=7KQ2M9XP");
            lv_label_set_text(ui::pairing_code_label, "7KQ2-M9XP");
            lv_label_set_text(ui::pairing_hint, "Привяжи Биби к аккаунту");
            panel_scene("pairing", ui::pairing_panel, 10);
        }},
        {"wifi", [] {
            ui::set_steps(ui::wifi_steps, 1, 3);
            lv_label_set_text(ui::wifi_title, "Софа");
            lv_label_set_text(ui::wifi_instruction, "Наведи камеру на код");
            lv_qrcode_set_data(ui::wifi_qr, "WIFI:T:WPA;S:BIBI-Setup;P:48213077;;");
            lv_label_set_text(ui::wifi_label, "BIBI-Setup");
            lv_label_set_text(ui::wifi_hint, "Пароль 48213077");
            lv_label_set_text(ui::wifi_footer, "PWR — позже");
            panel_scene("wifi", ui::wifi_panel, 32);
            ui::set_steps(ui::wifi_steps, 2, 3);
            lv_label_set_text(ui::wifi_title, "Игорь");
            lv_label_set_text(ui::wifi_instruction, "Выбери Wi-Fi на телефоне");
            lv_qrcode_set_data(ui::wifi_qr, "http://192.168.4.1/");
            lv_label_set_text(ui::wifi_label, "192.168.4.1");
            lv_label_set_text(ui::wifi_hint, "Нет окна? Сканируй этот QR");
            panel_scene("portal", ui::wifi_panel, 32);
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
            ui::show_notice("Реакция на твоё фото", photo_reaction_icon(PhotoReaction::kiss));
            panel_scene("notice-reaction", nullptr, 20);
            ui::hide_notice();
        }},
        {"together", [] {
            panel_scene("together-hidden", nullptr, 1);
            together_open();
            run("together", 12, [](int) {});
            together_close();
        }},
        {"heart", [] {
            together_open_hand();
            run("heart", 10, [](int) {});
            together_hand_partner(true);
            run("heart-partner", 10, [](int i) { if (i == 2) together_heart_beat(); });
            together_close();
        }},
        {"mood", [] {
            together_open_mood();
            run("mood", 10, [](int) {});
            together_close();
        }},
        {"charge-start", [] {
            power_fx_plugged(58, 0);
            run("charge-start", 110, [](int) {});
            power_fx_hide();
        }},
        {"charge-start-igor", [] {
            power_fx_plugged(58, 1);
            run("charge-start-igor", 110, [](int) {});
            power_fx_hide();
        }},
        {"charge-full", [] {
            power_fx_full();
            run("charge-full", 80, [](int) {});
            power_fx_hide();
        }},
        {"charge-unplugged", [] {
            power_fx_unplugged(96);
            run("charge-unplugged", 42, [](int) {});
            power_fx_hide();
        }},
        {"charge-low", [] {
            power_fx_low(10);
            run("charge-low", 85, [](int) {});
            power_fx_hide();
        }},
        {"update", [] {
            lv_obj_set_hidden(ui::update_panel, false);
            update_fx_start();
            ui::set_update_progress(64);
            update_fx_progress(64);
            panel_scene("update", ui::update_panel, 40);
            update_fx_stop();
        }},
    };
    std::vector<std::string> wanted(argv + 2, argv + argc);
    for (const Scene &scene : scenes) {
        if (!wanted.empty()) {
            bool found = false;
            for (const auto &w : wanted) found = found || w == scene.name;
            if (!found) continue;
        }
        scene.play();
    }
    return 0;
}
