#pragma once

void haptics_init();
bool haptics_available();
int haptics_level();
bool haptics_set_level(int level);
void haptics_pulse();
