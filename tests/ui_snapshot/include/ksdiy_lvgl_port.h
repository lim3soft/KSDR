#pragma once
#include "lvgl.h"
extern unsigned char backlight;
static inline bool ksdiy_lvgl_lock(int ms) { (void)ms; return true; }
static inline void ksdiy_lvgl_unlock(void) {}
static inline int ksdiy_lcd_set_brightness(unsigned char brightness) { backlight = brightness; return 0; }
