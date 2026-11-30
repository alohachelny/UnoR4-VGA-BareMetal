// ============================================================
// RA4M1_VGA_Text — ScrollRegion Demo v1.2
// Demonstrates: scrollRegion in all four directions (LEFT,
// RIGHT, UP, DOWN) with wrap=false, inside a framed 12x12
// window. Speed: 1 shift per 5 frames (SPEED_DIV=5).
// Pattern: 5 cycles left-right, pause, 5 cycles up-down,
// pause, then the cycle repeats.
// If PK is still high, increase SPEED_DIV to 6 or 7.
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE   RA4M1_VGA_Text::TEXT_64x50
#define WIN_X       26          // centered: (64-12)/2
#define WIN_Y       19          // centered: (50-12)/2
#define WIN_W       12
#define WIN_H       12
#define TRAVEL      6           // half distance (WIN_W / 2)
#define CYCLES      5
#define PAUSE       30          // frames (at SPEED_DIV=5 => 90 real frames = 1.5 s)
#define SPEED_DIV   5           // 1 shift per 5 frames

RA4M1_VGA_Text vga;

static uint8_t  _phase = 0;
static uint8_t  _cycles = 0, _steps = 0;
static uint16_t _pause = 0;
static uint8_t  _speed_cnt = 0;

static void fill_window() {
    for (uint8_t r = 0; r < WIN_H; r++) {
        char *line = vga.getLine(WIN_Y + r);
        if (!line) continue;
        for (uint8_t c = 0; c < WIN_W; c++)
            line[WIN_X + c] = (((r >> 1) + (c >> 1)) & 1) ? (char)0xDB : (char)0xB2;
    }
}

static void restart_cycle() {
    _phase = 0; _cycles = 0; _steps = 0; _pause = 0;
    _speed_cnt = 0;
    fill_window();
}

void user_logic() {
    if (++_speed_cnt < SPEED_DIV) return;
    _speed_cnt = 0;

    switch (_phase) {
        case 0:
            vga.scrollRegion(WIN_X, WIN_Y, WIN_W, WIN_H,
                             RA4M1_VGA_Text::SCROLL_LEFT, 1, ' ', false);
            if (++_steps >= TRAVEL) { _steps = 0; _phase = 1; }
            break;

        case 1:
            vga.scrollRegion(WIN_X, WIN_Y, WIN_W, WIN_H,
                             RA4M1_VGA_Text::SCROLL_RIGHT, 1, ' ', false);
            if (++_steps >= TRAVEL) {
                _steps = 0;
                if (++_cycles >= CYCLES) { _cycles = 0; _phase = 2; _pause = 0; }
                else _phase = 0;
            }
            break;

        case 2:
            if (++_pause >= PAUSE) { _pause = 0; _phase = 3; }
            break;

        case 3:
            vga.scrollRegion(WIN_X, WIN_Y, WIN_W, WIN_H,
                             RA4M1_VGA_Text::SCROLL_UP, 1, ' ', false);
            if (++_steps >= TRAVEL) { _steps = 0; _phase = 4; }
            break;

        case 4:
            vga.scrollRegion(WIN_X, WIN_Y, WIN_W, WIN_H,
                             RA4M1_VGA_Text::SCROLL_DOWN, 1, ' ', false);
            if (++_steps >= TRAVEL) {
                _steps = 0;
                if (++_cycles >= CYCLES) { _cycles = 0; _phase = 5; _pause = 0; }
                else _phase = 3;
            }
            break;

        case 5:
            if (++_pause >= PAUSE * 2) restart_cycle();
            break;
    }
}

void setup() {
    if (!vga.begin(DEMO_MODE)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) { digitalWrite(LED_BUILTIN, HIGH); delay(200);
                    digitalWrite(LED_BUILTIN, LOW);  delay(200); }
    }
    vga.clear();
    vga.printfAt(0, 0, "SCROLLREGION v1.2  WIN 12x12  SPEED 1/5");
    vga.drawHLine(0, 1, 64, (char)0xC4);
    vga.printfAt(0, 48, "5x L-R, pause, 5x U-D, pause");
    vga.drawBox(WIN_X - 1, WIN_Y - 1, WIN_W + 2, WIN_H + 2,
                RA4M1_VGA_Text::BOX_SINGLE);
    fill_window();
    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }