#pragma once
#include <Arduino.h>
#include <vector>

namespace Face {

constexpr int SW = 18;
constexpr int SH = 20;
constexpr int SCALE = 11;

bool init();
bool set_state(const String& name);
const String& state();
void tick(uint32_t now_ms);

const char* const* valid_states(size_t& count);  // returns array of c-strings
uint32_t last_diff_us();
} // namespace Face
