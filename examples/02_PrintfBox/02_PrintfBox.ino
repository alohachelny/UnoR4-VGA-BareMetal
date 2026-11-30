// ============================================================
// RA4M1_VGA_Text — Printf & Box v1.2
// All printf format specifiers + drawBox styles (SINGLE,
// DOUBLE, ASCII) + clipping at screen bounds. The default
// CURSOR_UNDERLINE blinks throughout (no setCursorType call),
// so this demo also covers the cursor implicitly.
// ============================================================
#include <RA4M1_VGA_Text.h>

RA4M1_VGA_Text vga;

// Live HUD: frame counter + CPU load, refreshed once per second.
// Split across two frames (hud_step 0/1) to keep line 5 light.
static uint32_t last_sec_frame = 0;
static uint8_t  hud_step = 0;
static int      cached_cpu = 0;
static uint32_t cached_fc = 0;

void user_logic() {
    uint32_t fc = vga.frameCount();

    // Step 0: refresh the frame counter, cache the CPU load
    if (hud_step == 0 && (fc - last_sec_frame) >= 60) {
        last_sec_frame = fc;
        cached_fc = fc;
        cached_cpu = (int)vga.getCpuLoad();
        vga.printfAt(40, 46, "F=%06lu", (unsigned long)cached_fc);
        hud_step = 1;
        return;
    }

    // Step 1: print the cached CPU load on the next frame
    if (hud_step == 1) {
        vga.printfAt(50, 46, "  CPU=%3d%%", cached_cpu);
        hud_step = 0;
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
    vga.clear();

    // ---- printf: all format specifiers ----
    vga.setCursor(0, 0);
    vga.printf("printf demo:");
    vga.setCursor(0, 2);
    vga.printf("dec:  %d  %d  %d", 42, -7, 0);
    vga.setCursor(0, 3);
    vga.printf("pad:  [%5d] [%05d]", 42, 42);
    vga.setCursor(0, 4);
    vga.printf("hex:  %x  %X  %08x", 0xDEAD, 0xDEAD, 0xDEAD);
    vga.setCursor(0, 5);
    vga.printf("bin:  %b  %b", 0xA5, 5);
    vga.setCursor(0, 6);
    vga.printf("uint: %u  %lu", (unsigned)4000000000u, (unsigned long)1234567890ul);
    vga.setCursor(0, 7);
    vga.printf("str:  [%s]  char: %c  %%", "hello", 'A');
    vga.setCursor(0, 8);
    void *p = (void*)0x40006280;
    vga.printf("ptr:  %p", p);

    // ---- drawBox: three styles ----
    vga.drawBox(1, 10, 20, 5, RA4M1_VGA_Text::BOX_SINGLE);
    vga.setCursor(3, 11);
    vga.printf("SINGLE");

    vga.drawBox(22, 10, 20, 5, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.setCursor(24, 11);
    vga.printf("DOUBLE");

    vga.drawBox(43, 10, 19, 5, RA4M1_VGA_Text::BOX_ASCII);
    vga.setCursor(45, 11);
    vga.printf("ASCII");

    // Full-width box: tests clipping at screen bounds
    vga.drawBox(0, 20, 64, 20, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.setCursor(2, 21);
    vga.printf("Full-width box (clipped by screen bounds)");

    // Menu: a combined real-world example (nested inside the box above)
    vga.drawBox(5, 30, 30, 8, RA4M1_VGA_Text::BOX_DOUBLE);
    vga.setCursor(8, 31); vga.printf("== MENU ==");
    vga.setCursor(8, 33); vga.printf("1. Start");
    vga.setCursor(8, 34); vga.printf("2. Options");
    vga.setCursor(8, 35); vga.printf("3. About");

    // Live counter label (value is updated in user_logic)
    vga.setCursor(40, 45);
    vga.printf("frameCount() growing...");

    vga.setUserCallback(user_logic);
}

void loop() {
    vga.run();
}