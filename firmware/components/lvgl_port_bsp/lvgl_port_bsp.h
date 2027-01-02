#ifndef LVGL_PORT_BSP_H
#define LVGL_PORT_BSP_H

void Lvgl_PortInit(void);

bool Lcd_SetBacklight(uint8_t brightness);

bool lvgl_lock(int timeout_ms);
void lvgl_unlock(void);


#endif