#pragma once

#include "lvgl.h"

enum class PhotoReaction { heart, laugh, think, angry, kiss };

const char *photo_reaction_name(PhotoReaction reaction);
const lv_image_dsc_t *photo_reaction_icon(PhotoReaction reaction);
void photo_reactions_init(lv_obj_t *parent, void (*send)(PhotoReaction), void (*done)());
void photo_reactions_open();
void photo_reactions_pending();
void photo_reactions_result(PhotoReaction reaction, bool sent);
void photo_reactions_hide();
bool photo_reactions_visible();
