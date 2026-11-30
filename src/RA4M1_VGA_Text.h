// ============================================================
// RA4M1_VGA_Text.h - v1.0.0 (monochrome release)
// Text-mode VGA for Arduino Uno R4 Minima (Renesas RA4M1)
//
// v1.0.0:
//   - Monochrome release. Row-color API removed
//     (kept as groundwork for a future version).
//   - TEXT_64x50 is the default and reference mode.
//   - TEXT_64x35 retained for compatibility, not reference.
//   - Geometry fixed for 64x50:
//       text 0..399, separator 400..407,
//       reserve 408..447 (5 rows, reserved),
//       status 448..479.
// ============================================================
#ifndef RA4M1_VGA_TEXT_H
#define RA4M1_VGA_TEXT_H

#include <Arduino.h>
#include <FspTimer.h>
#include <stdarg.h>
#include "bsp_api.h"

#define FW_VERSION          "1.0.0"

#define VGA_MAX_COLS        64
#define VGA_MAX_ROWS        50

// 16 words = 512 px active picture (64 chars * 8 px).
// 17th word = 0 (padding): MOSI = 0 in the porch, keeps the edge clean.
#ifndef VGA_WORDS_TEXT
#define VGA_WORDS_TEXT      16
#endif
#ifndef VGA_WORDS_PER_LINE
#define VGA_WORDS_PER_LINE  17
#endif

#ifndef VGA_SCREEN_SLOTS
#define VGA_SCREEN_SLOTS         2
#endif
#ifndef VGA_SLOT_ROWS_PER_FRAME
#define VGA_SLOT_ROWS_PER_FRAME  4
#endif
#ifndef VGA_SLOT_ROWS_PER_FRAME_FAST
#define VGA_SLOT_ROWS_PER_FRAME_FAST 13
#endif

class RA4M1_VGA_Text {
public:
    enum Mode       { TEXT_64x35, TEXT_64x50 };
    enum CursorType { CURSOR_NONE, CURSOR_UNDERLINE };
    enum BoxStyle   { BOX_SINGLE, BOX_DOUBLE, BOX_ASCII };
    enum LoadMode   { LOAD_REPLACE, LOAD_OVERLAY, LOAD_SUBTRACT, LOAD_XOR };
    enum LoadSpeed  { LOAD_FAST, LOAD_SMOOTH };
    enum SpriteMode { SPR_REPLACE, SPR_OVERLAY, SPR_SUBTRACT, SPR_XOR };
    enum ScrollDir  { SCROLL_UP, SCROLL_DOWN, SCROLL_LEFT, SCROLL_RIGHT };
    enum FontMode   { FONT_DEFAULT, FONT_USER };

    // begin() default is TEXT_64x50 (reference mode).
    bool begin(Mode mode = TEXT_64x50);
    void run();

    // ---- Text ----
    void clear();
    void fillScreen(char c);
    void setCursor(uint8_t col, uint8_t row);
    void getCursor(uint8_t &col, uint8_t &row);
    void setCursorType(CursorType type);
    void putChar(char c);
    void print(const char *str);
    void println(const char *str);
    void printAt(uint8_t x, uint8_t y, const char *str);
    void printf(const char *fmt, ...);
    void printfAt(uint8_t x, uint8_t y, const char *fmt, ...);
    char *getLine(uint8_t row);
    char *getTextBufferPtr();
    void setChar(uint8_t col, uint8_t row, char c);
    char getChar(uint8_t col, uint8_t row);

    // ---- Graphics (cell-based) ----
    void drawBox(uint8_t x, uint8_t y, uint8_t w, uint8_t h, BoxStyle style = BOX_SINGLE);
    void drawHLine(uint8_t x, uint8_t y, uint8_t len, char ch = (char)0xC4);
    void drawVLine(uint8_t x, uint8_t y, uint8_t len, char ch = (char)0xB3);
    void fillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, char ch);
    void clearRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
    void drawSprite(uint8_t x, uint8_t y, uint8_t w_cells, uint8_t h_cells,
                    const char *data, SpriteMode mode = SPR_OVERLAY);

    // ---- Scroll ----
    void scrollRegion(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                      ScrollDir dir, uint8_t lines = 1,
                      char fill = ' ', bool wrap = false);
    void scrollUp(uint8_t lines = 1);
    void scrollDown(uint8_t lines = 1);

    // ---- Fonts ----
    bool           setUserFont(const uint8_t *user_font);
    void           setFontMode(FontMode mode);
    FontMode       getFontMode();
    bool           hasUserFont();
    const uint8_t *getDefaultFont();

    // ---- Inverse / UTF-8 ----
    void setInverse(bool inverse);
    bool getInverse();
    void setUtf8(bool enable);
    bool getUtf8();

    // ---- Screen slots ----
    bool      saveScreen(uint8_t slot);
    void      loadScreen(uint8_t slot, LoadMode mode, LoadSpeed speed = LOAD_SMOOTH);
    bool      isSlotValid(uint8_t slot);
    void      invalidateSlot(uint8_t slot);
    uint16_t  getSlotUsed();

    // ---- Dimensions ----
    uint8_t getCols();
    uint8_t getRows();

    // ---- Statistics ----
    uint16_t getMemUsed();
    uint16_t getMemVideoUsed();
    uint16_t getMemVideoAlloc();
    uint16_t getMemDataUsed();
    uint16_t getMemTotal();
    uint8_t  getCpuLoad();
    uint8_t  getCpuGen();
    uint8_t  getCpuCallback();
    uint8_t  getCpuStatus();
    uint8_t  getCpuFree();
    uint8_t  getCpuPeakLine();
    const char *getModeName();
    const char *getVersion();

    // ---- Callbacks and timing ----
    void     setUserCallback(void (*callback)());
    void     setUserCallbackPre(void (*callback)());
    uint32_t millis();
    uint32_t frameCount();

private:
    Mode    _mode;
    uint8_t _cols, _rows, _char_height;
    uint16_t _text_lines, _sep_top, _sep_bottom, _status_top, _status_bottom;

    char _text_buffer[VGA_MAX_ROWS][VGA_MAX_COLS] __attribute__((aligned(4)));

#if VGA_SCREEN_SLOTS >= 1
    char _slot0[VGA_MAX_ROWS][VGA_MAX_COLS] __attribute__((aligned(4)));
    bool _slot0_valid;
#endif
#if VGA_SCREEN_SLOTS >= 2
    char _slot1[VGA_MAX_ROWS][VGA_MAX_COLS] __attribute__((aligned(4)));
    bool _slot1_valid;
#endif

    uint8_t   _pending_slot;
    LoadMode  _pending_mode;
    LoadSpeed _pending_speed;
    uint8_t   _load_row;

    uint8_t    _cursor_col, _cursor_row;
    CursorType _cursor_type;
    bool       _cursor_visible;
    uint8_t    _cursor_blink_counter;

    bool _inverse;

    bool     _utf8_mode;
    uint8_t  _utf8_need;
    uint16_t _utf8_acc;

    FontMode       _font_mode;
    const uint8_t *_user_font_ptr;
    uint8_t        _cp866_font_t[8 * 256];
    uint8_t       *_user_font_t;
    uint8_t       *_active_font;

    uint32_t _frame_cycles;
    uint8_t  _cpu_load, _cpu_gen, _cpu_cb, _cpu_status;
    uint8_t  _cpu_poll, _cpu_free, _cpu_peak;

    uint32_t  _buf_a[VGA_WORDS_PER_LINE], _buf_b[VGA_WORDS_PER_LINE];
    uint32_t *_cur_buf, *_nxt_buf;

    uint32_t _g_period, _g_t_line;
    int16_t  _g_active_beg;

    FspTimer _hsync_timer;

    void (*_user_callback)();
    void (*_user_callback_pre)();

    uint32_t _start_cycles, _frame_count;

    bool _setup_hardware();
    void _setup_gpio();
    bool _setup_spi();
    bool _check_delsr();
    void _setup_dmac();
    bool _setup_gpt7();
    void _load_font();
    void _load_font_from(const uint8_t *src, uint8_t *dst);
    void _apply_mode_config(Mode mode);
    void _video_loop();
    void _generate_text_line(uint32_t *dst, uint16_t scan_line);
    void _generate_text_line_64(uint32_t *dst, uint8_t text_row, uint8_t glyph_row);
    void _generate_separator_line(uint32_t *dst);
    void _generate_status_line(uint32_t *dst, uint8_t status_row);
    void _generate_blank_line(uint32_t *dst);
    void _newline();
    void _build_status_line0(char *buf);
    void _build_status_line1(char *buf);
    void _build_status_line2(char *buf);
    void _build_status_line3(char *buf);
    void _refresh_status();
    void _print_num(int32_t v, uint8_t width, bool zero_pad,
                    bool is_signed, uint8_t base, bool upper);
    void _vprintf(const char *fmt, va_list ap);
    void _apply_load_row(uint8_t row);
    void _apply_load_fast();
    void _putCp866(uint8_t c);
    static uint8_t _utf8_to_cp866(uint16_t cp);

    inline void _vsync_high() { R_PORT3->POSR = (1u << 4); }
    inline void _vsync_low()  { R_PORT3->PORR = (1u << 4); }
    inline void _waitAbs(uint32_t target);
    inline uint32_t _waitGptWrap();
    inline void _dmac_arm_line(const uint32_t *src, uint16_t count);
    inline void _dmac1_arm_start(const uint32_t *first_word);
    inline void _set_start_compare(int16_t beg);
};

#endif