// ============================================================
// RA4M1_VGA_Text — Rect Test v1.0
// Demonstrates: fillRect and clearRect, both static and animated.
// Load is spread across frames so heavy ops never collide with
// the status-bar build (fc % 120 == 0..3):
//   fc%120==0..3 : status build (skipped here)
//   fc%120==40   : left box fillRect
//   fc%120==41   : left box style label (printfAt)
//   fc%60==50    : right box fillRect/clearRect toggle
//   fc%60==51    : right box label (printfAt)
//   fc%60==52    : right box counter (printfAt)
//   every frame  : paddle (4 ops)
//   every 3 frames: progress bar (1 op)
// Peak per-frame load stays within ~16 us (limit 31 us).
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE  RA4M1_VGA_Text::TEXT_64x50

RA4M1_VGA_Text vga;

static const char *style_names[] = {"0:~", "1:==", "2:##", "3:FF"};
static uint8_t     left_style   = 0;

void draw_static_layout() {
    vga.printfAt(0, 0, "RECT TEST v%s", vga.getVersion());
    vga.drawHLine(0, 1, 64, (char)0xC4);
    vga.printfAt(0, 3, "fillRect / clearRect demo:");

    vga.fillRect(2, 5, 8, 3, (char)0xDB);
    vga.fillRect(12, 5, 8, 3, (char)0xB0);
    vga.fillRect(22, 5, 8, 3, (char)0xB1);
    vga.fillRect(32, 5, 8, 3, (char)0xB2);
    vga.fillRect(42, 5, 8, 3, '#');
    vga.fillRect(52, 5, 8, 3, '*');
    vga.printfAt(2, 9, "various chars");

    vga.drawBox(0, 12, 30, 8, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.printfAt(2, 13, "Left box:");
    vga.printfAt(2, 18, "fillRect dynamic");

    vga.drawBox(32, 12, 30, 8, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.printfAt(34, 13, "Right box:");
    vga.printfAt(34, 18, "fill/clear toggle");

    vga.printfAt(0, 21, "Moving paddle (fillRect + clearRect):");
    vga.printfAt(0, 25, "Checkerboard via fillRect:");
    for (uint8_t i = 0; i < 32; i += 2) {
        vga.fillRect(2 + i, 27, 1, 2, (char)0xDB);
    }

    vga.printfAt(0, 31, "Progress bar (fillRect 1 px/3 frames):");
    vga.printfAt(0, 32, "["); vga.printfAt(49, 32, "]");

    vga.drawHLine(0, 40, 64, (char)0xCD);
    vga.printfAt(2, 41, "Only light ops in callback:");
    vga.printfAt(2, 42, "max ~16 us per frame");
}

void user_logic() {
    uint32_t fc = vga.frameCount();
    uint8_t  m120 = (uint8_t)(fc % 120);
    uint8_t  m60  = (uint8_t)(fc % 60);

    // 1. Paddle — every frame (~4 ops)
    static int8_t paddle_x = 10;
    static int8_t paddle_dir = 1;
    static int8_t last_paddle_x = -1;
    if (last_paddle_x >= 0) vga.clearRect(last_paddle_x, 22, 8, 2);
    vga.fillRect(paddle_x, 22, 8, 2, (char)0xDB);
    last_paddle_x = paddle_x;
    paddle_x += paddle_dir;
    if (paddle_x <= 0 || paddle_x >= 56) paddle_dir = -paddle_dir;

    // 2. Left box fillRect (frame 40 of the 120-cycle = once per 2 s)
    if (m120 == 40) {
        left_style = (left_style + 1) % 4;
        char ch;
        switch (left_style) {
            case 0: ch = (char)0xB0; break;
            case 1: ch = (char)0xB1; break;
            case 2: ch = (char)0xB2; break;
            default: ch = (char)0xDB; break;
        }
        vga.fillRect(1, 14, 28, 3, ch);
    }

    // 3. Left box style label (frame 41 = right after 40)
    if (m120 == 41) {
        vga.printfAt(24, 17, "%s", style_names[left_style]);
    }

    // 4. Right box fillRect/clearRect toggle (frame 50 of the 60-cycle)
    static uint8_t right_state = 0;   // 0 = empty, 1 = filled
    if (m60 == 50) {
        right_state ^= 1;
        if (right_state) vga.fillRect(33, 14, 28, 3, (char)0xB0);
        else             vga.clearRect(33, 14, 28, 3);
    }

    // 5. Right box label (frame 51)
    if (m60 == 51) {
        vga.printfAt(36, 15, right_state ? " FILL  " : " CLEAR ");
    }

    // 6. Right box counter (frame 52)
    if (m60 == 52) {
        vga.printfAt(36, 17, "n=%02lu", (unsigned long)(fc / 60));
    }

    // 7. Progress bar, 1 pixel per 3 frames (~0.3 op/frame)
    static uint8_t bar = 0;
    static uint16_t bar_slow = 0;
    if (++bar_slow >= 3) {
        bar_slow = 0;
        if (bar < 40) {
            vga.fillRect(1 + bar, 32, 1, 1, (char)0xDB);
            bar++;
        } else {
            vga.clearRect(1, 32, 40, 1);
            bar = 0;
        }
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
    vga.clear();
    draw_static_layout();
    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }