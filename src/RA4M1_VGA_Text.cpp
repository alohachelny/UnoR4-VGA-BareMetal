// ============================================================
// RA4M1_VGA_Text.cpp - v1.0.0 (monochrome release)
// Text-mode VGA for Arduino Uno R4 Minima (Renesas RA4M1)
//
// Architecture: GPT7 + DMAC1 + DMAC0 + SPI1 @ 24 MHz
//   - GPT7 generates HSYNC (channel B) and line-start event (CCMPA)
//   - DMAC1 pushes the first video word on CCMPA
//   - DMAC0 pushes words 1..16 on SPI1_TXI events
//   - CPU generates the next line while DMA transmits the current one
//
// v1.0.0:
//   - Monochrome release. Row-color code removed.
//   - Geometry fixed for 64x50:
//       text 0..399, separator 400..407,
//       reserve 408..447 (5 rows, reserved),
//       status 448..479.
//   - P109 forced LOW before SPI.begin() to let the monitor
//     clamp its black level at startup.
// ============================================================
#include <SPI.h>
#include <stdarg.h>
#include <stdlib.h>
#include "RA4M1_VGA_Text.h"
#include "vga_font_cp866.h"

#define ENABLE_BUTTONS  1
#define CHECK_DELSR     0

#ifndef VGA_SLOT_ROWS_PER_FRAME_FAST
#define VGA_SLOT_ROWS_PER_FRAME_FAST 13
#endif

// ---- Video timing (VGA 640x480 @ 60 Hz) ----
#define V_TOTAL         525
#define V_SYNC_LINES    3
#define V_BACK          33
#define V_VISIBLE       480
#define ACTIVE_START    (V_SYNC_LINES + V_BACK)
#define ACTIVE_END      (ACTIVE_START + V_VISIBLE)
#define POLL_LINE       (V_TOTAL - 1)

#define CPU_FREQ_HZ     48000000UL
#define US_TO_TICKS(us) ((uint32_t)((us) * (CPU_FREQ_HZ / 1000000UL)))

#define HSYNC_HZ        31475.0
#define H_SYNC_CYC      183

// Line-start phase in GPT7 ticks. Adjustable with D2/D3 buttons.
#define DEF_BEG         200
#define BEG_MIN         192
#define BEG_MAX         204

#define VSYNC_PIN       8
#define SPI_REG         R_SPI1

// FSP event IDs
#define EVT_SPI1_TXI    0x0B3
#define EVT_GPT7_CCMPA  0x08F

#define ICU_DELSR(n)    (*(volatile uint32_t *)(0x40006280u + 4u * (n)))
#define ICU_IELSR(n)    (*(volatile uint32_t *)(0x40006300u + 4u * (n)))
#define DMA_DMAST       (*(volatile uint8_t  *)(0x40005200u))

#define WORDS_PER_LINE  VGA_WORDS_PER_LINE
#define WORDS_TEXT      VGA_WORDS_TEXT
#define RAM_TOTAL_KB    32

#define BTN_UP_MASK     (1u << 5)   // D2 = BEG++
#define BTN_DN_MASK     (1u << 4)   // D3 = BEG--

static RA4M1_VGA_Text *_vga_instance = nullptr;

// Cached status-bar text. Rebuilt once per 120 frames (each of the
// 4 lines on its own frame) to keep the line-5 cost low.
static char _cached_status[4][80];

// ------------------------------------------------------------
// Small string helpers for the status bar
// ------------------------------------------------------------
static char *_append_str(char *p, const char *s) {
    while (*s) *p++ = *s++;
    return p;
}

static char *_append_uint(char *p, uint32_t v, uint8_t d) {
    if (d > 10) d = 10;
    char t[10];
    for (uint8_t i = 0; i < d; i++) { t[d-1-i] = '0' + (v % 10); v /= 10; }
    for (uint8_t i = 0; i < d; i++) *p++ = t[i];
    return p;
}

// Append a size in KB with one decimal, e.g. "12.5"
static char *_append_kb1(char *p, uint16_t b) {
    uint32_t x10 = (((uint32_t)b << 3) + ((uint32_t)b << 1) + 512u) >> 10;
    p = _append_uint(p, x10 / 10u, 1);
    p = _append_str(p, ".");
    p = _append_uint(p, x10 % 10u, 1);
    return p;
}

// ------------------------------------------------------------
// Geometry per mode
// ------------------------------------------------------------
void RA4M1_VGA_Text::_apply_mode_config(Mode mode) {
    _cols = 64;
    _char_height = 8;

    if (mode == TEXT_64x35) {
        // Legacy/intermediate mode. Kept for compatibility, not the
        // reference mode. Only 2 of 4 status lines are visible here.
        _rows = 35; _text_lines = 358;
        _sep_top = _text_lines; _sep_bottom = _sep_top + 8;
        _status_top = 464; _status_bottom = 480;
    } else {
        // Reference mode: 50 text rows + separator + reserve + status.
        //   text      0..399   (50 rows x 8)
        //   separator 400..407 (8 px solid line)
        //   reserve   408..447 (5 rows, currently blank, reserved)
        //   status    448..479 (4 rows x 8)
        _rows = 50; _text_lines = 400;
        _sep_top = 400; _sep_bottom = 408;
        _status_top = 448; _status_bottom = 480;
    }
}

// ------------------------------------------------------------
// begin / hardware setup
// ------------------------------------------------------------
bool RA4M1_VGA_Text::begin(Mode mode) {
    _mode = mode;
    _vga_instance = this;
    _apply_mode_config(mode);

    memset(_text_buffer, 0, sizeof(_text_buffer));
    memset(_buf_a, 0, sizeof(_buf_a));
    memset(_buf_b, 0, sizeof(_buf_b));
    _cur_buf = _buf_a; _nxt_buf = _buf_b;

#if VGA_SCREEN_SLOTS >= 1
    memset(_slot0, 0, sizeof(_slot0)); _slot0_valid = false;
#endif
#if VGA_SCREEN_SLOTS >= 2
    memset(_slot1, 0, sizeof(_slot1)); _slot1_valid = false;
#endif

    _pending_slot = 0xFF; _pending_mode = LOAD_REPLACE;
    _pending_speed = LOAD_SMOOTH; _load_row = 0;

    _cursor_col = 0; _cursor_row = 0;
    _cursor_type = CURSOR_UNDERLINE; _cursor_visible = true;
    _cursor_blink_counter = 0;

    _inverse = false;

    _utf8_mode = false;
    _utf8_need = 0;
    _utf8_acc  = 0;

    _font_mode = FONT_DEFAULT; _user_font_ptr = nullptr; _user_font_t = nullptr;

    _frame_cycles = 0; _cpu_load = 0; _cpu_gen = 0; _cpu_cb = 0;
    _cpu_status = 0; _cpu_poll = 0; _cpu_free = 100; _cpu_peak = 0;

    _user_callback = nullptr; _user_callback_pre = nullptr;

    _start_cycles = 0; _frame_count = 0; _g_active_beg = DEF_BEG;

    if (!_setup_hardware()) return false;
    return true;
}

bool RA4M1_VGA_Text::_setup_hardware() {
    // Enable the DWT cycle counter (used for all timing)
    ITM->LAR = 0xC5ACCE55;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    __DSB();

    _setup_gpio();
    if (!_setup_spi()) return false;
#if CHECK_DELSR
    if (!_check_delsr()) return false;
#endif
    _setup_dmac();
    if (!_setup_gpt7()) return false;

    _load_font();
    _refresh_status();

    noInterrupts();
    return true;
}

void RA4M1_VGA_Text::_setup_gpio() {
    pinMode(VSYNC_PIN, OUTPUT);
    _vsync_high();
#if ENABLE_BUTTONS
    pinMode(2, INPUT_PULLUP);
    pinMode(3, INPUT_PULLUP);
#endif
}

bool RA4M1_VGA_Text::_setup_spi() {
    // Force MOSI low before SPI takes the pin. This lets the monitor
    // clamp its black level during its auto-sync window at startup.
    pinMode(11, OUTPUT);
    digitalWrite(11, LOW);
    delay(8);

    SPI.begin();
    pinMode(12, INPUT);   // MISO unused
    pinMode(13, INPUT);   // SCK unused (TX-only)
    pinPeripheral(11, (uint32_t)(IOPORT_CFG_PERIPHERAL_PIN | IOPORT_PERIPHERAL_SPI));
    delay(10);

    // Detach any FSP SPI interrupts so the framework does not
    // fight the DMA-driven video path.
    for (uint8_t i = 0; i < 32; i++) {
        uint32_t ev = ICU_IELSR(i) & 0x1FFu;
        if (ev >= 0x0B2 && ev <= 0x0B6) {
            NVIC_DisableIRQ((IRQn_Type)i);
            ICU_IELSR(i) = 0;
        }
    }

    // Direct SPI1 configuration, bypassing FSP overhead.
    SPI_REG->SPCR     = 0;
    SPI_REG->SPPCR    = 0;              // MOIFE = 0: keep last bit during pauses
    SPI_REG->SPBR     = 0;              // 24 MHz
    SPI_REG->SPDCR    = (1u << 5);      // 32-bit access to SPDR
    SPI_REG->SPCKD    = 0;
    SPI_REG->SSLND    = 0;
    SPI_REG->SPND     = 0;
    SPI_REG->SPCR2    = 0;
    SPI_REG->SPCMD[0] = (0x3u << 8);    // 32-bit frame
    // SPMS | TXMD | MSTR | SPTIE | SPE
    SPI_REG->SPCR     = (1u<<0)|(1u<<1)|(1u<<3)|(1u<<5)|(1u<<6);

    if ((SPI_REG->SPCR & (1u << 6)) == 0) return false;
    return true;
}

bool RA4M1_VGA_Text::_check_delsr() {
    ICU_DELSR(0) = EVT_SPI1_TXI;
    if ((ICU_DELSR(0) & 0x1FFu) != (EVT_SPI1_TXI & 0x1FFu)) return false;
    ICU_DELSR(1) = EVT_GPT7_CCMPA;
    if ((ICU_DELSR(1) & 0x1FFu) != (EVT_GPT7_CCMPA & 0x1FFu)) return false;
    return true;
}

void RA4M1_VGA_Text::_setup_dmac() {
    R_MSTP->MSTPCRA &= ~(1u << 22);   // Enable DMAC module
    DMA_DMAST = 1;

    // DMAC0: words 1..16, triggered by SPI1_TXI
    R_DMAC0->DMAMD = 0x8000;          // Source increment, dest fixed
    R_DMAC0->DMDAR = (uint32_t)&SPI_REG->SPDR;
    R_DMAC0->DMTMD = 0x0201;          // 32-bit, event trigger

    // DMAC1: word 0, triggered by GPT7 compare match A
    R_DMAC1->DMAMD = 0x0000;          // Source fixed, dest fixed
    R_DMAC1->DMDAR = (uint32_t)&SPI_REG->SPDR;
    R_DMAC1->DMTMD = 0x0201;

    ICU_DELSR(0) = EVT_SPI1_TXI;
    ICU_DELSR(1) = EVT_GPT7_CCMPA;
}

bool RA4M1_VGA_Text::_setup_gpt7() {
    if (!_hsync_timer.begin(TIMER_MODE_PWM, GPT_TIMER, 7, HSYNC_HZ, 50.0)) return false;
    pinPeripheral(9, (uint32_t)(IOPORT_CFG_PERIPHERAL_PIN | IOPORT_PERIPHERAL_GPT1));
    _hsync_timer.enable_pwm_channel(CHANNEL_B);
    _hsync_timer.open();

    _g_period = (uint32_t)R_GPT7->GTPR + 1;
    _hsync_timer.set_duty_cycle(_g_period - H_SYNC_CYC, CHANNEL_B);
    _hsync_timer.start();

    // Enable GPT7 compare-match A event (required for DMAC1)
    R_GPT7->GTINTAD |= 1u;
    _set_start_compare(_g_active_beg);

    _g_t_line = _waitGptWrap();
    return true;
}

// ------------------------------------------------------------
// Fonts
// ------------------------------------------------------------
void RA4M1_VGA_Text::_load_font_from(const uint8_t *src, uint8_t *dst) {
    // Transpose [256][8] -> [8][256] for byte-per-row scan-out.
    for (uint16_t ch = 0; ch < 256; ch++)
        for (uint8_t r = 0; r < 8; r++)
            dst[r * 256 + ch] = pgm_read_byte(&src[ch * 8 + r]);
}

void RA4M1_VGA_Text::_load_font() {
    _load_font_from((const uint8_t *)font_cp866, _cp866_font_t);
    _active_font = _cp866_font_t;
    _font_mode = FONT_DEFAULT;
}

bool RA4M1_VGA_Text::setUserFont(const uint8_t *user_font) {
    if (!user_font) return false;
    if (!_user_font_t) {
        _user_font_t = (uint8_t *)malloc(8 * 256);
        if (!_user_font_t) return false;
    }
    _load_font_from(user_font, _user_font_t);
    _user_font_ptr = user_font;
    return true;
}

bool RA4M1_VGA_Text::hasUserFont() { return _user_font_t != nullptr; }

RA4M1_VGA_Text::FontMode RA4M1_VGA_Text::getFontMode() { return _font_mode; }

void RA4M1_VGA_Text::setFontMode(FontMode mode) {
    if (mode == FONT_USER && !_user_font_t) return;
    if (mode == _font_mode) return;
    _font_mode = mode;
    _active_font = (mode == FONT_USER) ? _user_font_t : _cp866_font_t;
}

const uint8_t *RA4M1_VGA_Text::getDefaultFont() {
    return (const uint8_t *)font_cp866;
}

// ------------------------------------------------------------
// Status bar text builders
// ------------------------------------------------------------
void RA4M1_VGA_Text::_build_status_line0(char *buf) {
    char *p = buf;
    p = _append_str(p,  "BEG: "); p = _append_uint(p, _g_active_beg, 3);
    p = _append_str(p,  " F: ");  p = _append_uint(p, _frame_count % 100000, 5);
    p = _append_str(p,  " G: ");  p = _append_uint(p, _cpu_gen, 2);
    p = _append_str(p,  " C: ");  p = _append_uint(p, _cpu_cb, 2);
    p = _append_str(p,  " S: ");  p = _append_uint(p, _cpu_status, 2);
    p = _append_str(p,  " P: ");  p = _append_uint(p, _cpu_poll, 2);
    p = _append_str(p,  " Fr: "); p = _append_uint(p, _cpu_free, 2);
    p = _append_str(p,  " PK: "); p = _append_uint(p, _cpu_peak, 3);
    *p = 0;
}

void RA4M1_VGA_Text::_build_status_line1(char *buf) {
    char *p = buf;
    p = _append_str(p,  "M: "); p = _append_str(p, getModeName());
    p = _append_str(p,  " C: "); p = _append_uint(p, _cols, 2);
    p = _append_str(p,  " R: "); p = _append_uint(p, _rows, 2);
    p = _append_str(p,  " P: "); p = _append_uint(p, _g_period, 4);
    p = _append_str(p,  " FW: "); p = _append_str(p, FW_VERSION);
    *p = 0;
}

void RA4M1_VGA_Text::_build_status_line2(char *buf) {
    uint16_t vu = (uint16_t)_cols * _rows;
    uint16_t va = (uint16_t)sizeof(_text_buffer);
    uint16_t du = (uint16_t)(sizeof(_cp866_font_t) + sizeof(_buf_a) + sizeof(_buf_b) + 200);
    uint16_t sl = getSlotUsed();
    uint16_t tt = (uint16_t)(va + du + sl);
    char *p = buf;
    p  = _append_str(p,  "RAM: "); p = _append_kb1(p, tt);
    p  = _append_str(p,  "K/ ");   p = _append_uint(p, RAM_TOTAL_KB, 2);
    p  = _append_str(p,  "K VID: "); p = _append_kb1(p, vu);
    p  = _append_str(p,  "K DAT: "); p = _append_kb1(p, du);
    p  = _append_str(p,  "K SL: ");  p = _append_kb1(p, sl);
    p  = _append_str(p,  "K ");
    *p = 0;
}

void RA4M1_VGA_Text::_build_status_line3(char *buf) {
    char *p = buf;
    p = _append_str(p,  "D2/D3=BEG   "); p = _append_str(p, getModeName());
    p = _append_str(p,  "   ");           p = _append_str(p, FW_VERSION);
    *p = 0;
}

void RA4M1_VGA_Text::_refresh_status() {
    _build_status_line0(_cached_status[0]);
    _build_status_line1(_cached_status[1]);
    _build_status_line2(_cached_status[2]);
    _build_status_line3(_cached_status[3]);
}

// ------------------------------------------------------------
// Text
// ------------------------------------------------------------
void RA4M1_VGA_Text::clear() {
    memset(_text_buffer, 0, sizeof(_text_buffer));
    _cursor_col = 0; _cursor_row = 0;
}

void RA4M1_VGA_Text::fillScreen(char c) {
    memset(_text_buffer, (uint8_t)c, sizeof(_text_buffer));
    _cursor_col = 0; _cursor_row = 0;
}

void RA4M1_VGA_Text::setCursor(uint8_t col, uint8_t row) {
    if (col < _cols) _cursor_col = col;
    if (row < _rows) _cursor_row = row;
}

void RA4M1_VGA_Text::getCursor(uint8_t &col, uint8_t &row) {
    col = _cursor_col; row = _cursor_row;
}

void RA4M1_VGA_Text::setCursorType(CursorType type) { _cursor_type = type; }

void RA4M1_VGA_Text::setUtf8(bool enable) {
    _utf8_mode = enable;
    _utf8_need = 0;
    _utf8_acc  = 0;
}

bool RA4M1_VGA_Text::getUtf8() { return _utf8_mode; }

void RA4M1_VGA_Text::_putCp866(uint8_t c) {
    if (c == '\n') { _newline(); return; }
    if (c == '\r') { _cursor_col = 0; return; }
    if (c == '\t') {
        _cursor_col = (_cursor_col + 4) & ~3;
        if (_cursor_col >= _cols) _newline();
        return;
    }
    if (_cursor_col >= _cols) _newline();
    _text_buffer[_cursor_row][_cursor_col] = (char)c;
    _cursor_col++;
}

void RA4M1_VGA_Text::putChar(char c) {
    if (!_utf8_mode) { _putCp866((uint8_t)c); return; }

    uint8_t b = (uint8_t)c;
    if (_utf8_need == 0) {
        if (b < 0x80)                 { _putCp866(b); return; }
        if (b >= 0xC0 && b <= 0xDF)   { _utf8_acc = b & 0x1F; _utf8_need = 1; return; }
        if (b >= 0xE0 && b <= 0xEF)   { _utf8_acc = b & 0x0F; _utf8_need = 2; return; }
        _putCp866('?');
        return;
    }
    if (b < 0x80 || b > 0xBF) {
        _utf8_need = 0; _utf8_acc = 0;
        _putCp866('?');
        return;
    }
    _utf8_acc = (uint16_t)((_utf8_acc << 6) | (b & 0x3F));
    if (--_utf8_need == 0) {
        uint16_t cp = _utf8_acc;
        _utf8_acc = 0;
        _putCp866(_utf8_to_cp866(cp));
    }
}

uint8_t RA4M1_VGA_Text::_utf8_to_cp866(uint16_t cp) {
    if (cp >= 0x0410 && cp <= 0x042F) return (uint8_t)(0x80 + (cp - 0x0410));
    if (cp >= 0x0430 && cp <= 0x043F) return (uint8_t)(0xA0 + (cp - 0x0430));
    if (cp >= 0x0440 && cp <= 0x044F) return (uint8_t)(0xE0 + (cp - 0x0440));
    if (cp == 0x0401) return (uint8_t)0x85;   // ¨ -> Å (no ¨ in KeyRus)
    if (cp == 0x0451) return (uint8_t)0xA5;   // ¸ -> å
    if (cp == 0x2014 || cp == 0x2013) return '-';
    if (cp == 0x00AB) return '<';
    if (cp == 0x00BB) return '>';
    if (cp == 0x2026) return '.';
    return '?';
}

void RA4M1_VGA_Text::print(const char *str) { while (*str) putChar(*str++); }

void RA4M1_VGA_Text::println(const char *str) { print(str); putChar('\n'); }

void RA4M1_VGA_Text::printAt(uint8_t x, uint8_t y, const char *str) {
    if (x >= _cols || y >= _rows) return;
    uint8_t sc = _cursor_col, sr = _cursor_row;
    _cursor_col = x; _cursor_row = y;
    print(str);
    _cursor_col = sc; _cursor_row = sr;
}

void RA4M1_VGA_Text::_newline() {
    _cursor_col = 0; _cursor_row++;
    if (_cursor_row >= _rows) { scrollUp(1); _cursor_row = _rows - 1; }
}

char *RA4M1_VGA_Text::getLine(uint8_t row) {
    return (row >= _rows) ? nullptr : _text_buffer[row];
}

char *RA4M1_VGA_Text::getTextBufferPtr() { return (char *)_text_buffer; }

void RA4M1_VGA_Text::setChar(uint8_t col, uint8_t row, char c) {
    if (col < _cols && row < _rows) _text_buffer[row][col] = c;
}

char RA4M1_VGA_Text::getChar(uint8_t col, uint8_t row) {
    return (col < _cols && row < _rows) ? _text_buffer[row][col] : 0;
}

void RA4M1_VGA_Text::setInverse(bool inverse) { _inverse = inverse; }
bool RA4M1_VGA_Text::getInverse() { return _inverse; }

// ------------------------------------------------------------
// Scroll
// ------------------------------------------------------------
void RA4M1_VGA_Text::scrollUp(uint8_t lines) {
    if (lines == 0 || lines >= _rows) { clear(); return; }
    for (uint8_t r = 0; r < _rows - lines; r++)
        memcpy(_text_buffer[r], _text_buffer[r+lines], _cols);
    for (uint8_t r = _rows - lines; r < _rows; r++)
        memset(_text_buffer[r], 0, _cols);
}

void RA4M1_VGA_Text::scrollDown(uint8_t lines) {
    if (lines == 0 || lines >= _rows) { clear(); return; }
    for (int16_t r = _rows-1; r >= (int16_t)lines; r--)
        memcpy(_text_buffer[r], _text_buffer[r-lines], _cols);
    for (uint8_t r = 0; r < lines; r++)
        memset(_text_buffer[r], 0, _cols);
}

void RA4M1_VGA_Text::scrollRegion(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                                  ScrollDir dir, uint8_t lines, char fill, bool wrap) {
    if (w == 0 || h == 0 || lines == 0) return;
    if (x >= _cols || y >= _rows) return;
    if ((uint16_t)x + w > _cols) w = _cols - x;
    if ((uint16_t)y + h > _rows) h = _rows - y;

    if ((dir == SCROLL_UP || dir == SCROLL_DOWN) && lines >= h) {
        if (!wrap) {
            for (uint8_t r = 0; r < h; r++)
                memset(_text_buffer[y+r]+x, (uint8_t)fill, w);
            return;
        }
        lines %= h;
    }
    if ((dir == SCROLL_LEFT || dir == SCROLL_RIGHT) && lines >= w) {
        if (!wrap) {
            for (uint8_t r = 0; r < h; r++)
                memset(_text_buffer[y+r]+x, (uint8_t)fill, w);
            return;
        }
        lines %= w;
    }
    if (lines == 0) return;

    char tmp[8];
    switch (dir) {
    case SCROLL_UP:
        if (wrap) {
            for (uint8_t c = 0; c < w; c++) {
                for (uint8_t i = 0; i < lines; i++) tmp[i] = _text_buffer[y+i][x+c];
                for (uint8_t r = 0; r < h-lines; r++) _text_buffer[y+r][x+c] = _text_buffer[y+r+lines][x+c];
                for (uint8_t i = 0; i < lines; i++) _text_buffer[y+h-lines+i][x+c] = tmp[i];
            }
        } else {
            for (uint8_t r = 0; r < h-lines; r++)
                memcpy(_text_buffer[y+r]+x, _text_buffer[y+r+lines]+x, w);
            for (uint8_t r = h-lines; r < h; r++)
                memset(_text_buffer[y+r]+x, (uint8_t)fill, w);
        }
        break;
    case SCROLL_DOWN:
        if (wrap) {
            for (uint8_t c = 0; c < w; c++) {
                for (uint8_t i = 0; i < lines; i++) tmp[i] = _text_buffer[y+h-lines+i][x+c];
                for (int16_t r = h-1; r >= (int16_t)lines; r--) _text_buffer[y+r][x+c] = _text_buffer[y+r-lines][x+c];
                for (uint8_t i = 0; i < lines; i++) _text_buffer[y+i][x+c] = tmp[i];
            }
        } else {
            for (int16_t r = h-1; r >= (int16_t)lines; r--)
                memcpy(_text_buffer[y+r]+x, _text_buffer[y+r-lines]+x, w);
            for (uint8_t r = 0; r < lines; r++)
                memset(_text_buffer[y+r]+x, (uint8_t)fill, w);
        }
        break;
    case SCROLL_LEFT:
        if (wrap) {
            for (uint8_t r = 0; r < h; r++) {
                for (uint8_t i = 0; i < lines; i++) tmp[i] = _text_buffer[y+r][x+i];
                memmove(_text_buffer[y+r]+x, _text_buffer[y+r]+x+lines, w-lines);
                for (uint8_t i = 0; i < lines; i++) _text_buffer[y+r][x+w-lines+i] = tmp[i];
            }
        } else {
            for (uint8_t r = 0; r < h; r++) {
                memmove(_text_buffer[y+r]+x, _text_buffer[y+r]+x+lines, w-lines);
                memset(_text_buffer[y+r]+x+w-lines, (uint8_t)fill, lines);
            }
        }
        break;
    case SCROLL_RIGHT:
        if (wrap) {
            for (uint8_t r = 0; r < h; r++) {
                for (uint8_t i = 0; i < lines; i++) tmp[i] = _text_buffer[y+r][x+w-lines+i];
                memmove(_text_buffer[y+r]+x+lines, _text_buffer[y+r]+x, w-lines);
                for (uint8_t i = 0; i < lines; i++) _text_buffer[y+r][x+i] = tmp[i];
            }
        } else {
            for (uint8_t r = 0; r < h; r++) {
                memmove(_text_buffer[y+r]+x+lines, _text_buffer[y+r]+x, w-lines);
                memset(_text_buffer[y+r]+x, (uint8_t)fill, lines);
            }
        }
        break;
    }
}

// ------------------------------------------------------------
// Screen slots
// ------------------------------------------------------------
bool RA4M1_VGA_Text::saveScreen(uint8_t slot) {
#if VGA_SCREEN_SLOTS == 0
    (void)slot; return false;
#else
    if (slot >= VGA_SCREEN_SLOTS) return false;
#if VGA_SCREEN_SLOTS >= 1
    if (slot == 0) { memcpy(_slot0, _text_buffer, sizeof(_text_buffer)); _slot0_valid = true; return true; }
#endif
#if VGA_SCREEN_SLOTS >= 2
    if (slot == 1) { memcpy(_slot1, _text_buffer, sizeof(_text_buffer)); _slot1_valid = true; return true; }
#endif
    return false;
#endif
}

void RA4M1_VGA_Text::loadScreen(uint8_t slot, LoadMode mode, LoadSpeed speed) {
#if VGA_SCREEN_SLOTS == 0
    (void)slot; (void)mode; (void)speed; return;
#else
    if (slot >= VGA_SCREEN_SLOTS) return;
    if (!isSlotValid(slot)) return;
    _pending_slot = slot; _pending_mode = mode; _pending_speed = speed; _load_row = 0;
#endif
}

bool RA4M1_VGA_Text::isSlotValid(uint8_t slot) {
#if VGA_SCREEN_SLOTS == 0
    (void)slot; return false;
#else
    if (slot >= VGA_SCREEN_SLOTS) return false;
#if VGA_SCREEN_SLOTS >= 1
    if (slot == 0) return _slot0_valid;
#endif
#if VGA_SCREEN_SLOTS >= 2
    if (slot == 1) return _slot1_valid;
#endif
    return false;
#endif
}

void RA4M1_VGA_Text::invalidateSlot(uint8_t slot) {
#if VGA_SCREEN_SLOTS == 0
    (void)slot; return;
#else
    if (slot >= VGA_SCREEN_SLOTS) return;
#if VGA_SCREEN_SLOTS >= 1
    if (slot == 0) { _slot0_valid = false; return; }
#endif
#if VGA_SCREEN_SLOTS >= 2
    if (slot == 1) { _slot1_valid = false; return; }
#endif
#endif
}

uint16_t RA4M1_VGA_Text::getSlotUsed() {
#if VGA_SCREEN_SLOTS == 0
    return 0;
#else
    uint16_t u = 0;
#if VGA_SCREEN_SLOTS >= 1
    if (_slot0_valid) u += sizeof(_slot0);
#endif
#if VGA_SCREEN_SLOTS >= 2
    if (_slot1_valid) u += sizeof(_slot1);
#endif
    return u;
#endif
}

// Apply one text row from the pending slot into _text_buffer.
void RA4M1_VGA_Text::_apply_load_row(uint8_t row) {
    if (row >= _rows) return;
#if VGA_SCREEN_SLOTS == 0
    (void)row; return;
#else
    const char *src = nullptr;
#if VGA_SCREEN_SLOTS >= 1
    if (_pending_slot == 0) src = _slot0[row];
#endif
#if VGA_SCREEN_SLOTS >= 2
    if (_pending_slot == 1) src = _slot1[row];
#endif
    if (!src) return;
    char *dst = _text_buffer[row];

    switch (_pending_mode) {
    case LOAD_REPLACE: {
        uint32_t *d = (uint32_t *)dst; const uint32_t *s = (const uint32_t *)src;
        for (uint8_t i = 0; i < 16; i++) d[i] = s[i];
        break;
    }
    case LOAD_XOR: {
        uint32_t *d = (uint32_t *)dst; const uint32_t *s = (const uint32_t *)src;
        for (uint8_t i = 0; i < 16; i++) d[i] ^= s[i];
        break;
    }
    case LOAD_OVERLAY: {
        uint32_t *d = (uint32_t *)dst; const uint32_t *s = (const uint32_t *)src;
        for (uint8_t i = 0; i < 16; i++) {
            uint32_t sv = s[i];
            if (sv == 0x20202020u || sv == 0u) continue;
            uint8_t c0 = (uint8_t)(sv), c1 = (uint8_t)(sv >> 8), c2 = (uint8_t)(sv >> 16), c3 = (uint8_t)(sv >> 24);
            uint32_t dv = d[i];
            uint8_t d0 = (uint8_t)(dv), d1 = (uint8_t)(dv >> 8), d2 = (uint8_t)(dv >> 16), d3 = (uint8_t)(dv >> 24);
            if (c0 > ' ') d0 = c0;
            if (c1 > ' ') d1 = c1;
            if (c2 > ' ') d2 = c2;
            if (c3 > ' ') d3 = c3;
            d[i] = (uint32_t)d0 | ((uint32_t)d1 << 8) | ((uint32_t)d2 << 16) | ((uint32_t)d3 << 24);
        }
        break;
    }
    case LOAD_SUBTRACT: {
        uint32_t *d = (uint32_t *)dst; const uint32_t *s = (const uint32_t *)src;
        for (uint8_t i = 0; i < 16; i++) {
            uint32_t sv = s[i];
            if (sv == 0x20202020u || sv == 0u) continue;
            uint8_t c0 = (uint8_t)(sv), c1 = (uint8_t)(sv >> 8), c2 = (uint8_t)(sv >> 16), c3 = (uint8_t)(sv >> 24);
            uint32_t dv = d[i];
            uint8_t d0 = (uint8_t)(dv), d1 = (uint8_t)(dv >> 8), d2 = (uint8_t)(dv >> 16), d3 = (uint8_t)(dv >> 24);
            if (c0 > ' ') d0 = ' ';
            if (c1 > ' ') d1 = ' ';
            if (c2 > ' ') d2 = ' ';
            if (c3 > ' ') d3 = ' ';
            d[i] = (uint32_t)d0 | ((uint32_t)d1 << 8) | ((uint32_t)d2 << 16) | ((uint32_t)d3 << 24);
        }
        break;
    }
    }
#endif
}

void RA4M1_VGA_Text::_apply_load_fast() {
#if VGA_SCREEN_SLOTS == 0
    return;
#else
    for (uint8_t r = 0; r < _rows; r++) _apply_load_row(r);
    _pending_slot = 0xFF; _load_row = 0;
#endif
}

// ------------------------------------------------------------
// Statistics
// ------------------------------------------------------------
uint16_t RA4M1_VGA_Text::getMemUsed()       { return sizeof(_text_buffer); }
uint16_t RA4M1_VGA_Text::getMemVideoUsed()  { return (uint16_t)_cols * _rows; }
uint16_t RA4M1_VGA_Text::getMemVideoAlloc() { return (uint16_t)sizeof(_text_buffer); }
uint16_t RA4M1_VGA_Text::getMemDataUsed()   {
    return (uint16_t)(sizeof(_cp866_font_t) + (_user_font_t ? 2048 : 0)
                      + sizeof(_buf_a) + sizeof(_buf_b) + 200);
}
uint16_t RA4M1_VGA_Text::getMemTotal() {
    return getMemUsed() + getMemDataUsed() + getSlotUsed();
}

uint8_t RA4M1_VGA_Text::getCpuLoad()     { return _cpu_load; }
uint8_t RA4M1_VGA_Text::getCpuGen()      { return _cpu_gen; }
uint8_t RA4M1_VGA_Text::getCpuCallback() { return _cpu_cb; }
uint8_t RA4M1_VGA_Text::getCpuStatus()   { return _cpu_status; }
uint8_t RA4M1_VGA_Text::getCpuFree()     { return _cpu_free; }
uint8_t RA4M1_VGA_Text::getCpuPeakLine() { return _cpu_peak; }

uint8_t RA4M1_VGA_Text::getCols() { return _cols; }
uint8_t RA4M1_VGA_Text::getRows() { return _rows; }

const char *RA4M1_VGA_Text::getModeName() { return (_mode == TEXT_64x35) ? "64x35" : "64x50"; }
const char *RA4M1_VGA_Text::getVersion()  { return FW_VERSION; }

void RA4M1_VGA_Text::setUserCallback(void (*cb)())      { _user_callback = cb; }
void RA4M1_VGA_Text::setUserCallbackPre(void (*cb)())   { _user_callback_pre = cb; }

uint32_t RA4M1_VGA_Text::millis()     { return (DWT->CYCCNT - _start_cycles) / 48000u; }
uint32_t RA4M1_VGA_Text::frameCount() { return _frame_count; }

// ------------------------------------------------------------
// printf
// ------------------------------------------------------------
void RA4M1_VGA_Text::_print_num(int32_t v, uint8_t width, bool zero_pad,
                                bool is_signed, uint8_t base, bool upper) {
    char buf[12]; uint8_t n = 0; uint32_t uv; bool neg = false;
    if (is_signed && v < 0) { neg = true; uv = (uint32_t)(-(int64_t)v); } else uv = (uint32_t)v;
    if (uv == 0) { buf[n++] = '0'; }
    else {
        while (uv > 0 && n < 11) {
            uint8_t d = uv % base;
            buf[n++] = (d < 10) ? ('0' + d) : ((upper ? 'A' : 'a') + d - 10);
            uv /= base;
        }
    }
    if (width > 20) width = 20;
    uint8_t total = n + (neg ? 1 : 0);
    if (zero_pad) {
        if (neg) putChar('-');
        while (total < width) { putChar('0'); total++; }
    } else {
        while (total < width) { putChar(' '); total++; }
        if (neg) putChar('-');
    }
    while (n > 0) putChar(buf[--n]);
}

void RA4M1_VGA_Text::_vprintf(const char *fmt, va_list ap) {
    while (*fmt) {
        if (*fmt != '%') { putChar(*fmt++); continue; }
        fmt++;
        if (*fmt == '%') { putChar('%'); fmt++; continue; }

        bool zero_pad = false; if (*fmt == '0') { zero_pad = true; fmt++; }
        bool left_align = false; if (*fmt == '-') { left_align = true; fmt++; (void)left_align; }

        uint8_t width = 0;
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }

        bool is_long = false; if (*fmt == 'l') { is_long = true; fmt++; }

        char spec = *fmt++;
        switch (spec) {
        case 'd': case 'i': { int32_t v = is_long ? va_arg(ap, long) : va_arg(ap, int);
                              _print_num(v, width, zero_pad, true, 10, false); break; }
        case 'u': { uint32_t v = is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
                    _print_num((int32_t)v, width, zero_pad, false, 10, false); break; }
        case 'x': { uint32_t v = is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
                    _print_num((int32_t)v, width, zero_pad, false, 16, false); break; }
        case 'X': { uint32_t v = is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
                    _print_num((int32_t)v, width, zero_pad, false, 16, true); break; }
        case 'b': { uint32_t v = va_arg(ap, unsigned int);
                    _print_num((int32_t)v, width, zero_pad, false, 2, false); break; }
        case 's': { const char *s = va_arg(ap, const char *);
                    if (!s) s = "(null)"; print(s); break; }
        case 'c': { char c = (char)va_arg(ap, int); putChar(c); break; }
        case 'p': { uint32_t v = (uint32_t)(uintptr_t)va_arg(ap, void *);
                    putChar('0'); putChar('x');
                    _print_num((int32_t)v, 8, true, false, 16, false); break; }
        case 0: break;
        default: putChar('%'); putChar(spec); break;
        }
    }
}

void RA4M1_VGA_Text::printf(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); _vprintf(fmt, ap); va_end(ap);
}

void RA4M1_VGA_Text::printfAt(uint8_t x, uint8_t y, const char *fmt, ...) {
    if (x >= _cols || y >= _rows) return;
    uint8_t sc = _cursor_col, sr = _cursor_row;
    _cursor_col = x; _cursor_row = y;
    va_list ap; va_start(ap, fmt); _vprintf(fmt, ap); va_end(ap);
    _cursor_col = sc; _cursor_row = sr;
}

// ------------------------------------------------------------
// Graphics (cell-based)
// ------------------------------------------------------------
void RA4M1_VGA_Text::drawBox(uint8_t x, uint8_t y, uint8_t w, uint8_t h, BoxStyle style) {
    if (w < 2 || h < 2) return;
    if (x >= _cols || y >= _rows) return;
    if ((uint16_t)x + w > _cols) w = _cols - x;
    if ((uint16_t)y + h > _rows) h = _rows - y;
    if (w < 2 || h < 2) return;

    uint8_t tl, tr, bl, br, hz, vt;
    switch (style) {
    case BOX_DOUBLE: tl = 0xC9; tr = 0xBB; bl = 0xC8; br = 0xBC; hz = 0xCD; vt = 0xBA; break;
    case BOX_ASCII:  tl = '+'; tr = '+'; bl = '+'; br = '+'; hz = '-'; vt = '|'; break;
    default:         tl = 0xDA; tr = 0xBF; bl = 0xC0; br = 0xD9; hz = 0xC4; vt = 0xB3; break;
    }
    uint8_t x1 = x + w - 1, y1 = y + h - 1;
    setChar(x, y, tl); setChar(x1, y, tr); setChar(x, y1, bl); setChar(x1, y1, br);
    for (uint8_t i = x+1; i < x1; i++) { setChar(i, y, hz); setChar(i, y1, hz); }
    for (uint8_t i = y+1; i < y1; i++) { setChar(x, i, vt); setChar(x1, i, vt); }
}

void RA4M1_VGA_Text::drawHLine(uint8_t x, uint8_t y, uint8_t len, char ch) {
    if (y >= _rows || x >= _cols) return;
    if ((uint16_t)x + len > _cols) len = _cols - x;
    if (len == 0) return;
    for (uint8_t i = 0; i < len; i++) _text_buffer[y][x+i] = ch;
}

void RA4M1_VGA_Text::drawVLine(uint8_t x, uint8_t y, uint8_t len, char ch) {
    if (x >= _cols || y >= _rows) return;
    if ((uint16_t)y + len > _rows) len = _rows - y;
    if (len == 0) return;
    for (uint8_t i = 0; i < len; i++) _text_buffer[y+i][x] = ch;
}

void RA4M1_VGA_Text::fillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, char ch) {
    if (!w || !h || x >= _cols || y >= _rows) return;
    if ((uint16_t)x + w > _cols) w = _cols - x;
    if ((uint16_t)y + h > _rows) h = _rows - y;
    if (!w || !h) return;
    for (uint8_t py = 0; py < h; py++) memset(&_text_buffer[y+py][x], (uint8_t)ch, w);
}

void RA4M1_VGA_Text::clearRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h) {
    fillRect(x, y, w, h, ' ');
}

void RA4M1_VGA_Text::drawSprite(uint8_t x, uint8_t y, uint8_t w_cells, uint8_t h_cells,
                                const char *data, SpriteMode mode) {
    if (!w_cells || !h_cells || x >= _cols || y >= _rows) return;
    uint8_t wu = w_cells, hu = h_cells;
    if ((uint16_t)x + wu > _cols) wu = _cols - x;
    if ((uint16_t)y + hu > _rows) hu = _rows - y;
    if (!wu || !hu) return;

    for (uint8_t r = 0; r < hu; r++) {
        char *dr = _text_buffer[y+r] + x;
        const uint8_t *sr = (const uint8_t *)data + (uint16_t)r * w_cells;
        switch (mode) {
        case SPR_REPLACE:
            for (uint8_t c = 0; c < wu; c++) dr[c] = (char)pgm_read_byte(sr+c);
            break;
        case SPR_OVERLAY:
            for (uint8_t c = 0; c < wu; c++) {
                uint8_t ch = pgm_read_byte(sr+c);
                if (ch > ' ') dr[c] = (char)ch;
            }
            break;
        case SPR_SUBTRACT:
            for (uint8_t c = 0; c < wu; c++) {
                uint8_t ch = pgm_read_byte(sr+c);
                if (ch > ' ') dr[c] = ' ';
            }
            break;
        case SPR_XOR:
            for (uint8_t c = 0; c < wu; c++) {
                uint8_t ch = pgm_read_byte(sr+c);
                if (ch > ' ') dr[c] ^= (char)ch;
            }
            break;
        }
    }
}

// ------------------------------------------------------------
// Line generation
// ------------------------------------------------------------
void RA4M1_VGA_Text::_generate_text_line(uint32_t *dst, uint16_t scan_line) {
    uint8_t tr = scan_line >> 3, gr = scan_line & 7;
    if (tr >= _rows) {
        for (uint8_t i = 0; i < WORDS_PER_LINE; i++) dst[i] = 0;
        return;
    }
    _generate_text_line_64(dst, tr, gr);
    if (_cursor_type == CURSOR_UNDERLINE && _cursor_visible &&
        tr == _cursor_row && (scan_line & 7) >= (_char_height - 2)) {
        uint8_t word = _cursor_col >> 2, shift = (_cursor_col & 3) * 8;
        dst[word] |= (0xFFu << shift);
    }
}

void RA4M1_VGA_Text::_generate_text_line_64(uint32_t *dst, uint8_t text_row, uint8_t glyph_row) {
    const uint32_t *t4 = (const uint32_t *)_text_buffer[text_row];
    const uint8_t *font = _active_font + glyph_row * 256;
    for (uint8_t i = 0; i < WORDS_TEXT; i++) {
        uint32_t ch4 = t4[i];
        uint8_t g0 = font[(uint8_t)(ch4)],        g1 = font[(uint8_t)(ch4 >> 8)],
                g2 = font[(uint8_t)(ch4 >> 16)],  g3 = font[(uint8_t)(ch4 >> 24)];
        uint32_t w = (uint32_t)g0 | ((uint32_t)g1 << 8) | ((uint32_t)g2 << 16) | ((uint32_t)g3 << 24);
        if (_inverse) w ^= 0xFFFFFFFFu;
        dst[i] = w;
    }
    for (uint8_t i = WORDS_TEXT; i < WORDS_PER_LINE; i++) dst[i] = 0;
}

void RA4M1_VGA_Text::_generate_separator_line(uint32_t *dst) {
    for (uint8_t i = 0; i < WORDS_TEXT; i++) dst[i] = 0xFFFFFFFFu;
    for (uint8_t i = WORDS_TEXT; i < WORDS_PER_LINE; i++) dst[i] = 0;
}

void RA4M1_VGA_Text::_generate_blank_line(uint32_t *dst) {
    for (uint8_t i = 0; i < WORDS_PER_LINE; i++) dst[i] = 0;
}

void RA4M1_VGA_Text::_generate_status_line(uint32_t *dst, uint8_t status_row) {
    for (uint8_t i = 0; i < WORDS_PER_LINE; i++) dst[i] = 0;
    uint8_t tl = status_row >> 3, gr = status_row & 7;
    if (tl >= 4) return;
    const char *text = _cached_status[tl];
    const uint8_t *font = _active_font + gr * 256;
    for (uint8_t col = 0; col < 64 && text[col] != 0; col++) {
        uint8_t gb = font[(uint8_t)text[col]];
        dst[col >> 2] |= ((uint32_t)gb) << ((col & 3) * 8);
    }
    // Status bar is system UI: never inverted, stays readable.
}

// ------------------------------------------------------------
// Inline timing / DMA helpers
// ------------------------------------------------------------
inline void RA4M1_VGA_Text::_waitAbs(uint32_t target) {
    uint32_t cnt;
    __asm volatile("1: ldr %0, [%1]\n subs %0, %0, %2\n bmi 1b"
                   : "=&r" (cnt) : "r" (&DWT->CYCCNT), "r" (target) : "cc");
}

inline uint32_t RA4M1_VGA_Text::_waitGptWrap() {
    uint32_t prev = R_GPT7->GTCNT, cur, t0 = DWT->CYCCNT;
    while (true) {
        cur = R_GPT7->GTCNT;
        if (cur < prev) break;
        prev = cur;
        if ((DWT->CYCCNT - t0) > US_TO_TICKS(100000)) break;
    }
    return DWT->CYCCNT - cur;
}

inline void RA4M1_VGA_Text::_dmac_arm_line(const uint32_t *src, uint16_t count) {
    R_DMAC0->DMCNT = 0;
    R_DMAC0->DMSTS = 0x01; R_DMAC0->DMSTS = 0x00;   // Clear TE flag
    R_DMAC0->DMSAR = (uint32_t)src;
    R_DMAC0->DMCRA = count;
    ICU_DELSR(0)   = EVT_SPI1_TXI;                   // Link event
    R_DMAC0->DMCNT = 1;
}

inline void RA4M1_VGA_Text::_dmac1_arm_start(const uint32_t *first_word) {
    R_DMAC1->DMCNT = 0;
    R_DMAC1->DMSTS = 0x01; R_DMAC1->DMSTS = 0x00;
    R_DMAC1->DMSAR = (uint32_t)first_word;
    R_DMAC1->DMCRA = 1;
    ICU_DELSR(1)   = EVT_GPT7_CCMPA;                 // Link GPT7 CCMPA
    R_DMAC1->DMCNT = 1;
}

inline void RA4M1_VGA_Text::_set_start_compare(int16_t beg) {
    R_GPT7->GTWP = 0xA500; R_GPT7->GTCCR[0] = (uint32_t)beg;   // GTCCRA
    R_GPT7->GTWP = 0xA500; R_GPT7->GTCCR[2] = (uint32_t)beg;   // buffered copy
}

// ------------------------------------------------------------
// Main video loop
// ------------------------------------------------------------
void RA4M1_VGA_Text::_video_loop() {
    const uint32_t period = _g_period;
    const uint32_t frame_total = period * V_TOTAL;
    _start_cycles = DWT->CYCCNT;
#if ENABLE_BUTTONS
    uint16_t hold_up = 0, hold_dn = 0;
#endif

    while (true) {
        uint32_t cyc_gen = 0, cyc_cb = 0, cyc_status = 0, cyc_poll = 0, peak_work = 0;

        for (uint16_t line = 0; line < V_TOTAL; line++) {
            if (line == 0) {
                _g_t_line = _waitGptWrap();
            } else {
                _g_t_line += period;
                while ((int32_t)(DWT->CYCCNT - _g_t_line) >= (int32_t)period)
                    _g_t_line += period;
            }
            _waitAbs(_g_t_line);
            const uint32_t lw_start = DWT->CYCCNT;

            if (line == 0)            _vsync_low();
            if (line == V_SYNC_LINES) _vsync_high();

#if VGA_SCREEN_SLOTS > 0
            if ((line == 2 || line == 3) && _pending_slot != 0xFF) {
                uint32_t ts = DWT->CYCCNT;
                uint8_t rows = (_pending_speed == LOAD_FAST)
                    ? ((_pending_mode == LOAD_REPLACE || _pending_mode == LOAD_XOR) ? 7 : 4)
                    : 2;
                for (uint8_t i = 0; i < rows && _load_row < _rows; i++) {
                    _apply_load_row(_load_row); _load_row++;
                }
                if (_load_row >= _rows) { _pending_slot = 0xFF; _load_row = 0; }
                cyc_status += DWT->CYCCNT - ts;
            }
#endif

            if (line == 4 && _user_callback_pre) {
                uint32_t t0 = DWT->CYCCNT;
                _user_callback_pre();
                cyc_cb += DWT->CYCCNT - t0;
            }

            if (line == 5) {
                uint32_t t0 = DWT->CYCCNT;
                if (_frame_count % 120 == 0) { _build_status_line0(_cached_status[0]); _cpu_peak = 0; }
                if (_frame_count % 120 == 1) _build_status_line1(_cached_status[1]);
                if (_frame_count % 120 == 2) _build_status_line2(_cached_status[2]);
                if (_frame_count % 120 == 3) _build_status_line3(_cached_status[3]);
                cyc_status += DWT->CYCCNT - t0;
                if (_user_callback) {
                    t0 = DWT->CYCCNT;
                    _user_callback();
                    cyc_cb += DWT->CYCCNT - t0;
                }
            }

            if (line == 1) {
                if (++_cursor_blink_counter >= 30) {
                    _cursor_blink_counter = 0;
                    _cursor_visible = !_cursor_visible;
                }
                uint32_t t0 = DWT->CYCCNT;
                _generate_text_line(_cur_buf, 0);
                cyc_gen += DWT->CYCCNT - t0;
            }

            if (line >= ACTIVE_START && line < ACTIVE_END) {
                const uint16_t scan_line = line - ACTIVE_START;

                // Arm DMA for the current line. Word 0 goes via DMAC1
                // on the GPT7 compare event, words 1..16 via DMAC0.
                _dmac_arm_line(&_cur_buf[1], WORDS_PER_LINE - 1);
                _dmac1_arm_start(&_cur_buf[0]);

                // Wait for the line-start moment.
                _waitAbs(_g_t_line + (uint32_t)_g_active_beg);

                // While DMA transmits, build the next line in the other buffer.
                if (scan_line + 1 < V_VISIBLE) {
                    uint16_t ns = scan_line + 1;
                    uint32_t t0 = DWT->CYCCNT;
                    if (ns < _text_lines)                              _generate_text_line(_nxt_buf, ns);
                    else if (ns >= _sep_top && ns < _sep_bottom)       _generate_separator_line(_nxt_buf);
                    else if (ns >= _status_top && ns < _status_bottom) _generate_status_line(_nxt_buf, ns - _status_top);
                    else                                               _generate_blank_line(_nxt_buf);
                    cyc_gen += DWT->CYCCNT - t0;
                }

                uint32_t *t = _cur_buf; _cur_buf = _nxt_buf; _nxt_buf = t;
            }

            if (line == POLL_LINE) {
#if ENABLE_BUTTONS
                uint32_t t0 = DWT->CYCCNT;
                bool up = (R_PORT1->PIDR & BTN_UP_MASK) == 0;
                bool dn = (R_PORT1->PIDR & BTN_DN_MASK) == 0;
                if (up && !dn) {
                    if (++hold_up == 3 || (hold_up > 30 && hold_up % 6 == 0)) {
                        if (_g_active_beg < BEG_MAX) {
                            _g_active_beg++;
                            _set_start_compare(_g_active_beg);
                            _build_status_line0(_cached_status[0]);
                        }
                    }
                } else hold_up = 0;
                if (dn && !up) {
                    if (++hold_dn == 3 || (hold_dn > 30 && hold_dn % 6 == 0)) {
                        if (_g_active_beg > BEG_MIN) {
                            _g_active_beg--;
                            _set_start_compare(_g_active_beg);
                            _build_status_line0(_cached_status[0]);
                        }
                    }
                } else hold_dn = 0;
                cyc_poll += DWT->CYCCNT - t0;
#endif
            }

            uint32_t lw = DWT->CYCCNT - lw_start;
            if (lw > peak_work) peak_work = lw;
        }

        _frame_count++;

        // CPU load percentages over the whole frame.
        uint32_t v;
        v = (cyc_gen * 100u) / frame_total;    if (v > 99u) v = 99u; _cpu_gen = (uint8_t)v;
        v = (cyc_cb * 100u) / frame_total;     if (v > 99u) v = 99u; _cpu_cb = (uint8_t)v;
        v = (cyc_status * 100u) / frame_total; if (v > 99u) v = 99u; _cpu_status = (uint8_t)v;
        v = (cyc_poll * 100u) / frame_total;   if (v > 99u) v = 99u; _cpu_poll = (uint8_t)v;

        uint16_t sum = (uint16_t)_cpu_gen + _cpu_cb + _cpu_status + _cpu_poll;
        _cpu_load = (sum > 99u) ? 99u : (uint8_t)sum;
        _cpu_free = (sum > 99u) ? 0   : (uint8_t)(99u - sum);

        uint32_t pk = (peak_work * 100u) / period;
        if (pk > 255u) pk = 255u;
        if (pk > _cpu_peak) _cpu_peak = (uint8_t)pk;
    }
}

void RA4M1_VGA_Text::run() { _video_loop(); }

extern "C" void vga_text_run() { if (_vga_instance) _vga_instance->run(); }