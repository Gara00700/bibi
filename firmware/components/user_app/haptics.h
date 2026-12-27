#pragma once

void haptics_init();
bool haptics_available();
int haptics_level();
bool haptics_set_level(int level);
void haptics_pulse();
// A rhythm: on, off, on, off... in ms (up to 8 steps), at the set strength.
void haptics_pattern(const unsigned short *steps, int count);
