// ============================================================
// RA4M1_VGA_Text — API Info Demo v1.3
// Covers API not shown elsewhere: memory/CPU stats, getters,
// scrollUp/scrollDown, BOX_ASCII, println/putChar, slot invalidate.
//
// v1.3: no printfAt in per-frame logic.
//   Measured on hardware: printfAt ~31 us (PK ~99), scroll 20x8 ~34 us.
//   Stacking them gave PK 166.
//   Now: all labels and constant values drawn once in setup();
//        per-frame only CPU digits via direct buffer writes;
//        scroll window 12x6, no text output on that line.
// Expected PK: close to bare-core baseline (~90).
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE   RA4M1_VGA_Text::TEXT_64x50

#define SW_X        3
#define SW_Y        15
#define SW_W        12
#define SW_H        6
#define TRAVEL      8

RA4M1_VGA_Text vga;

static uint8_t _blk = 0;
static uint8_t _steps = 0;
static bool    _dir_up = true;
static uint8_t _fill_idx = 0;

static const char _fills[3] = { (char)0xB0, (char)0xB1, (char)0xB2 };

// ------------------------------------------------------------
// Direct digit writers: no printf, no putChar, just buffer stores
// ------------------------------------------------------------
static void wr2(uint8_t x, uint8_t y, uint8_t v) {
    char *l = vga.getLine(y);
    if (!l) return;
    if (v > 99) v = 99;
    l[x]     = '0' + (v / 10);
    l[x + 1] = '0' + (v % 10);
}

static void wr3(uint8_t x, uint8_t y, uint16_t v) {
    char *l = vga.getLine(y);
    if (!l) return;
    if (v > 999) v = 999;
    l[x]     = '0' + (v / 100);
    l[x + 1] = '0' + ((v / 10) % 10);
    l[x + 2] = '0' + (v % 10);
}

static void wr5(uint8_t x, uint8_t y, uint16_t v) {
    char *l = vga.getLine(y);
    if (!l) return;
    l[x + 4] = '0' + (v % 10); v /= 10;
    l[x + 3] = '0' + (v % 10); v /= 10;
    l[x + 2] = '0' + (v % 10); v /= 10;
    l[x + 1] = '0' + (v % 10); v /= 10;
    l[x]     = '0' + (v % 10);
}

// ------------------------------------------------------------
// Static layout - drawn once in setup()
// ------------------------------------------------------------
static void draw_layout() {
    vga.printAt(0, 0, "API INFO v1.3");
    vga.drawHLine(0, 1, 64, (char)0xC4);

    vga.printAt(0, 2, "MEMORY (bytes):");
    vga.printAt(0, 3, " Used");
    vga.printAt(0, 4, " Vid ");
    vga.printAt(0, 5, " Alloc");
    vga.printAt(0, 6, " Data");
    vga.printAt(0, 7, " Slot");
    vga.printAt(0, 8, " TOTAL");

    vga.printAt(0, 9,  "CPU (% of frame):");
    vga.printAt(0, 10, " L00 G00");
    vga.printAt(0, 11, " C00 S00");
    vga.printAt(0, 12, " Free00 PK000");

    vga.printAt(0, 13, "SCROLL:");
    vga.drawBox(SW_X - 1, SW_Y - 1, SW_W + 2, SW_H + 2,
                RA4M1_VGA_Text::BOX_ASCII);

    vga.printAt(34, 13, "STATE:");
    vga.printAt(34, 19, "SLOTS:");
    vga.printAt(34, 23, "dir:UP");

    vga.drawHLine(0, 26, 64, (char)0xC4);
    vga.printAt(0, 27, "println / putChar / getChar:");
}

// Constant values: memory map does not change during run()
static void draw_constants() {
    wr5(6, 3, vga.getMemUsed());
    wr5(6, 4, vga.getMemVideoUsed());
    wr5(6, 5, vga.getMemVideoAlloc());
    wr5(6, 6, vga.getMemDataUsed());
    wr5(6, 7, vga.getSlotUsed());
    wr5(6, 8, vga.getMemTotal());

    vga.printfAt(34, 14, "%dx%d %s",
                 vga.getCols(), vga.getRows(), vga.getModeName());
    vga.printfAt(34, 15, "Inv%u Utf8%u",
                 vga.getInverse(), vga.getUtf8());
    vga.printfAt(34, 16, "Font%s UF%u",
                 vga.getFontMode() == RA4M1_VGA_Text::FONT_USER ? "USR" : "DEF",
                 vga.hasUserFont());
    vga.printfAt(34, 17, "FW %s", vga.getVersion());
}

static void fill_scroll_window() {
    for (uint8_t r = 0; r < SW_H; r++) {
        char *line = vga.getLine(SW_Y + r);
        if (!line) continue;
        for (uint8_t c = 0; c < SW_W; c++)
            line[SW_X + c] = 'A' + ((r + c) % 26);
    }
}

// ------------------------------------------------------------
// putChar / println / getChar / getCursor - setup only
// ------------------------------------------------------------
static void print_demo() {
    vga.setCursor(0, 29);
    const char *s = "putChar: ";
    while (*s) vga.putChar(*s++);
    for (char c = '0'; c <= '9'; c++) vga.putChar(c);

    vga.setCursor(0, 31);
    vga.println("println line 1");
    vga.setCursor(0, 32);
    vga.println("println line 2");

    char c0 = vga.getChar(9, 29);
    vga.printfAt(0, 34, "getChar(9,29)='%c' 0x%02X", c0, (uint8_t)c0);

    uint8_t cx, cy;
    vga.getCursor(cx, cy);
    vga.printfAt(0, 35, "getCursor=%d,%d", cx, cy);

    // Cyrillic glyph check: Û/û patched, ¨/¸ -> Å/å by design
    vga.setUtf8(true);
    vga.printAt(0, 37, "Û û Ú ú Ý ý Þ þ ¨ ¸");
    vga.printAt(0, 38, "À Á Â Ã Ä à á â ã ä 0 1 2 3 4 5 6 7 8 9");
    vga.setUtf8(false);
}

static void slot_demo() {
    vga.saveScreen(0);
    uint8_t ok = vga.isSlotValid(0) ? 1 : 0;
    vga.invalidateSlot(0);
    uint8_t inv = vga.isSlotValid(0) ? 1 : 0;
    vga.printfAt(34, 20, "valid=%u inv=%u", ok, inv);
    vga.printfAt(34, 21, "used=%u", vga.getSlotUsed());
}

// ------------------------------------------------------------
// line 4: scroll only, direction marker = 2 direct stores
// ------------------------------------------------------------
void user_logic_pre() {
    if ((vga.frameCount() % 8) != 3) return;

    char f = _fills[_fill_idx];
    _fill_idx = (_fill_idx + 1) % 3;

    if (_dir_up) {
        vga.scrollRegion(SW_X, SW_Y, SW_W, SW_H,
                         RA4M1_VGA_Text::SCROLL_UP, 1, f, false);
    } else {
        vga.scrollRegion(SW_X, SW_Y, SW_W, SW_H,
                         RA4M1_VGA_Text::SCROLL_DOWN, 1, f, false);
    }

    if (++_steps >= TRAVEL) {
        _steps = 0;
        _dir_up = !_dir_up;
        char *l = vga.getLine(23);
        if (l) {
            l[38] = _dir_up ? 'U' : 'D';
            l[39] = _dir_up ? 'P' : 'O';
            l[40] = _dir_up ? ' ' : 'W';
            l[41] = _dir_up ? ' ' : 'N';
        }
    }
}

// ------------------------------------------------------------
// line 5: one CPU field per 30 frames, direct digits only
// ------------------------------------------------------------
void user_logic() {
    uint32_t fc = vga.frameCount();
    if ((fc % 120) < 4) return;      // library builds status on these frames
    if ((fc % 30) != 0) return;

    switch (_blk) {
        case 0: wr2(2, 10, vga.getCpuLoad());     break;
        case 1: wr2(6, 10, vga.getCpuGen());      break;
        case 2: wr2(2, 11, vga.getCpuCallback()); break;
        case 3: wr2(6, 11, vga.getCpuStatus());   break;
        case 4: wr2(5, 12, vga.getCpuFree());     break;
        case 5: wr3(10, 12, vga.getCpuPeakLine()); break;
    }
    _blk = (_blk + 1) % 6;
}

void setup() {
    if (!vga.begin(DEMO_MODE)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) {
            digitalWrite(LED_BUILTIN, HIGH); delay(200);
            digitalWrite(LED_BUILTIN, LOW);  delay(200);
        }
    }

    vga.clear();
    vga.setCursorType(RA4M1_VGA_Text::CURSOR_NONE);

    draw_layout();
    slot_demo();          // before draw_constants: slot used must be final
    draw_constants();
    fill_scroll_window();
    print_demo();

    vga.printAt(0, 48, "static labels, digits only in callback");

    vga.setUserCallbackPre(user_logic_pre);
    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }