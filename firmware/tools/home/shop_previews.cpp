// Web catalogue thumbnails rendered with the same artwork and colours as Bibi.
#include <cstdio>

#include "home_actor.h"
#include "home_gfx.h"
#include "home_scene.h"
#include "home_shop.h"

using namespace home;

namespace {

constexpr int tile = 52;

struct Crop {
    int x, y, size;
};

Crop draw_interior(Frame &frame, const ShopItem &item) {
    World room;
    for (auto &hero : room.hero) hero.visible = false;
    room.props.mugs_side = true;
    render_room(frame, room, static_cast<Room>(item.room), 0);
    switch (item.slot) {
        case hall_walls: return {21, 16, 52};
        case kitchen_walls: return {25, 20, 56};
        case bath_tiles: return {10, 23, 54};
        case blanket: return {7, 56, 55};
        case couch: return {58, 51, 55};
        case mugs: return {128, 88, 24};
        default: return {0, 0, W};
    }
}

Crop draw_garment(Frame &frame, const ShopItem &item, int owner) {
    frame.clear(HC_CREAM);
    ActorDraw actor;
    actor.who = owner == 0 ? Who::sofa : Who::igor;
    actor.x = 77;
    actor.y = 82;
    actor.pose = Pose::stand;
    actor.face = Face::front;
    actor.eyes = Eyes::open;
    actor.mouth = Mouth::smile;
    actor.pyjamas = item.cut == Cut::pajama;
    draw_actor(frame, actor, 900);
    switch (item.cut) {
        case Cut::bow: case Cut::earrings: case Cut::glasses: return {63, 47, 28};
        case Cut::necklace: case Cut::pin: return {63, 51, 28};
        default: return {58, 47, 38};
    }
}

}  // namespace

int main() {
    int8_t worn[shop_slots];
    for (auto &item : worn) item = -1;
    Frame frame;
    for (int id = 0; id < shop_items; ++id) {
        shop_apply(worn, id);
        const auto &item = shop_item(id);
        const int owner = shop_owner(id);
        const Crop crop = owner < 0 ? draw_interior(frame, item) : draw_garment(frame, item, owner);
        uint16_t lut[256];
        relight(Light{}, lut);
        for (int y = 0; y < tile; ++y) {
            for (int x = 0; x < tile; ++x) {
                const uint16_t color = lut[frame.at(crop.x + x * crop.size / tile, crop.y + y * crop.size / tile)];
                const unsigned char rgb[] = {
                    static_cast<unsigned char>((color >> 11) * 255 / 31),
                    static_cast<unsigned char>(((color >> 5) & 63) * 255 / 63),
                    static_cast<unsigned char>((color & 31) * 255 / 31),
                };
                if (std::fwrite(rgb, 1, sizeof(rgb), stdout) != sizeof(rgb)) return 1;
            }
        }
    }
    return std::fflush(stdout) == 0 ? 0 : 1;
}
