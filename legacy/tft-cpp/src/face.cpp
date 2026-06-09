// Face state machine — sprite-atlas + animator FSM
// Generated from /home/alice/.local/share/signal-cli/.../sprite_sheet.png
#include "face.h"
#include "ssd1289.h"
#include "sprites_data.h"

namespace Face {

using Sprites::FRAMES;
using Sprites::PALETTE;

static constexpr int SCREEN_W = 320;
static constexpr int SCREEN_H = 240;
static constexpr int X0_OFF = (SCREEN_W - SW * SCALE) / 2;
static constexpr int Y0_OFF = (SCREEN_H - SH * SCALE) / 2;
static constexpr uint16_t BG_COLOR = 0x0000;

// Frame indices (0-based; +1 = Jason's labels 1..20)
enum : int {
    F_LOOK_LEFT     = 0,   // #1
    F_LOOK_RIGHT    = 1,   // #2
    F_LOOK_STRAIGHT = 2,   // #3
    F_LOOK_UP_LEFT  = 3,   // #4
    F_SMILE_BLINK   = 4,   // #5 — blink counterpart of #3
    F_LOOK_BLINK    = 5,   // #6 — blink (direction defaulted)
    F_NEUTRAL_BLINK = 6,   // #7 — blink counterpart of #8
    F_NEUTRAL       = 7,   // #8
    F_FLAT_BLINK    = 8,   // #9 — closed-eye flat-mouth (sleeping)
    F_SAD_SMALL     = 9,   // #10
    F_SAD           = 10,  // #11
    F_SAD_VAR       = 11,  // #12
    F_QUIET_O       = 12,  // #13
    F_TALK_O        = 13,  // #14
    F_TALK_WIDE     = 14,  // #15
    F_NEUTRAL_2     = 15,  // #16
    F_TALK_1        = 16,  // #17
    F_TALK_2        = 17,  // #18
    F_TALK_3        = 18,  // #19
    F_TALK_SILENT   = 19,  // #20
};

struct StateCfg {
    int base;
    int blink;
    bool wander;
    bool talk;
};

// Same table as the Qualia firmware to keep behavior parity across faces.
static const char* const STATE_NAMES[] = {
    "idle", "listening", "thinking", "speaking", "sleeping", "error"
};
static const StateCfg STATE_CFG[] = {
    /* idle      */ {F_NEUTRAL,       F_NEUTRAL_BLINK, true,  false},
    /* listening */ {F_LOOK_STRAIGHT, F_SMILE_BLINK,   false, false},
    /* thinking  */ {F_LOOK_UP_LEFT,  F_LOOK_BLINK,    false, false},
    /* speaking  */ {F_LOOK_STRAIGHT, F_SMILE_BLINK,   false, true},
    /* sleeping  */ {F_FLAT_BLINK,    F_FLAT_BLINK,    false, false},
    /* error     */ {F_SAD,           F_NEUTRAL_BLINK, false, false},
};
static constexpr int N_STATES = sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]);

static const int TALK_CYCLE[] = {F_TALK_1, F_TALK_2, F_TALK_3, F_TALK_SILENT};
static constexpr int TALK_LEN = 4;
static const int WANDER[] = {F_LOOK_LEFT, F_LOOK_STRAIGHT, F_LOOK_UP_LEFT, F_LOOK_RIGHT, F_LOOK_STRAIGHT};
static constexpr int WANDER_LEN = 5;

static const char* const ALIAS_NAMES[]   = {"sleep"};
static const char* const ALIAS_TARGETS[] = {"sleeping"};
static constexpr int N_ALIASES = 1;

static const char* ALL_VALID[N_STATES + N_ALIASES];
static bool g_valid_initted = false;
static void ensure_valid_list() {
    if (g_valid_initted) return;
    for (int i = 0; i < N_STATES; i++) ALL_VALID[i] = STATE_NAMES[i];
    for (int i = 0; i < N_ALIASES; i++) ALL_VALID[N_STATES + i] = ALIAS_NAMES[i];
    g_valid_initted = true;
}
const char* const* valid_states(size_t& count) {
    ensure_valid_list();
    count = N_STATES + N_ALIASES;
    return ALL_VALID;
}

static int find_state_index(const char* name) {
    for (int i = 0; i < N_STATES; i++)
        if (strcmp(name, STATE_NAMES[i]) == 0) return i;
    return -1;
}
static const char* resolve_alias(const char* name) {
    for (int i = 0; i < N_ALIASES; i++)
        if (strcmp(name, ALIAS_NAMES[i]) == 0) return ALIAS_TARGETS[i];
    return name;
}

// Logical→chip-native rectangle (preserved from prior firmware).
static void rfill(int x, int y, int w, int h, uint16_t color) {
    int chip_x = (SCREEN_H - 1) - y - h + 1;
    if (chip_x < 0) { h += chip_x; chip_x = 0; }
    if (chip_x + h > SCREEN_H) h = SCREEN_H - chip_x;
    if (h <= 0 || w <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (w <= 0) return;
    while (w > 96) {
        SSD1289::fill_rect(chip_x, x, h, 96, color);
        x += 96; w -= 96;
    }
    SSD1289::fill_rect(chip_x, x, h, w, color);
}

static void render_full(int frame_idx) {
    SSD1289::fill_screen(BG_COLOR);
    for (int row = 0; row < SH; row++) {
        const char* line = FRAMES[frame_idx][row];
        for (int col = 0; col < SW; col++) {
            int idx = line[col];
            idx = (idx >= 'a') ? (idx - 'a' + 10) : (idx - '0');
            if (idx == 0) continue;
            rfill(X0_OFF + col * SCALE, Y0_OFF + row * SCALE, SCALE, SCALE, PALETTE[idx]);
        }
    }
}

static uint32_t g_last_diff_us = 0;
static int g_last_diff_cells = 0;

static void render_diff(int old_idx, int new_idx) {
    if (old_idx == new_idx) { g_last_diff_us = 0; g_last_diff_cells = 0; return; }
    uint32_t t0 = micros();
    int cells = 0;
    for (int row = 0; row < SH; row++) {
        const char* o = FRAMES[old_idx][row];
        const char* n = FRAMES[new_idx][row];
        if (strcmp(o, n) == 0) continue;
        for (int col = 0; col < SW; col++) {
            if (o[col] == n[col]) continue;
            int ni = n[col];
            ni = (ni >= 'a') ? (ni - 'a' + 10) : (ni - '0');
            uint16_t color = (ni == 0) ? BG_COLOR : PALETTE[ni];
            rfill(X0_OFF + col * SCALE, Y0_OFF + row * SCALE, SCALE, SCALE, color);
            cells++;
        }
    }
    g_last_diff_us = micros() - t0;
    g_last_diff_cells = cells;
}

// ---- animator FSM ----
static String g_state = "idle";
static int g_state_idx = 0;       // index into STATE_CFG
static int g_current_frame = F_NEUTRAL;
static uint32_t g_next_blink = 0;
static uint32_t g_blink_off_at = 0;
static bool g_blinking = false;
static uint32_t g_next_wander = 0;
static uint32_t g_wander_off_at = 0;
static bool g_wandering = false;
static int g_wander_frame = F_LOOK_STRAIGHT;
static uint32_t g_next_talk = 0;
static int g_talk_idx = 0;

static uint32_t rand_range(uint32_t lo_ms, uint32_t hi_ms) {
    uint32_t r = esp_random() % (hi_ms - lo_ms);
    return lo_ms + r;
}

static void show_frame(int f) {
    if (f != g_current_frame) {
        render_diff(g_current_frame, f);
        g_current_frame = f;
    }
}

bool init() {
    g_state_idx = 0;
    render_full(STATE_CFG[0].base);
    g_current_frame = STATE_CFG[0].base;
    uint32_t now = millis();
    g_next_blink = now + rand_range(3500, 6000);
    g_next_wander = now + rand_range(4000, 8000);
    g_next_talk = now;
    return true;
}

bool set_state(const String& raw) {
    String name = raw;
    name.trim();
    const char* resolved = resolve_alias(name.c_str());
    int sidx = find_state_index(resolved);
    if (sidx < 0) return false;
    if (g_state == resolved) return true;
    g_state = resolved;
    g_state_idx = sidx;
    show_frame(STATE_CFG[sidx].base);
    uint32_t now = millis();
    g_next_blink = now + rand_range(3500, 6000);
    g_next_wander = now + rand_range(4000, 8000);
    g_next_talk = now;
    g_talk_idx = 0;
    g_blinking = false;
    g_wandering = false;
    return true;
}

const String& state() { return g_state; }

void tick(uint32_t now) {
    const StateCfg& cfg = STATE_CFG[g_state_idx];
    // Talk overrides everything
    if (cfg.talk) {
        if ((int32_t)(now - g_next_talk) >= 0) {
            int f = TALK_CYCLE[g_talk_idx];
            show_frame(f);
            g_talk_idx = (g_talk_idx + 1) % TALK_LEN;
            g_next_talk = now + 167; // ~6 fps
        }
        return;
    }
    // Blink
    if (g_blinking) {
        if ((int32_t)(now - g_blink_off_at) >= 0) {
            g_blinking = false;
            g_next_blink = now + rand_range(3500, 6000);
            show_frame(g_wandering ? g_wander_frame : cfg.base);
        }
        return;
    }
    if ((int32_t)(now - g_next_blink) >= 0) {
        g_blinking = true;
        g_blink_off_at = now + 120;
        show_frame(cfg.blink);
        return;
    }
    // Wander
    if (cfg.wander) {
        if (g_wandering) {
            if ((int32_t)(now - g_wander_off_at) >= 0) {
                g_wandering = false;
                g_next_wander = now + rand_range(4000, 8000);
                show_frame(cfg.base);
            }
            return;
        }
        if ((int32_t)(now - g_next_wander) >= 0) {
            g_wandering = true;
            g_wander_off_at = now + 1200;
            g_wander_frame = WANDER[esp_random() % WANDER_LEN];
            show_frame(g_wander_frame);
            return;
        }
    }
    // Idle hold
}

uint32_t last_diff_us() { return g_last_diff_us; }

} // namespace Face
