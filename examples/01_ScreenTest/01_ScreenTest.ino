// ============================================================
// RA4M1_VGA_Text — Screen Test v1.1.2
// Basic screen test: greeting, clear(), sequential fill with
// all 256 characters (0x00-0xFF), final message.
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE         RA4M1_VGA_Text::TEXT_64x50
#define CHARS_PER_FRAME   10
#define GREETING_FRAMES   450
#define POST_CLEAR_FRAMES 60   // ~1s pause at 60 Hz after clear & 1 blank char

RA4M1_VGA_Text vga;

uint8_t  fill_col = 0;
uint8_t  fill_row = 0;
uint8_t  fill_char = 0;
bool     fill_complete = false;
uint8_t  finish_step = 0;
uint32_t last_char_time = 0;
bool     greeting_initialized = false;
bool     clear_pending = false;
bool     warmup_char_done = false;
uint16_t post_clear_frames = 0;
bool     greeting_done = false;
uint32_t greeting_start_frame = 0;

#define FILL_MAX_ROWS \
    ((DEMO_MODE == RA4M1_VGA_Text::TEXT_64x50) ? 50 : 35)

void user_logic() {
    uint32_t fc = vga.frameCount();

    if (!greeting_done) {
        if (!greeting_initialized) {
            greeting_initialized = true;
            greeting_start_frame = fc;
        }

        if (!clear_pending && (fc - greeting_start_frame) >= GREETING_FRAMES) {
            clear_pending = true;
            vga.clear();
            return;
        }

        if (clear_pending) {
            if (!warmup_char_done) {
                vga.setChar(0, 0, ' ');
                warmup_char_done = true;
                post_clear_frames = 0;
                return;
            }

            if (post_clear_frames < POST_CLEAR_FRAMES) {
                post_clear_frames++;
                return;
            }

            clear_pending = false;
            greeting_done = true;
            last_char_time = vga.millis();
        }
        return;
    }

    if (!fill_complete) {
        for (uint8_t n = 0; n < CHARS_PER_FRAME && !fill_complete; n++) {
            vga.setChar(fill_col, fill_row, fill_char);
            fill_char++;
            fill_col++;
            if (fill_col >= 64) {
                fill_col = 0;
                fill_row++;
                if (fill_row >= FILL_MAX_ROWS) {
                    fill_complete = true;
                    finish_step = 1;
                }
            }
        }
        return;
    }

    if (finish_step == 1) {
        uint8_t msg_row = FILL_MAX_ROWS - 1;
        for (uint8_t c = 0; c < 64; c++) vga.setChar(c, msg_row, ' ');
        finish_step = 2;
        return;
    }

    if (finish_step == 2) {
        uint8_t msg_row = FILL_MAX_ROWS - 1;
        const char *msg = (DEMO_MODE == RA4M1_VGA_Text::TEXT_64x50)
                            ? "Screen filled! 64x50 mode"
                            : "Screen filled! 64x35 mode";
        uint8_t col = 0;
        while (msg[col] && col < 64) {
            vga.setChar(col, msg_row, msg[col]);
            col++;
        }
        finish_step = 0;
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
    vga.print("RA4M1_VGA_Text ");
    vga.print(vga.getVersion());
    vga.setCursor(0, 2);
    vga.print("Mode: ");
    vga.print(vga.getModeName());
    vga.setCursor(0, 3);
    vga.print("16 words/line, 60 Hz, SPI 24 MHz");
    vga.setCursor(0, 5);
    vga.print("Filling after warmup...");

    vga.setUserCallback(user_logic);
}

void loop() {
    vga.run();
}