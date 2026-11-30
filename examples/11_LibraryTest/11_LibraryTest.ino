// ============================================================
// RA4M1_VGA_Text — Library Test v1.2 (ASCII-only display text)
// Demonstrates: getCols/getRows, fillScreen, printAt,
//               setInverse, getTextBufferPtr with direct memcpy.
//
// v1.2: 3200-byte operations (fillScreen / memcpy) stay whole
//       in their own frame; UI drawing and labels are deferred
//       to subsequent frames via the _post_step state machine.
//
// Known: phases 2 and 4 do memcpy 3200 -> PK 255 on that frame.
//        This is expected and documented; the cost is real.
//        Phase 1/4 inverse: status bar stays readable after
//        the core patch (status bar is never inverted).
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE    RA4M1_VGA_Text::TEXT_64x50
#define PHASE_FRAMES 300     // 5 s per phase

RA4M1_VGA_Text vga;

// User buffer for getTextBufferPtr(): 50 x 64 = 3200 bytes RAM
static char my_saved_screen[50][64] __attribute__((aligned(4)));

static uint8_t  _phase = 0;
static uint32_t _phase_start = 0;
static uint8_t  _blink_cnt = 0;
static bool     _blink_state = false;

enum PostStep : uint8_t {
    POST_NONE = 0,
    POST_UI_HEADER,
    POST_UI_MID,
    POST_UI_BOX,
    POST_STATUS_0,
    POST_STATUS_1,
    POST_STATUS_2,
    POST_STATUS_3_HEADER,
    POST_STATUS_4
};

static uint8_t _post_step = POST_NONE;

static void draw_ui_header() {
    vga.printAt(0, 0, "LIBRARY TEST v1.2");
    vga.drawHLine(0, 1, 64, (char)0xC4);
    vga.printfAt(0, 3, "Cols = %d  Rows = %d", vga.getCols(), vga.getRows());
}

static void draw_ui_mid() {
    vga.fillRect(2, 5, 20, 3, (char)0xDB);
    vga.printAt(24, 6, "<-- fillRect 20x3");
    vga.printAt(2, 10, "printAt(2, 10)");
    vga.printAt(40, 10, "printAt(40, 10)");
}

static void draw_ui_box() {
    vga.printAt(2, 12, "getTextBufferPtr() - see phases 3-4");
    vga.printAt(2, 14, "setInverse() - see phases 1 and 5");
    vga.drawBox(0, 16, 64, 30, RA4M1_VGA_Text::BOX_DOUBLE);
}

static void run_post_step() {
    switch (_post_step) {
        case POST_UI_HEADER:
            draw_ui_header();
            _post_step = POST_UI_MID;
            break;
        case POST_UI_MID:
            draw_ui_mid();
            _post_step = POST_UI_BOX;
            break;
        case POST_UI_BOX:
            draw_ui_box();
            _post_step = POST_STATUS_0;
            break;
        case POST_STATUS_0:
            vga.printAt(0, 48, "Phase: 0/4 - normal            ");
            _post_step = POST_NONE;
            break;
        case POST_STATUS_1:
            vga.printAt(0, 48, "Phase: 1/4 - INVERTED         ");
            _post_step = POST_NONE;
            break;
        case POST_STATUS_2:
            vga.printAt(0, 48, "Phase: 2/4 - saved to buffer  ");
            _post_step = POST_NONE;
            break;
        case POST_STATUS_3_HEADER:
            vga.printAt(0, 0, "FILLED with 0xB0 - press phase 4");
            vga.printAt(0, 48, "Phase: 3/4 - filled 0xB0      ");
            _post_step = POST_NONE;
            break;
        case POST_STATUS_4:
            vga.printAt(0, 48, "Phase: 4/4 - blink inverse    ");
            _post_step = POST_NONE;
            break;
        default:
            _post_step = POST_NONE;
            break;
    }
}

void user_logic() {
    uint32_t fc = vga.frameCount();
    uint32_t sf = fc - _phase_start;

    // Deferred UI steps: one per frame, never on a status frame
    if (_post_step != POST_NONE) {
        if ((fc % 120) < 4) return;
        run_post_step();
        return;
    }

    // Phase 4: blink by toggling inverse
    if (_phase == 4) {
        if ((sf % 30) == 0) {
            _blink_state = !_blink_state;
            vga.setInverse(_blink_state);
            _blink_cnt++;
        }
        if (_blink_cnt >= 10) {
            vga.setInverse(false);
            _blink_cnt = 0;
            _blink_state = false;
        }
    }

    // Phase change every PHASE_FRAMES, never on a status frame
    if (sf < PHASE_FRAMES) return;
    if ((fc % 120) < 4) return;

    _phase_start = fc;
    _phase = (_phase + 1) % 5;
    _blink_cnt = 0;
    _blink_state = false;

    switch (_phase) {
        case 0:  // normal UI: fillScreen first (3200 B), UI deferred
            vga.setInverse(false);
            vga.fillScreen(' ');
            _post_step = POST_UI_HEADER;
            break;

        case 1:  // inverse everything; label on the next frame
            vga.setInverse(true);
            _post_step = POST_STATUS_1;
            break;

        case 2:  // normalize + save screen via memcpy (3200 B)
            vga.setInverse(false);
            memcpy(my_saved_screen, vga.getTextBufferPtr(), 3200);
            _post_step = POST_STATUS_2;
            break;

        case 3:  // fill with 0xB0 (3200 B); the rest follows
            vga.fillScreen((char)0xB0);
            _post_step = POST_STATUS_3_HEADER;
            break;

        case 4:  // restore screen via memcpy (3200 B); label follows
            memcpy(vga.getTextBufferPtr(), my_saved_screen, 3200);
            _post_step = POST_STATUS_4;
            break;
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

    vga.fillScreen(' ');
    draw_ui_header();
    draw_ui_mid();
    draw_ui_box();
    vga.printAt(0, 48, "Phase: 0/4 - normal            ");

    _phase = 0;
    _phase_start = 0;
    _blink_cnt = 0;
    _blink_state = false;
    _post_step = POST_NONE;

    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }