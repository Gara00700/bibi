#pragma once
// BIBI's screens: the home overlay (clock, battery ring, "together" pill,
// notices) and the full-screen panels (settings, pairing, Wi-Fi setup,
// unpairing, update, welcome). Only LVGL is used here, so the desktop preview
// in tools/sim renders the same screens as the keychain.
//
// Style: black background for the AMOLED, warm cream text and one coral
// accent. Everything is laid out for the round
// 466 x 466 panel.

#include <cstdint>
#include "lvgl.h"

namespace ui {

constexpr uint32_t background = 0x000000;
constexpr uint32_t surface = 0x171210;
constexpr uint32_t surface_high = 0x251D19;
constexpr uint32_t text = 0xFFF4EA;
constexpr uint32_t muted = 0x9C8E85;
constexpr uint32_t accent = 0xFF8A5B;
constexpr uint32_t accent_soft = 0x3B2219;
constexpr uint32_t love = 0xFF5E87;
constexpr uint32_t danger = 0xFF6B6B;
constexpr uint32_t good = 0x7DDBA3;

enum class Action : intptr_t {
    volume,          // «Громкость»: off, quiet, medium, loud
    speaker_test,    // «Проверить звук»: three notes
    vibration,       // «Вибрация»: off, in scenes, the 2/3 test
    introduction,
    wifi_setup,
    my_bibi,
    reset_open,
    reset_cancel,
    reset_confirm,
    pairing_close,   // tap on the pairing / "my BIBI" screen
    update_check,    // settings: look for a firmware update now
    near_toggle,     // settings «Рядом»: look for the partner's keychain over Bluetooth
    me_toggle,       // settings «Я в Биби»: Sofa or Igor, whose commands this keychain gives
};

// Home overlay, above the face and below the touch layer.
extern lv_obj_t *clock_label;
extern lv_obj_t *battery_ring;
extern lv_obj_t *couple_pill;
extern lv_obj_t *couple_label;
extern lv_obj_t *couple_icon;
extern lv_obj_t *notice;
extern lv_obj_t *notice_title;
extern lv_obj_t *notice_icon;

// Panels.
extern lv_obj_t *settings_panel;
extern lv_obj_t *settings_list;
extern lv_obj_t *vibration_value;
extern lv_obj_t *volume_value;     // «Громкость»: Выкл / Тихо / Средне / Громко
extern lv_obj_t *me_value;         // «Я в Биби»: Софа or Игорь
extern lv_obj_t *near_value;       // «Рядом»: on, off, the partner is here
extern lv_obj_t *wifi_value;       // the network BIBI is on: «Телефон: …» or «Дом: …»
extern lv_obj_t *update_value;     // «Обновление»: the build, or "Проверяем…"
// Springs the buttons of a ring panel out from the middle.
void pop_in(lv_obj_t *panel);
extern lv_obj_t *reset_panel;
extern lv_obj_t *reset_hint;
extern lv_obj_t *pairing_panel;
extern lv_obj_t *pairing_steps;
extern lv_obj_t *pairing_title;
extern lv_obj_t *pairing_instruction;
extern lv_obj_t *pairing_qr_card;
extern lv_obj_t *pairing_qr;
extern lv_obj_t *pairing_code_label;
extern lv_obj_t *pairing_hint;
extern lv_obj_t *wifi_panel;
extern lv_obj_t *wifi_steps;
extern lv_obj_t *wifi_title;
extern lv_obj_t *wifi_instruction;
extern lv_obj_t *wifi_qr_card;
extern lv_obj_t *wifi_qr;
extern lv_obj_t *wifi_label;
extern lv_obj_t *wifi_hint;
extern lv_obj_t *wifi_footer;
extern lv_obj_t *update_panel;
extern lv_obj_t *update_ring;
extern lv_obj_t *update_label;
extern lv_obj_t *update_hint;
extern lv_obj_t *welcome_panel;
extern lv_obj_t *welcome_disk;

// Called by the panels' buttons. Implemented by the application.
void action(Action action);

void build_home(lv_obj_t *screen);
void build_panels(lv_obj_t *screen, const char *web_url);

lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y);
void set_battery(int percent);
// Shows "1 / 2"-style progress as dots; total 0 hides them.
void set_steps(lv_obj_t *steps, int current, int total);
// Text of the bottom pill; icon: 0 none, 1 dot, 2 envelope.
void set_couple_line(const char *text, int icon);
// icon: a reaction picture, or nullptr with heart = true for a drawn heart.
void show_notice(const char *title, const lv_image_dsc_t *icon, bool heart = false);
void hide_notice();
void set_update_progress(int percent);
void play_welcome();
// Restyles the settings rows after the list scrolled: the row in the middle
// is bright, the others fade towards the edge of the round screen.
void refresh_settings_rows();
void scroll_settings_to(int row, bool animate);

}  // namespace ui
