#pragma once
// BIBI's sounds through the ES8311 codec and the speaker in the case
// (speaker_test.cpp). Non-blocking: speaker_play() hands the cue to one task.
// tap..test are the cues verified on the first keychain in build 20; the rest
// are the flat's moments, short tunes in the same style.
enum class Cue {
    tap, photo, reaction, purchase, test,
    kiss, hug, laugh, tune, surprise, knock, light, heartbeat, hello, sparkle,
};
void speaker_init();
int speaker_level();           // 0 off, 1 quiet, 2 medium, 3 loud
bool speaker_set_level(int level);
void speaker_play(Cue cue);
