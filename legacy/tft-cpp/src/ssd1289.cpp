// SSD1289 driver for ESP32 — Arduino C++ port of the working MicroPython version.
// Bus protocol: WaveShare 8/16-bit MCU adapter w/ 74HC573 latch + 74ALVC164245 xcvr.
// WR held LOW permanently; per 16-bit word: latch low byte via DLE, present high
// byte, pulse CS low/high to clock word into the LCD.
#include "ssd1289.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_struct.h"

namespace SSD1289 {

// GPIO map — DO NOT CHANGE.
static constexpr uint8_t DATA_PINS[8] = {13, 14, 27, 26, 25, 33, 32, 4};
static constexpr uint8_t PIN_RS   = 22;
static constexpr uint8_t PIN_WR   = 21;
static constexpr uint8_t PIN_RD   = 19;
static constexpr uint8_t PIN_RST  = 18;
static constexpr uint8_t PIN_CS   = 5;
static constexpr uint8_t PIN_DDIR = 15;
static constexpr uint8_t PIN_DLE  = 2;

static constexpr uint32_t RS_BIT  = 1u << PIN_RS;
static constexpr uint32_t WR_BIT  = 1u << PIN_WR;
static constexpr uint32_t RD_BIT  = 1u << PIN_RD;
static constexpr uint32_t RST_BIT = 1u << PIN_RST;
static constexpr uint32_t CS_BIT  = 1u << PIN_CS;
static constexpr uint32_t DDIR_BIT = 1u << PIN_DDIR;
static constexpr uint32_t DLE_BIT  = 1u << PIN_DLE;

// Precomputed per-byte set/clear masks split between OUT (pins 0-31) and OUT1 (32+).
// DATA_PINS 0..4,7 are <32 → OUT; DATA_PINS 5,6 (GPIO33,32) → OUT1.
static uint32_t SET_LO[256];
static uint32_t CLR_LO[256];
static uint32_t SET_HI[256];
static uint32_t CLR_HI[256];
// "All data pins low/high" masks — used to clear before each set
static constexpr uint32_t ALL_DATA_LO_MASK =
    (1u << 13) | (1u << 14) | (1u << 27) | (1u << 26) | (1u << 25) | (1u << 4);
static constexpr uint32_t ALL_DATA_HI_MASK =
    (1u << (33 - 32)) | (1u << (32 - 32));

static uint32_t g_last_fill_us = 0;

static inline void w1ts_lo(uint32_t m) { GPIO.out_w1ts = m; }
static inline void w1tc_lo(uint32_t m) { GPIO.out_w1tc = m; }
static inline void w1ts_hi(uint32_t m) { GPIO.out1_w1ts.val = m; }
static inline void w1tc_hi(uint32_t m) { GPIO.out1_w1tc.val = m; }

static void build_tables() {
    for (int b = 0; b < 256; b++) {
        uint32_t set_lo = 0, clr_lo = 0, set_hi = 0, clr_hi = 0;
        for (int i = 0; i < 8; i++) {
            uint8_t gpio = DATA_PINS[i];
            int bit = (b >> i) & 1;
            if (gpio < 32) {
                if (bit) set_lo |= (1u << gpio);
                else     clr_lo |= (1u << gpio);
            } else {
                if (bit) set_hi |= (1u << (gpio - 32));
                else     clr_hi |= (1u << (gpio - 32));
            }
        }
        SET_LO[b] = set_lo; CLR_LO[b] = clr_lo;
        SET_HI[b] = set_hi; CLR_HI[b] = clr_hi;
    }
}

// One byte onto the 8-pin bus. Clear-all-data then set the right ones for both registers.
static inline IRAM_ATTR void put_byte(uint8_t b) {
    GPIO.out_w1tc  = ALL_DATA_LO_MASK;
    GPIO.out1_w1tc.val = ALL_DATA_HI_MASK;
    GPIO.out_w1ts  = SET_LO[b];
    GPIO.out1_w1ts.val = SET_HI[b];
}

// Send a 16-bit word (cmd or data). RS=0 cmd, RS=1 data.
static inline IRAM_ATTR void send16(uint16_t value, bool is_cmd) {
    if (is_cmd) GPIO.out_w1tc = RS_BIT;
    else        GPIO.out_w1ts = RS_BIT;

    // DLE high (latch transparent), put low byte
    GPIO.out_w1ts = DLE_BIT;
    put_byte(value & 0xFF);
    // DLE low — latch captures low byte
    GPIO.out_w1tc = DLE_BIT;
    // Put high byte
    put_byte((value >> 8) & 0xFF);
    // Pulse CS low/high to clock the 16-bit word
    GPIO.out_w1tc = CS_BIT;
    GPIO.out_w1ts = CS_BIT;
}

static inline void cmd(uint16_t c) { send16(c, true); }
static inline void dat(uint16_t d) { send16(d, false); }
static inline void writeReg(uint16_t r, uint16_t v) { cmd(r); dat(v); }

static void hard_reset() {
    digitalWrite(PIN_RST, HIGH); delay(5);
    digitalWrite(PIN_RST, LOW);  delay(20);
    digitalWrite(PIN_RST, HIGH); delay(150);
}

void init() {
    build_tables();

    // Configure all pins as outputs with initial values matching MicroPython driver.
    for (int i = 0; i < 8; i++) {
        pinMode(DATA_PINS[i], OUTPUT);
        digitalWrite(DATA_PINS[i], LOW);
    }
    pinMode(PIN_RS,   OUTPUT); digitalWrite(PIN_RS,   LOW);
    pinMode(PIN_WR,   OUTPUT); digitalWrite(PIN_WR,   LOW);   // WR held LOW
    pinMode(PIN_RD,   OUTPUT); digitalWrite(PIN_RD,   HIGH);
    pinMode(PIN_RST,  OUTPUT); digitalWrite(PIN_RST,  HIGH);
    pinMode(PIN_CS,   OUTPUT); digitalWrite(PIN_CS,   HIGH);
    pinMode(PIN_DDIR, OUTPUT); digitalWrite(PIN_DDIR, HIGH);  // MCU→LCD
    pinMode(PIN_DLE,  OUTPUT); digitalWrite(PIN_DLE,  HIGH);

    hard_reset();

    static const uint16_t seq[][2] = {
        {0x0000,0x0001},{0x0003,0xA8A4},{0x000C,0x0000},{0x000D,0x080C},
        {0x000E,0x2B00},{0x001E,0x00B0},{0x0001,0x2B3F},{0x0002,0x0600},
        {0x0010,0x0000},{0x0011,0x6070},{0x0005,0x0000},{0x0006,0x0000},
        {0x0016,0xEF1C},{0x0017,0x0003},{0x0007,0x0133},{0x000B,0x0000},
        {0x000F,0x0000},{0x0041,0x0000},{0x0042,0x0000},{0x0048,0x0000},
        {0x0049,0x013F},{0x004A,0x0000},{0x004B,0x0000},{0x0044,0xEF00},
        {0x0045,0x0000},{0x0046,0x013F},{0x0030,0x0707},{0x0031,0x0204},
        {0x0032,0x0204},{0x0033,0x0502},{0x0034,0x0507},{0x0035,0x0204},
        {0x0036,0x0204},{0x0037,0x0502},{0x003A,0x0302},{0x003B,0x0302},
        {0x0023,0x0000},{0x0024,0x0000},{0x0025,0x8000},
    };
    for (auto &p : seq) { writeReg(p[0], p[1]); delay(5); }
    writeReg(0x004F, 0); writeReg(0x004E, 0);
    delay(30);
}

void set_window(int x0, int y0, int x1, int y1) {
    writeReg(0x0044, ((x1 & 0xFF) << 8) | (x0 & 0xFF));
    writeReg(0x0045, y0 & 0x1FF);
    writeReg(0x0046, y1 & 0x1FF);
    writeReg(0x004E, x0 & 0xFF);
    writeReg(0x004F, y0 & 0x1FF);
}

// Inner-loop hot path: write `n` pixels of a single color. Pulls all per-byte
// register-mask lookups out of the loop. Each pixel = 2 byte-writes + CS pulse.
static inline IRAM_ATTR void blast(uint32_t n, uint16_t color) {
    uint8_t hi = (color >> 8) & 0xFF;
    uint8_t lo = color & 0xFF;
    const uint32_t sl_hi = SET_LO[hi], cl_hi = CLR_LO[hi];
    const uint32_t sh_hi = SET_HI[hi], ch_hi = CLR_HI[hi];
    const uint32_t sl_lo = SET_LO[lo], cl_lo = CLR_LO[lo];
    const uint32_t sh_lo = SET_HI[lo], ch_lo = CLR_HI[lo];
    GPIO.out_w1ts = RS_BIT;  // data mode

    for (uint32_t i = 0; i < n; i++) {
        // DLE high, put lo byte
        GPIO.out_w1ts = DLE_BIT;
        if (cl_lo) GPIO.out_w1tc = cl_lo;
        if (sl_lo) GPIO.out_w1ts = sl_lo;
        if (ch_lo) GPIO.out1_w1tc.val = ch_lo;
        if (sh_lo) GPIO.out1_w1ts.val = sh_lo;
        // DLE low, put hi byte
        GPIO.out_w1tc = DLE_BIT;
        if (cl_hi) GPIO.out_w1tc = cl_hi;
        if (sl_hi) GPIO.out_w1ts = sl_hi;
        if (ch_hi) GPIO.out1_w1tc.val = ch_hi;
        if (sh_hi) GPIO.out1_w1ts.val = sh_hi;
        // CS pulse
        GPIO.out_w1tc = CS_BIT;
        GPIO.out_w1ts = CS_BIT;
    }
}

void fill_screen(uint16_t color) {
    uint32_t t0 = micros();
    set_window(0, 0, 239, 319);
    cmd(0x0022);
    blast(240u * 320u, color);
    g_last_fill_us = micros() - t0;
}

void fill_rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);
    cmd(0x0022);
    blast((uint32_t)w * (uint32_t)h, color);
}

uint32_t last_fill_screen_us() { return g_last_fill_us; }

} // namespace SSD1289
