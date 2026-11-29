#include "photo_reactions.h"

#include <array>
#include <cstdint>

namespace {
constexpr int icon_side = 13;
using Icon = std::array<uint32_t, icon_side * icon_side>;

constexpr uint32_t pixel(char symbol) {
    switch (symbol) {
        case 'o': return 0xFF49243E;
        case 'r': return 0xFFF54D83;
        case 'y': return 0xFFFFCB56;
        case 'p': return 0xFFFFA2AB;
        case 'b': return 0xFF6FCDF8;
        case 'w': return 0xFFFFF8EA;
        default: return 0;
    }
}

constexpr Icon make_icon(const std::array<const char *, icon_side> &rows) {
    Icon result = {};
    for (int y = 0; y < icon_side; ++y)
        for (int x = 0; x < icon_side && rows[y][x]; ++x)
            result[y * icon_side + x] = pixel(rows[y][x]);
    return result;
}

constexpr Icon icons[] = {
    make_icon({"", "..ooo.ooo", ".oppporrro", "opprrrrrrrrro", "oprrrrrrrrrro",
               ".orrrrrrrrro", "..orrrrrrro", "...orrrrro", "....orrro", ".....oro", "......o", "", ""}),
    make_icon({"", "....ooooo", "..ooyyyyoo", "..oyyyyyyyo", ".oyoyyyoyyo", ".ooyoyoyoyo",
               ".byyyyyyybo", ".byowwwoybo", "..oyoooyyo", "..ooyyyyoo", "....ooooo", "", ""}),
    make_icon({"", "....ooooo", "..ooyyyyoo", "..oyyyyyyyo", ".oyooyyyyyo", ".oyyyyyoyyo",
               ".oyoyyyooyo", ".oyyyyyyyyo", "..oyyoooyo", "..ooyywwoo", "....oowwo", "......o", ""}),
    make_icon({"", "....ooooo", "..oorrrroo", "..orrrrrrro", ".oorrrrrroo", ".oroorrooro",
               ".orrororrro", ".orrrrrrrro", "..orroorro", "..oorrrroo", "....ooooo", "", ""}),
    make_icon({"", "....ooooo", "..ooyyyyoo", "..oyyyyyyyo", ".oyoyyyoyyo", ".ooyoyyyyyo",
               ".oyyyyyoooyo", ".opyyyyyoyo", "..oyyyyyyo.r", "..ooyyyyo.rrr", "....ooooo..r", "", ""}),
};
constexpr const char *names[] = {"heart", "laugh", "think", "angry", "kiss"};
constexpr const char *labels[] = {"Like", "Laugh", "Thinking", "Angry", "Kiss"};
constexpr unsigned num_particles = 15;
struct Position { int16_t x, y; };
constexpr Position positions[num_particles] = {
    {0,0}, {-80,53}, {75,-59}, {94,89}, {-105,-73}, {18,-127}, {-119,3},
    {135,12}, {-20,121}, {2,-61}, {40,57}, {-56,-127}, {73,134}, {-88,111}, {109,-104}
};
lv_image_dsc_t images[5];
lv_obj_t *layer;
lv_obj_t *picker;
lv_obj_t *preview;
lv_obj_t *label;
lv_obj_t *feedback;
lv_obj_t *particles[num_particles];
lv_timer_t *animation;
void (*on_send)(PhotoReaction);
void (*on_done)();
unsigned selection;
bool successful;
uint32_t started;

void set_selection(unsigned index) {
    selection = index;
    lv_image_set_src(preview, &images[index]);
    lv_label_set_text(label, labels[index]);
}

void cycle(bool next) {
    set_selection(1 + (selection - 1 + (next ? 1 : 3)) % 4);
}

lv_obj_t *message(lv_obj_t *parent, const char *text, int y, const lv_font_t *font) {
    auto *node = lv_label_create(parent);
    lv_label_set_text(node, text);
    lv_obj_set_style_text_font(node, font, 0);
    lv_obj_set_style_text_color(node, lv_color_white(), 0);
    lv_obj_align(node, LV_ALIGN_CENTER, 0, y);
    return node;
}

void button(const char *text, int x, int y, int width, lv_event_cb_t callback) {
    auto *node = lv_button_create(picker);
    lv_obj_set_size(node, width, 44);
    lv_obj_align(node, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_bg_color(node, lv_color_hex(0x624596), 0);
    lv_obj_set_style_radius(node, 22, 0);
    message(node, text, 0, &lv_font_montserrat_16);
    lv_obj_set_gesture_bubble(node, true);
    lv_obj_add_event_cb(node, callback, LV_EVENT_CLICKED, nullptr);
}

void animate(lv_timer_t *) {
    const uint32_t elapsed = lv_tick_elaps(started);
    if (elapsed >= (successful ? 1500u : 1400u)) {
        photo_reactions_hide();
        on_done();
        return;
    }
    if (!successful) return;
    for (unsigned i = 0; i < num_particles; ++i) {
        const unsigned delay = i * 47;
        if (elapsed < delay) continue;
        const unsigned age = elapsed - delay;
        const unsigned peak = i == 0 ? 1500 : 720 + i % 4 * 120;
        const unsigned scale = age < 160 ? 160 + (peak - 160) * age / 160 : peak;
        if (lv_image_get_scale(particles[i]) != scale) lv_image_set_scale(particles[i], scale);
        lv_obj_set_hidden(particles[i], false);
    }
}
}

const char *photo_reaction_name(PhotoReaction reaction) {
    return names[static_cast<unsigned>(reaction)];
}

bool photo_reactions_visible() { return layer && !lv_obj_is_hidden(layer); }

void photo_reactions_hide() {
    if (!layer) return;
    if (animation) lv_timer_pause(animation);
    lv_obj_set_hidden(layer, true);
    for (auto *icon : particles) lv_obj_set_hidden(icon, true);
}

void photo_reactions_open() {
    photo_reactions_hide();
    set_selection(1);
    lv_obj_set_hidden(layer, false);
    lv_obj_set_hidden(picker, false);
    lv_obj_set_hidden(feedback, true);
}

void photo_reactions_pending() {
    photo_reactions_hide();
    lv_obj_set_hidden(layer, false);
    lv_obj_set_hidden(picker, true);
    lv_obj_set_hidden(feedback, false);
    lv_label_set_text(feedback, "Sending...");
}

void photo_reactions_result(PhotoReaction reaction, bool sent) {
    photo_reactions_pending();
    successful = sent;
    lv_label_set_text(feedback, sent ? "Reaction sent" : "Could not send");
    if (sent)
        for (auto *icon : particles) lv_image_set_src(icon, &images[static_cast<unsigned>(reaction)]);
    started = lv_tick_get();
    if (animation) {
        lv_timer_reset(animation);
        lv_timer_resume(animation);
    } else {
        photo_reactions_hide();
        on_done();
    }
}

void photo_reactions_init(lv_obj_t *parent, void (*send)(PhotoReaction), void (*done)()) {
    on_send = send;
    on_done = done;
    for (unsigned i = 0; i < 5; ++i) {
        images[i].header.magic = LV_IMAGE_HEADER_MAGIC;
        images[i].header.cf = LV_COLOR_FORMAT_ARGB8888;
        images[i].header.w = images[i].header.h = icon_side;
        images[i].header.stride = icon_side * sizeof(uint32_t);
        images[i].data_size = icon_side * icon_side * sizeof(uint32_t);
        images[i].data = reinterpret_cast<const uint8_t *>(icons[i].data());
    }
    layer = lv_obj_create(parent);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, lv_pct(100), lv_pct(100));
    lv_obj_center(layer);
    lv_obj_set_scrollable(layer, false);
    lv_obj_set_clickable(layer, true);
    picker = lv_obj_create(layer);
    lv_obj_remove_style_all(picker);
    lv_obj_set_size(picker, 284, 260);
    lv_obj_center(picker);
    lv_obj_set_style_radius(picker, 30, 0);
    lv_obj_set_style_bg_color(picker, lv_color_hex(0x231B36), 0);
    lv_obj_set_style_bg_opa(picker, LV_OPA_90, 0);
    lv_obj_set_scrollable(picker, false);
    lv_obj_set_clickable(picker, true);
    lv_obj_set_gesture_bubble(picker, false);
    lv_obj_add_event_cb(picker, [](lv_event_t *) {
        const auto *input = lv_indev_active();
        if (!input) return;
        const auto gesture = lv_indev_get_gesture_dir(input);
        if (gesture == LV_DIR_LEFT || gesture == LV_DIR_RIGHT) cycle(gesture == LV_DIR_LEFT);
    }, LV_EVENT_GESTURE, nullptr);
    message(picker, "Choose a reaction", -101, &lv_font_montserrat_16);
    preview = lv_image_create(picker);
    lv_image_set_scale(preview, 1370);
    lv_obj_align(preview, LV_ALIGN_CENTER, 0, -40);
    lv_obj_set_clickable(preview, true);
    lv_obj_set_gesture_bubble(preview, true);
    lv_obj_add_event_cb(preview, [](lv_event_t *) { on_send(static_cast<PhotoReaction>(selection)); },
                        LV_EVENT_SHORT_CLICKED, nullptr);
    label = message(picker, "", 14, &lv_font_montserrat_20);
    button(LV_SYMBOL_LEFT, -94, -30, 44, [](lv_event_t *) { cycle(false); });
    button(LV_SYMBOL_RIGHT, 94, -30, 44, [](lv_event_t *) { cycle(true); });
    button("Cancel", -63, 76, 110, [](lv_event_t *) { photo_reactions_hide(); on_done(); });
    button("Send", 63, 76, 110, [](lv_event_t *) { on_send(static_cast<PhotoReaction>(selection)); });
    for (unsigned i = 0; i < num_particles; ++i) {
        particles[i] = lv_image_create(layer);
        lv_obj_align(particles[i], LV_ALIGN_CENTER, positions[i].x, positions[i].y);
    }
    feedback = message(layer, "", 174, &lv_font_montserrat_16);
    lv_obj_set_style_bg_color(feedback, lv_color_hex(0x231B36), 0);
    lv_obj_set_style_bg_opa(feedback, LV_OPA_90, 0);
    lv_obj_set_style_pad_all(feedback, 9, 0);
    lv_obj_set_style_radius(feedback, 14, 0);
    animation = lv_timer_create(animate, 55, nullptr);
    photo_reactions_hide();
}
