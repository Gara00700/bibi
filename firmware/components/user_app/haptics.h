#pragma once
// The vibration motor on GPIO 1 (haptics.cpp): digital, active high.
void haptics_init();
bool haptics_available();
// 0 off, 1 «В сценках» (rhythms for the flat's moments), 2 «Тест 2/3».
int haptics_level();
bool haptics_set_level(int level);
// Does nothing since build 20: photos and taps do not buzz.
void haptics_pulse();
// A rhythm for a moment: on, off, on... in ms (up to 8 steps). Only in «В сценках».
void haptics_pattern(const unsigned short *steps, int count);
