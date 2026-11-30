// ============================================================
// RA4M1_VGA_Text — Dynamic Test v1.1.2
// Demonstrates: printfAt, drawHLine, drawVLine, drawBox and
// live animation, all updated inside the callback (line 5).
// Updates are spread across frames (fc % 30) so at most one
// heavy op runs per frame. Peak load ~ drawHLine(...,' ') (~2 us).
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE  RA4M1_VGA_Text::TEXT_64x50

RA4M1_VGA_Text vga;

static const char scroll_msg[] =
"DYNAMIC DEMO v1.1.2 - printfAt + drawHLine + drawVLine + drawBox --- ";
static const uint8_t scroll_len = sizeof(scroll_msg) - 1;

void draw_static_layout() {
    vga.printfAt(0, 0, "DYNAMIC TEST v%s", vga.getVersion());
    vga.drawHLine(0, 1, 64, (char)0xC4);

    vga.printfAt(0, 2, "Frame:");
    vga.printfAt(18, 2, "CPU:");
    vga.printfAt(0, 4, "Ball:");
    vga.printfAt(8, 6, "[");
    vga.printfAt(49, 6, "]");
    vga.printfAt(0, 7, "Scroll:");
    vga.drawHLine(2, 9, 60, (char)0xC4);
    vga.printfAt(0, 11, "Line:");
    vga.printfAt(0, 13, "Diag:");

    vga.drawBox(0, 20, 64, 10, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.printfAt(2, 21, "Box + Lines:");
    vga.drawHLine(2, 23, 60, (char)0xC4);
    vga.drawHLine(2, 24, 60, (char)0xCD);
    vga.drawHLine(2, 25, 60, '-');
    vga.drawVLine(3,  27, 2, (char)0xB3);
    vga.drawVLine(22, 27, 2, (char)0xBA);
    vga.drawVLine(41, 27, 2, '|');
    vga.printfAt(5,  27, "SINGLE");
    vga.printfAt(24, 27, "DOUBLE");
    vga.printfAt(43, 27, "ASCII");

    vga.printfAt(0, 32, "Uptime:");
    vga.printfAt(0, 33, "Frames:");
    vga.printfAt(0, 34, "CPU:");
    vga.drawHLine(0, 36, 64, (char)0xCD);
    vga.printfAt(2, 37, "All updates in callback (line 5)");
    vga.printfAt(2, 38, "Max ~15 us per frame");
}

void user_logic() {
    uint32_t fc = vga.frameCount();

    // 1. Ball, ping-pong, /2 divider (every 2nd frame)
    static int8_t ball_x = 10, ball_dir = 1, last_ball_x = -1;
    static uint8_t ball_tick = 0;
    if (++ball_tick >= 2) {
        ball_tick = 0;
        if (last_ball_x >= 0 && last_ball_x <= 61) vga.setChar(last_ball_x, 4, ' ');
        if (ball_x >= 0 && ball_x <= 61) vga.setChar(ball_x, 4, 'O');
        last_ball_x = ball_x;
        ball_x += ball_dir;
        if (ball_x <= 10 || ball_x >= 60) ball_dir = -ball_dir;
    }

    // 2. Diagonal, ping-pong, /2 divider (every 2nd frame)
    static uint8_t diag = 0, last_diag = 0xFF;
    static uint8_t diag_tick = 0;
    if (++diag_tick >= 2) {
        diag_tick = 0;
        if (last_diag != 0xFF) vga.setChar(6 + last_diag, 13 + (last_diag / 2), ' ');
        vga.setChar(6 + diag, 13 + (diag / 2), '*');
        last_diag = diag;
        diag++;
        if (diag >= 14) diag = 0;
    }

    // ========================================================
    // Update distribution: at most one per frame (fc % 30)
    // ========================================================
    uint8_t slot = fc % 30;

    if (slot == 0) {
        vga.printfAt(7, 2, "%7lu", (unsigned long)fc);
    }
    else if (slot == 1) {
        vga.printfAt(23, 2, "%3d%%", vga.getCpuLoad());
    }
    else if (slot == 2) {
        vga.printfAt(8, 32, "%8lu ms", (unsigned long)vga.millis());
    }
    else if (slot == 3) {
        vga.printfAt(8, 33, "%8lu", (unsigned long)fc);
    }
    else if (slot == 4) {
        vga.printfAt(5, 34, "%3d%%", vga.getCpuLoad());
    }
    else if (slot >= 5 && slot <= 19) {
        static uint8_t bar = 0;
        static uint16_t bar_slow = 0;
        if (++bar_slow >= 2) {
            bar_slow = 0;
            if (bar < 40) {
                vga.setChar(9 + bar, 6, (char)0xDB);
                bar++;
            } else {
                vga.drawHLine(9, 6, 40, ' ');
                bar = 0;
            }
        }
    }
    else if (slot >= 20 && slot <= 29) {
        static uint8_t hlen = 0;
        if (hlen > 0) vga.drawHLine(6, 11, 52, ' ');
        hlen++;
        if (hlen > 50) hlen = 0;
        if (hlen > 0) vga.drawHLine(6, 11, hlen, (char)0xC4);
    }

    // Scrolling text: 8 chars at a time, every 4 frames
    if (fc % 4 == 0) {
        static uint8_t pos = 0, shift = 0;
        char *line = vga.getLine(8);
        if (line) {
            uint8_t start = shift * 8;
            uint8_t i = 0;
            while (i < 8 && (8 + start + i) < 63) {
                line[8 + start + i] = scroll_msg[(pos + start + i) % scroll_len];
                i++;
            }
            shift++;
            if (shift >= 7) { shift = 0; pos++; if (pos >= scroll_len) pos = 0; }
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