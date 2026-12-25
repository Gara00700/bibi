#pragma once
// BIBI's screens: the home overlay (clock, battery ring, "together" pill,
// notices) and the full-screen panels (settings, pairing, Wi-Fi setup,
// unpairing, update, welcome). Only LVGL is used here, so the desktop preview
// in tools/sim renders the same screens as the keychain.
//
// Style: black background for the AMOLED, warm cream text and one coral
// accent that matches the puppy's fur. Everything is laid out for the round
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

// Care actions, in the order of the buttons around the care screen.
enum class CareButton : uint8_t { meal, treat, games, light, heal, wash, flush, scold, shop };
constexpr int care_button_count = 9;

// What the care screen shows.
struct CareView {
    int levels[5];  // tama::Need order: food, fun, energy, clean, health
    bool asleep, light_on, sick, misbehaving;
    int poops;
    int discipline;
};

// The status screen.
struct StatusView {
    const char *name;     // the form, e.g. "Рыжик"
    const char *age;      // "Взрослый, 5 дней" (the device font has no middle dot)
    const char *weight;   // "9,8 кг"
    int food, fun;        // 0..100, shown as four hearts
    int discipline;       // 0..100, four segments
    int generation;
    int mistakes;
    int coins;
    int love;             // 0..4 hearts between the two puppies
    const char *family;   // "Родители: Рыжик и Пятныш" for the shared puppy, or nullptr
};

// One page of the shop: a shop::Item with what this keychain has of it.
struct ShopView {
    int item;             // shop::Item
    const char *category; // the section, "Еда"
    int page, pages;      // within the section
    int coins;
    const char *note;     // "В сумке: 2", "Надето", ...
    bool show_buy;        // false once a piece of clothing or the ring is owned
    bool can_buy;         // enough coins
    const char *use;      // "Дать", "Надеть", "Снять", "Предложение", or nullptr
    bool can_gift;        // shows the gift button
};

enum class Action : intptr_t {
    vibration,       // cycle the vibration strength
    wifi_setup,
    my_bibi,
    reset_open,
    reset_cancel,
    reset_confirm,
    pairing_close,   // tap on the pairing / "my BIBI" screen
    care_close,      // swipe down on the care screen
    status_open,     // tap in the middle of the care screen
    status_close,
    game_guess,      // the games screen: left or right
    game_catch,      //                   catch the bones
    games_close,
    new_egg,         // on the memorial screen
    game_visit,      // the games screen: visit the partner's puppy
    game_train,      // teach a trick
    game_bubbles,
    game_jump,
    game_hide,
    game_memory,
    game_fishing,
    game_maze,
    game_snake,
    games_page,      // the games screen: the other page of games
    update_check,    // settings: look for a firmware update now
    near_toggle,     // settings «Рядом»: look for the partner's keychain over Bluetooth
    shop_prev,       // the shop: swipe or arrows
    shop_next,
    shop_buy,
    shop_use,
    shop_close,
    shop_category,   // tap on the section name: the next section
    shop_gift,       // send the item to the partner's pet
    tree_open,       // the passport's family button
    tree_close,
    background,      // settings: the room or a dark background
    proposal_yes,    // the partner's puppy proposes
    proposal_no,
    wedding_close,
    name_gender,     // the name screen: boy or girl
    name_next,       // another suggestion
    name_edit,       // spell a name of your own
    name_done,
    letter_prev,     // the letter screen
    letter_next,
    letter_erase,
    letter_add,
    passport_close,
    album_open,      // the button on the passport
    album_prev,
    album_next,
    album_close,
    care_first,      // care_first + CareButton: a care button
};

// The species screen: genes::Species as int.
constexpr intptr_t species_base = 1000;
constexpr Action species_action(int species) { return static_cast<Action>(species_base + species); }

// The pet's passport: rows of a name and a value.
struct PassportView {
    const char *name;
    const char *rarity;     // "Редкий окрас"
    uint32_t rarity_color;
    int count;
    const char *rows[10][2];
};

// One page of the album: colour swatches (text nullptr) or lines of text.
struct AlbumView {
    int page, pages;
    const char *title;      // "Окрасы"
    const char *progress;   // "Открыто 23 из 49"
    uint32_t colors;        // found colours, one bit per genes colour
    const char *text;
};

constexpr Action care_action(CareButton button) {
    return static_cast<Action>(static_cast<intptr_t>(Action::care_first) + static_cast<intptr_t>(button));
}

// Home overlay, above the face and below the touch layer.
extern lv_obj_t *clock_label;
extern lv_obj_t *battery_ring;
extern lv_obj_t *couple_pill;
extern lv_obj_t *couple_label;
extern lv_obj_t *couple_icon;
extern lv_obj_t *notice;
extern lv_obj_t *notice_title;
extern lv_obj_t *notice_icon;
extern lv_obj_t *needs_layer;
extern lv_obj_t *care_hint;

// Panels.
extern lv_obj_t *settings_panel;
extern lv_obj_t *settings_list;
extern lv_obj_t *vibration_value;
extern lv_obj_t *background_value;
extern lv_obj_t *near_value;       // «Рядом»: on, off, the partner is here
extern lv_obj_t *wifi_value;       // the network BIBI is on: «Телефон: …» or «Дом: …»
extern lv_obj_t *update_value;     // «Обновление»: the build, or "Проверяем…"
extern lv_obj_t *care_panel;
extern lv_obj_t *care_name;
extern lv_obj_t *care_age;
extern lv_obj_t *care_status;
extern lv_obj_t *status_panel;
extern lv_obj_t *games_panel;
// page 0 or 1 of the games ring; -1 turns to the other one.
void show_games_page(int page);
// Springs the buttons of a ring panel out from the middle.
void pop_in(lv_obj_t *panel);
// A short word that rises over the pet and fades ("+5").
void float_text(lv_obj_t *screen, const char *text, uint32_t color);
extern lv_obj_t *game_label;     // score line at the top of the home screen during a game
extern lv_obj_t *game_arrows;    // "<  >" hint while a guess is expected
extern lv_obj_t *shop_panel;
extern lv_obj_t *proposal_panel;
extern lv_obj_t *proposal_text;
extern lv_obj_t *wedding_panel;
extern lv_obj_t *wedding_title;
extern lv_obj_t *wedding_text;
extern lv_obj_t *species_panel;
extern lv_obj_t *name_panel;
extern lv_obj_t *name_label;      // the name being chosen
extern lv_obj_t *name_gender;     // caption of the gender button
extern lv_obj_t *letters_panel;
extern lv_obj_t *letters_name;
extern lv_obj_t *letters_letter;
extern lv_obj_t *passport_panel;
extern lv_obj_t *album_panel;
extern lv_obj_t *tree_panel;
extern lv_obj_t *tree_names[3];   // mother, father, the pet
// Where the tree's portraits stand (centre x, ground y): the grandparents
// (mother's mother and father, father's mother and father), the parents, the pet.
constexpr int tree_grand_x[4] = {78, 158, 308, 388}, tree_grand_ground = 150;
constexpr int tree_parent_x[2] = {123, 343}, tree_parent_ground = 262, tree_pet_ground = 346;
// Draws the branches up to the grandparents too.
void set_tree_ancestors(bool shown);
extern lv_obj_t *tree_text;
extern lv_obj_t *memorial_panel;
extern lv_obj_t *memorial_title;
extern lv_obj_t *memorial_text;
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
// Needs 0..100 in tama::Need order (food, fun, energy, clean, health).
// The home ring shows the first four.
void set_needs(const int levels[5]);
// Updates the care screen: meters, the light button and which buttons matter now.
void set_care(const CareView &view);
void set_status(const StatusView &view);
void set_shop(const ShopView &view);
void set_passport(const PassportView &view);
void set_album(const AlbumView &view);
// Restyles the settings rows after the list scrolled: the row in the middle
// is bright, the others fade towards the edge of the round screen.
void refresh_settings_rows();
void scroll_settings_to(int row, bool animate);

}  // namespace ui
