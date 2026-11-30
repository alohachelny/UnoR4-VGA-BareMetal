// ============================================================
// RA4M1_VGA_Text — SaveLoad Scenes v1.2
// Demonstrates: saveScreen/loadScreen with all four LoadModes
// (REPLACE, OVERLAY, SUBTRACT, XOR) and both LoadSpeeds
// (FAST, SMOOTH). Two slots, five scenes x 10 seconds, cyclic.
//
// Frame budget spreading (per-frame peak kept low):
//   scene redraw: 2 rows/frame x 49 rows ~ 25 frames total
//   row 2 update: 16-word memcpy ~1 us per frame
//   status frames (fc%120==0..3) are avoided by design
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE     RA4M1_VGA_Text::TEXT_64x50
#define SCENE_FRAMES  600
#define SCENE_COUNT   5

RA4M1_VGA_Text vga;

static uint8_t  _scene       = 0;
static uint32_t _scene_start = 0;
static bool     _redraw      = true;
static uint8_t  _redraw_row  = 0;
static uint8_t  _phase       = 0;
static char     _scene_lines[SCENE_COUNT][64];

#define APPLE_AW  18
#define APPLE_AH  18
#define APPLE_AX  23
#define APPLE_AY  14

// Precomputed grid row for rows 3..46 (4x4 checkerboard).
// Built once in setup(); callback only does a 64-byte memcpy.
static char _base_grid_row[64];

static void put_str(char *line, const char *s) {
    uint8_t i = 0;
    while (*s && i < 64) line[i++] = *s++;
    while (i < 64) line[i++] = ' ';
}

static void build_base_grid_row() {
    for (uint8_t c = 0; c < 64; c++) {
        _base_grid_row[c] = ((c >> 2) & 1) ? ' ' : (char)0xDB;
    }
}

static void draw_apple_in_buffer() {
    vga.fillRect(APPLE_AX, APPLE_AY, APPLE_AW, APPLE_AH, (char)0xB2);
    for (int8_t x = 0; x < APPLE_AW; x++) {
        vga.setChar(APPLE_AX + x, APPLE_AY,                '#');
        vga.setChar(APPLE_AX + x, APPLE_AY + APPLE_AH - 1, '#');
    }
    for (int8_t y = 0; y < APPLE_AH; y++) {
        vga.setChar(APPLE_AX,                APPLE_AY + y, '#');
        vga.setChar(APPLE_AX + APPLE_AW - 1, APPLE_AY + y, '#');
    }
}

static void draw_base_line(uint8_t row) {
    char *line = vga.getLine(row);
    if (!line) return;

    if (row == 0) {
        put_str(line, "SAVELOAD SCENES v1.2");
    } else if (row == 1) {
        for (uint8_t c = 0; c < 64; c++) line[c] = (char)0xC4;
    } else if (row == 2) {
        memcpy(line, _scene_lines[_scene], 64);
    } else if (row == 47) {
        put_str(line, "apple at 5s (scene 3,4: 0.5s)");
    } else if (row == 48) {
        put_str(line, "1=REPL 2=OVER 3=SUB 4=XOR 5=SMTH");
    } else if (row >= 3 && row <= 46) {
        if ((row >> 2) & 1) {
            for (uint8_t c = 0; c < 64; c++) {
                line[c] = (_base_grid_row[c] == (char)0xDB) ? ' ' : (char)0xDB;
            }
        } else {
            memcpy(line, _base_grid_row, 64);
        }
    } else {
        for (uint8_t c = 0; c < 64; c++) line[c] = ' ';
    }
}

const char *scene_title(uint8_t s) {
    switch (s) {
        case 0: return "1/5 REPLACE FAST";
        case 1: return "2/5 OVERLAY FAST";
        case 2: return "3/5 SUBTRACT FAST";
        case 3: return "4/5 XOR FAST";
        case 4: return "5/5 OVERLAY SMOOTH";
    }
    return "?";
}

void prepare_scene_line(uint8_t s) {
    char *p = _scene_lines[s];
    uint8_t i = 0;
    const char *t = scene_title(s);
    while (*t && i < 63) p[i++] = *t++;
    while (i < 63) p[i++] = ' ';
    p[63] = 0;
}

void user_logic() {
    uint32_t fc = vga.frameCount();
    uint32_t sf = fc - _scene_start;

    // Scene redraw: 2 rows/frame x 49 rows ~ 25 frames
    if (_redraw) {
        for (uint8_t i = 0; i < 2 && _redraw_row < 49; i++) {
            draw_base_line(_redraw_row);
            _redraw_row++;
        }
        if (_redraw_row >= 49) _redraw = false;
        return;
    }

    switch (_scene) {
        case 0:  // REPLACE FAST at 5 s
            if (_phase == 0 && sf >= 300) {
                vga.loadScreen(1, RA4M1_VGA_Text::LOAD_REPLACE,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 1;
            }
            break;

        case 1:  // OVERLAY FAST at 5 s
            if (_phase == 0 && sf >= 300) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_OVERLAY,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 1;
            }
            break;

        case 2:  // SUBTRACT: apple at 0.5 s, subtract at 5 s
            if (_phase == 0) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_OVERLAY,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 1;
            }
            if (_phase == 1 && sf >= 300) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_SUBTRACT,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 2;
            }
            break;

        case 3:  // XOR: apple at 0.5 s, XOR at 5 s (erase), XOR at 7 s (restore)
            if (_phase == 0) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_OVERLAY,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 1;
            }
            if (_phase == 1 && sf >= 300) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_XOR,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 2;
            }
            if (_phase == 2 && sf >= 420) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_XOR,
                                  RA4M1_VGA_Text::LOAD_FAST);
                _phase = 3;
            }
            break;

        case 4:  // OVERLAY SMOOTH at 5 s (same visual as scene 1, but smooth)
            if (_phase == 0 && sf >= 300) {
                vga.loadScreen(0, RA4M1_VGA_Text::LOAD_OVERLAY,
                                  RA4M1_VGA_Text::LOAD_SMOOTH);
                _phase = 1;
            }
            break;
    }

    // Scene title row: 16-word memcpy ~1 us
    char *l2 = vga.getLine(2);
    if (l2) {
        uint32_t *d = (uint32_t *)l2;
        const uint32_t *s = (const uint32_t *)_scene_lines[_scene];
        for (uint8_t i = 0; i < 16; i++) d[i] = s[i];
    }

    if (sf >= SCENE_FRAMES) {
        _scene = (_scene + 1) % SCENE_COUNT;
        _scene_start = fc;
        _redraw = true;
        _redraw_row = 0;
        _phase = 0;
    }
}

void setup() {
    if (!vga.begin(DEMO_MODE)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) {
            digitalWrite(LED_BUILTIN, HIGH); delay(200);
            digitalWrite(LED_BUILTIN, LOW);  delay(200);
        }
    }

    for (uint8_t s = 0; s < SCENE_COUNT; s++) prepare_scene_line(s);
    build_base_grid_row();

    // Slot 0 = apple only
    vga.clear();
    draw_apple_in_buffer();
    vga.saveScreen(0);

    // Slot 1 = clean state (header + title row + hints + apple)
    vga.clear();
    char *l;
    l = vga.getLine(0);  if (l) put_str(l, "SAVELOAD SCENES v1.2");
    l = vga.getLine(1);  if (l) { for (uint8_t c = 0; c < 64; c++) l[c] = (char)0xC4; }
    l = vga.getLine(2);  if (l) memcpy(l, _scene_lines[0], 64);
    l = vga.getLine(47); if (l) put_str(l, "apple at 5s (scene 3,4: 0.5s)");
    l = vga.getLine(48); if (l) put_str(l, "1=REPL 2=OVER 3=SUB 4=XOR 5=SMTH");
    draw_apple_in_buffer();
    vga.saveScreen(1);

    if (!vga.isSlotValid(0) || !vga.isSlotValid(1)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) {
            digitalWrite(LED_BUILTIN, HIGH); delay(100);
            digitalWrite(LED_BUILTIN, LOW);  delay(100);
        }
    }

    // Draw base screen, then start the scene loop
    vga.clear();
    for (uint8_t r = 0; r < 49; r++) draw_base_line(r);

    _scene = 0;
    _scene_start = 0;
    _redraw = true;
    _redraw_row = 0;
    _phase = 0;

    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }