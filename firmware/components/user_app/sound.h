#pragma once
// Little sounds of the flat on the ES8311 codec and the speaker of the board
// (I2S on GPIO 38/39/41/42, amplifier enable on GPIO 46). Each sound is a
// short tune synthesised on the fly; a task plays it so the screen never waits.

enum class Sound : unsigned char {
    tap,        // a soft tick
    kiss,       // «чмок»: a quick high blip falling down
    hug,        // a warm rising chord
    laugh,      // «хи-хи»
    tune,       // a little dance tune
    surprise,   // «!»
    knock,      // two knocks on the glass (prologue)
    light,      // the lamp switch
    heartbeat,  // a low double thump
    hello,      // a short greeting (a photo, «думаю о тебе»)
    sparkle,    // tidy done, something nice
};

void sound_init();
// 0 off, 1 quiet, 2 medium, 3 loud; saved in NVS.
int sound_level();
void sound_set_level(int level);
// Plays now unless another sound is playing (then this one is dropped).
void sound_play(Sound sound);
