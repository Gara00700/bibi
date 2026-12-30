#pragma once

#include "driver/i2c_master.h"

void bmi160_motion_init(i2c_master_bus_handle_t bus);
void bmi160_motion_enable(bool enabled);
bool bmi160_motion_take_shake();
void bmi160_motion_log();
