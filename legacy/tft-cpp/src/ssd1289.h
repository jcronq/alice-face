#pragma once
#include <Arduino.h>

namespace SSD1289 {

constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

void init();
void fill_screen(uint16_t color);
void fill_rect(int x, int y, int w, int h, uint16_t color); // chip-native (x is "short" axis 0..239, y is 0..319)
void set_window(int x0, int y0, int x1, int y1);

// instrumentation
uint32_t last_fill_screen_us();

} // namespace SSD1289
