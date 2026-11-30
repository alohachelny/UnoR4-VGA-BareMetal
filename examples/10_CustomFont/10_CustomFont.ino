// ============================================================
// RA4M1_VGA_Text — Custom Font Demo v1.6.1
// Demonstrates: setUserFont, setFontMode, getDefaultFont,
// setUtf8, and live switching between the default CP866 font
// and a user font built from it.
//
// USER font layout:
//   0x00       = blank (critical for vga.clear())
//   0x01-0x1F  = 31 pattern glyphs
//   0x20-0x7F  = exact CP866 copy
//   0x80-0xFF  = 32 pattern glyphs in a loop
//
// A 12x12 heart made of char 0x01 shows the difference:
//   FONT_DEFAULT: 0x01 = smiley face -> heart made of faces
//   FONT_USER:    0x01 = solid block -> heart is filled
//
// v1.6.1:
//   - font switch and label update are split across two frames
//   - label on row 48 uses printAt without formatting
//   - switch interval: 6 s (360 frames), avoiding status frames
// ============================================================
#include <RA4M1_VGA_Text.h>
#include "vga_font_demo.h"

RA4M1_VGA_Text vga;

static uint8_t  font_expanded[256][8] __attribute__((aligned(4)));
static bool     using_custom = false;
static bool     label_pending = false;
static uint32_t last_switch = 0;

// 12x12 heart pattern (1 = char 0x01, 0 = space)
static const uint8_t heart_12x12[12][12] = {
    {0,0,1,1,0,0,0,0,1,1,0,0},
    {0,1,1,1,1,0,0,1,1,1,1,0},
    {1,1,1,1,1,1,1,1,1,1,1,1},
    {1,1,1,1,1,1,1,1,1,1,1,1},
    {1,1,1,1,1,1,1,1,1,1,1,1},
    {0,1,1,1,1,1,1,1,1,1,1,0},
    {0,1,1,1,1,1,1,1,1,1,1,0},
    {0,0,1,1,1,1,1,1,1,1,0,0},
    {0,0,1,1,1,1,1,1,1,1,0,0},
    {0,0,0,1,1,1,1,1,1,0,0,0},
    {0,0,0,1,1,1,1,1,1,0,0,0},
    {0,0,0,0,1,1,1,1,0,0,0,0}
};

#define HEART_X  44    // right block, offset from the edge
#define HEART_Y  19    // vertical center (50-12)/2

void user_logic() {
    uint32_t fc = vga.frameCount();

    // Step 2: update the label on the frame after the font switch
    if (label_pending) {
        label_pending = false;
        vga.printAt(0, 48, using_custom
            ? "Font: USER (Cyr -> patterns)   "
            : "Font: CP866 (default)          ");
        return;
    }

    // Step 1: switch font mode every 6 s, never on a status frame
    if (fc - last_switch >= 360 && (fc % 120) >= 4 && (fc % 120) < 119) {
        last_switch = fc;
        using_custom = !using_custom;
        vga.setFontMode(using_custom ? RA4M1_VGA_Text::FONT_USER
                                     : RA4M1_VGA_Text::FONT_DEFAULT);
        label_pending = true;
    }
}

void setup() {
    if (!vga.begin(RA4M1_VGA_Text::TEXT_64x50)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) {
            digitalWrite(LED_BUILTIN, HIGH); delay(200);
            digitalWrite(LED_BUILTIN, LOW);  delay(200);
        }
    }

    // Enable UTF-8 decoding for print/printf/printfAt
    vga.setUtf8(true);

    // Step 1: copy the whole CP866 font as a flat 2048-byte array
    const uint8_t *cp = vga.getDefaultFont();
    memcpy_P(font_expanded, cp, 2048);

    // Step 2: replace 0x01-0x1F with patterns (31 glyphs, offset by 1)
    for (int i = 1; i < 32; i++) {
        memcpy_P(&font_expanded[i][0], font_demo_pat[i - 1], 8);
    }

    // Step 3: replace 0x80-0xFF with patterns in a loop (32 glyphs)
    for (int i = 128; i < 256; i++) {
        memcpy_P(&font_expanded[i][0], font_demo_pat[i & 0x1F], 8);
    }
    // 0x00 and 0x20-0x7F remain from CP866.

    vga.setUserFont((const uint8_t *)font_expanded);

    vga.clear();
    vga.printfAt(0, 0, "CUSTOM FONT TEST v1.6.1");
    vga.drawHLine(0, 1, 64, (char)0xC4);

    vga.printfAt(0, 3, "Latin (same in both modes):");
    vga.printfAt(2, 4, "ABCDEF abcdef 0123456789");
    vga.printfAt(2, 5, "!\"#$%&'()*+,-./:;<=>?@[]^_`{|}~");

    vga.printfAt(0, 7, "Cyrillic (patterns in USER mode):");
    vga.printfAt(2, 8, "Привет мир! Кириллица.");

    vga.printfAt(0, 11, "All 256 codes (0x80-0xFF change):");
    for (uint16_t i = 0; i < 256; i++) {
        uint8_t col = i & 63;
        uint8_t row = 13 + (i >> 6);
        vga.setChar(col, row, (char)i);
    }

    // Heart in the center-right
    for (int r = 0; r < 12; r++) {
        for (int c = 0; c < 12; c++) {
            if (heart_12x12[r][c]) {
                vga.setChar(HEART_X + c, HEART_Y + r, (char)0x01);
            }
        }
    }

    vga.printAt(0, 48, "Font: CP866 (default)          ");

    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }