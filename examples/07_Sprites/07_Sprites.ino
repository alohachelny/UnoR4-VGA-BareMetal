// ============================================================
// RA4M1_VGA_Text - Sprites Test v1.7
// 4 scenes x 10 s, cyclic. Monochrome.
//
// v1.7 vs v1.6:
//   - ALL sprites written as hex codes. Char literals were lost
//     when the file was re-encoded (CP866 -> CP1251 -> UTF-8),
//     which produced empty '' literals and Cyrillic garbage.
//   - Scene 1: 8x8 sprites drawn in 4 strips of 2 rows per frame.
//     64 cells at once = ~105 us -> PK 255.
//     16 cells per frame = ~26 us -> PK ~85.
//   - Scene 1 base redraw: 2 rows/frame instead of 4.
//   - XOR sprite data uses 0xFB: over a space background (0x20)
//     0xFB ^ 0x20 = 0xDB, so the sprite shows as a solid block,
//     and the second XOR restores 0x20 exactly.
//
// Scenes:
//   1: static, four 8x8 sprites, one per SpriteMode
//   2: one 4x4 moving, erase on line 4 / draw on line 5
//   3: two 3x3 moving
//   4: one 4x4 moving (reference safe case)
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE     RA4M1_VGA_Text::TEXT_64x50
#define SCENE_FRAMES  600
#define SCENE_COUNT   4

RA4M1_VGA_Text vga;

// ------------------------------------------------------------
// Sprites. Hex only - encoding-proof.
//   0xDB solid  0xB2 dark  0xB1 medium  0xB0 light
//   0xDC lower half   0xFE small square   0x20 space
//   0xFB = XOR payload that renders as 0xDB over space
// ------------------------------------------------------------
static const char sprite_star_8x8[8][8] PROGMEM = {
    {0x20,0x20,0x20,0xDB,0xDB,0x20,0x20,0x20},
    {0x20,0x20,0xDB,0xB2,0xB2,0xDB,0x20,0x20},
    {0x20,0xDB,0xB2,0xB1,0xB1,0xB2,0xDB,0x20},
    {0xDB,0xB2,0xB1,0xB0,0xB0,0xB1,0xB2,0xDB},
    {0xDB,0xB2,0xB1,0xB0,0xB0,0xB1,0xB2,0xDB},
    {0x20,0xDB,0xB2,0xB1,0xB1,0xB2,0xDB,0x20},
    {0x20,0x20,0xDB,0xB2,0xB2,0xDB,0x20,0x20},
    {0x20,0x20,0x20,0xDB,0xDB,0x20,0x20,0x20}
};

static const char sprite_tree_8x8[8][8] PROGMEM = {
    {0x20,0x20,0x20,0xB2,0xB2,0x20,0x20,0x20},
    {0x20,0x20,0xB2,0xB1,0xB1,0xB2,0x20,0x20},
    {0x20,0xB2,0xB1,0xB1,0xB1,0xB1,0xB2,0x20},
    {0xB2,0xB1,0xB1,0xB1,0xB1,0xB1,0xB1,0xB2},
    {0x20,0xB2,0xB1,0xB1,0xB1,0xB1,0xB2,0x20},
    {0x20,0x20,0xB2,0xB1,0xB1,0xB2,0x20,0x20},
    {0x20,0x20,0x20,0xDB,0xDB,0x20,0x20,0x20},
    {0x20,0x20,0x20,0xDB,0xDB,0x20,0x20,0x20}
};

static const char sprite_truck_8x8[8][8] PROGMEM = {
    {0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20},
    {0x20,0xDC,0xDC,0xDC,0xDC,0xDC,0xDC,0x20},
    {0xDB,0x20,0x20,0x20,0x20,0x20,0x20,0xDB},
    {0xDB,0x20,0xB2,0xB2,0xB2,0xB2,0x20,0xDB},
    {0xDB,0x20,0xB2,0xB2,0xB2,0xB2,0x20,0xDB},
    {0xDB,0xDB,0xDB,0xDB,0xDB,0xDB,0xDB,0xDB},
    {0x20,0xFE,0x20,0xFE,0x20,0xFE,0x20,0x20},
    {0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20}
};

// XOR over the checkerboard: inverts the background inside the frame.
static const char sprite_frame_8x8[8][8] PROGMEM = {
    {0xFB,0xFB,0xFB,0xFB,0xFB,0xFB,0xFB,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0x20,0x20,0x20,0x20,0xFB},
    {0xFB,0xFB,0xFB,0xFB,0xFB,0xFB,0xFB,0xFB}
};

static const char sprite_star_4x4[4][4] PROGMEM = {
    {0xFB,0xFB,0xFB,0xFB},
    {0xFB,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0xFB},
    {0xFB,0xFB,0xFB,0xFB}
};

static const char sprite_star_3x3[3][3] PROGMEM = {
    {0x20,0xFB,0x20},
    {0xFB,0xFB,0xFB},
    {0x20,0xFB,0x20}
};

static const char sprite_tree_3x3[3][3] PROGMEM = {
    {0xFB,0xFB,0xFB},
    {0x20,0xFB,0x20},
    {0x20,0xFB,0x20}
};

static const char sprite_box_4x4[4][4] PROGMEM = {
    {0xFB,0xFB,0xFB,0xFB},
    {0xFB,0x20,0x20,0xFB},
    {0xFB,0x20,0x20,0xFB},
    {0xFB,0xFB,0xFB,0xFB}
};

// ------------------------------------------------------------
static uint8_t  _scene         = 0;
static uint32_t _scene_start   = 0;
static uint8_t  _phase         = 0;
static uint8_t  _strip         = 0;
static bool     _clear_pending = false;
static uint8_t  _clear_row     = 0;

// ------------------------------------------------------------
static void draw_base_line(uint8_t row) {
    char *line = vga.getLine(row);
    if (!line) return;

    if (row == 0) {
        const char *t = "SPRITES v1.7";
        uint8_t i = 0;
        while (t[i] && i < 64) { line[i] = t[i]; i++; }
        while (i < 64) line[i++] = ' ';
    } else if (row == 1) {
        for (uint8_t c = 0; c < 64; c++) line[c] = (char)0xC4;
    } else if (row >= 3 && row <= 16) {
        for (uint8_t c = 0; c < 64; c++) {
            line[c] = (((row >> 2) + (c >> 2)) & 1) ? (char)0xDB : ' ';
        }
    } else {
        for (uint8_t c = 0; c < 64; c++) line[c] = ' ';
    }
}

// ------------------------------------------------------------
// Scene 1: static, four 8x8 sprites, one per mode.
// Phases 0..24  : base redraw, 2 rows per frame
// Phases 25..28 : sprites, 4 strips of 2 rows each
// Phases 29..32 : captions
// ------------------------------------------------------------
static void scene1_pre() {}

static void scene1_post() {
    if (_phase < 25) {
        for (uint8_t i = 0; i < 2; i++) {
            uint8_t row = _phase * 2 + i;
            if (row < 50) draw_base_line(row);
        }
        _phase++;
        return;
    }

    if (_phase >= 25 && _phase <= 28) {
        const char *sp;
        uint8_t sx;
        RA4M1_VGA_Text::SpriteMode md;
        switch (_phase) {
            case 25: sp = (const char *)sprite_star_8x8;  sx = 2;
                     md = RA4M1_VGA_Text::SPR_REPLACE;  break;
            case 26: sp = (const char *)sprite_tree_8x8;  sx = 18;
                     md = RA4M1_VGA_Text::SPR_OVERLAY;  break;
            case 27: sp = (const char *)sprite_truck_8x8; sx = 34;
                     md = RA4M1_VGA_Text::SPR_SUBTRACT; break;
            default: sp = (const char *)sprite_frame_8x8; sx = 50;
                     md = RA4M1_VGA_Text::SPR_XOR;      break;
        }
        // 2 rows per frame: 16 cells instead of 64
        vga.drawSprite(sx, 8 + _strip * 2, 8, 2, sp + _strip * 16, md);
        if (++_strip >= 4) { _strip = 0; _phase++; }
        return;
    }

    if (_phase == 29) { vga.printfAt(2,  18, "REPLACE");  _phase++; return; }
    if (_phase == 30) { vga.printfAt(18, 18, "OVERLAY");  _phase++; return; }
    if (_phase == 31) { vga.printfAt(34, 18, "SUBTRACT"); _phase++; return; }
    if (_phase == 32) { vga.printfAt(52, 18, "XOR");      _phase++; return; }
}

// ------------------------------------------------------------
// Scene 2: one 4x4, erase on line 4 / draw on line 5
// ------------------------------------------------------------
static int16_t _s2_x = 10, _s2_y = 25;
static int8_t  _s2_dx = 1, _s2_dy = 1;

static void scene2_pre() {
    if (_phase == 0) return;
    vga.drawSprite(_s2_x, _s2_y, 4, 4, (const char *)sprite_star_4x4,
                   RA4M1_VGA_Text::SPR_XOR);
}

static void scene2_post() {
    if (_phase == 0) {
        _s2_x = 10; _s2_y = 25; _s2_dx = 1; _s2_dy = 1;
        vga.drawSprite(_s2_x, _s2_y, 4, 4, (const char *)sprite_star_4x4,
                       RA4M1_VGA_Text::SPR_XOR);
        _phase = 1;
        return;
    }
    _s2_x += _s2_dx;
    _s2_y += _s2_dy;
    if (_s2_x <= 0 || _s2_x >= 64 - 4) _s2_dx = -_s2_dx;
    if (_s2_y <= 20 || _s2_y >= 46 - 4) _s2_dy = -_s2_dy;
    vga.drawSprite(_s2_x, _s2_y, 4, 4, (const char *)sprite_star_4x4,
                   RA4M1_VGA_Text::SPR_XOR);
}

// ------------------------------------------------------------
// Scene 3: two 3x3
// ------------------------------------------------------------
static int16_t _s3a_x = 5,  _s3a_y = 22;
static int8_t  _s3a_dx = 1, _s3a_dy = 1;
static int16_t _s3b_x = 50, _s3b_y = 35;
static int8_t  _s3b_dx = -1, _s3b_dy = -1;

static void scene3_pre() {
    if (_phase == 0) return;
    vga.drawSprite(_s3a_x, _s3a_y, 3, 3, (const char *)sprite_star_3x3,
                   RA4M1_VGA_Text::SPR_XOR);
    vga.drawSprite(_s3b_x, _s3b_y, 3, 3, (const char *)sprite_tree_3x3,
                   RA4M1_VGA_Text::SPR_XOR);
}

static void scene3_post() {
    if (_phase == 0) {
        _s3a_x = 5;  _s3a_y = 22; _s3a_dx = 1;  _s3a_dy = 1;
        _s3b_x = 50; _s3b_y = 35; _s3b_dx = -1; _s3b_dy = -1;
        vga.drawSprite(_s3a_x, _s3a_y, 3, 3, (const char *)sprite_star_3x3,
                       RA4M1_VGA_Text::SPR_XOR);
        vga.drawSprite(_s3b_x, _s3b_y, 3, 3, (const char *)sprite_tree_3x3,
                       RA4M1_VGA_Text::SPR_XOR);
        _phase = 1;
        return;
    }
    _s3a_x += _s3a_dx; _s3a_y += _s3a_dy;
    if (_s3a_x <= 0 || _s3a_x >= 64 - 3) _s3a_dx = -_s3a_dx;
    if (_s3a_y <= 20 || _s3a_y >= 46 - 3) _s3a_dy = -_s3a_dy;
    _s3b_x += _s3b_dx; _s3b_y += _s3b_dy;
    if (_s3b_x <= 0 || _s3b_x >= 64 - 3) _s3b_dx = -_s3b_dx;
    if (_s3b_y <= 20 || _s3b_y >= 46 - 3) _s3b_dy = -_s3b_dy;
    vga.drawSprite(_s3a_x, _s3a_y, 3, 3, (const char *)sprite_star_3x3,
                   RA4M1_VGA_Text::SPR_XOR);
    vga.drawSprite(_s3b_x, _s3b_y, 3, 3, (const char *)sprite_tree_3x3,
                   RA4M1_VGA_Text::SPR_XOR);
}

// ------------------------------------------------------------
// Scene 4: one 4x4, reference safe case
// ------------------------------------------------------------
static int16_t _s4_x = 20, _s4_y = 22;
static int8_t  _s4_dx = 1, _s4_dy = 1;

static void scene4_pre() {
    if (_phase == 0) return;
    vga.drawSprite(_s4_x, _s4_y, 4, 4, (const char *)sprite_box_4x4,
                   RA4M1_VGA_Text::SPR_XOR);
}

static void scene4_post() {
    if (_phase == 0) {
        _s4_x = 20; _s4_y = 22; _s4_dx = 1; _s4_dy = 1;
        vga.drawSprite(_s4_x, _s4_y, 4, 4, (const char *)sprite_box_4x4,
                       RA4M1_VGA_Text::SPR_XOR);
        _phase = 1;
        return;
    }
    _s4_x += _s4_dx; _s4_y += _s4_dy;
    if (_s4_x <= 0 || _s4_x >= 64 - 4) _s4_dx = -_s4_dx;
    if (_s4_y <= 20 || _s4_y >= 46 - 4) _s4_dy = -_s4_dy;
    vga.drawSprite(_s4_x, _s4_y, 4, 4, (const char *)sprite_box_4x4,
                   RA4M1_VGA_Text::SPR_XOR);
}

// ------------------------------------------------------------
static void put_str(char *line, const char *s) {
    uint8_t i = 0;
    while (*s && i < 64) line[i++] = *s++;
    while (i < 64) line[i++] = ' ';
}

static void show_scene_banner() {
    const char *txt = "";
    switch (_scene) {
        case 0: txt = "SCENE 1/4 STATIC 8x8, 4 MODES, 2 rows/frame"; break;
        case 1: txt = "SCENE 2/4 MOVE 1x4x4 XOR";                    break;
        case 2: txt = "SCENE 3/4 DOUBLE 2x3x3 XOR";                  break;
        case 3: txt = "SCENE 4/4 BOX 4x4 XOR (reference)";           break;
    }
    char *line = vga.getLine(48);
    if (line) put_str(line, txt);
}

static void dispatch_pre() {
    if (_clear_pending) return;      // no XOR onto rows being cleared
    switch (_scene) {
        case 0: scene1_pre(); break;
        case 1: scene2_pre(); break;
        case 2: scene3_pre(); break;
        case 3: scene4_pre(); break;
    }
}


static void dispatch_post() {
    if (_clear_pending) {
        for (uint8_t i = 0; i < 4 && _clear_row < 50; i++) {
            char *line = vga.getLine(_clear_row);
            if (line) memset(line, ' ', 64);
            _clear_row++;
        }
        if (_clear_row >= 50) {
            _clear_pending = false;
            _clear_row = 0;
            _phase = 0;
            _strip = 0;
            show_scene_banner();
        }
        return;
    }

    switch (_scene) {
        case 0: scene1_post(); break;
        case 1: scene2_post(); break;
        case 2: scene3_post(); break;
        case 3: scene4_post(); break;
    }

    uint32_t fc = vga.frameCount();
    if (fc - _scene_start >= SCENE_FRAMES) {
        _scene = (_scene + 1) % SCENE_COUNT;
        _scene_start = fc;
        _clear_pending = true;
        _clear_row = 0;
        _phase = 0;
        _strip = 0;
    }
}

// ------------------------------------------------------------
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

    _scene = 0;
    _scene_start = 0;
    _clear_pending = false;
    _clear_row = 0;
    _phase = 0;
    _strip = 0;
    show_scene_banner();

    vga.setUserCallbackPre(dispatch_pre);
    vga.setUserCallback(dispatch_post);
}

void loop() { vga.run(); }