// ============================================================
// RA4M1_VGA_Text - Starfield v1.2.1
// Two scenes, 25 stars each, auto-switch every 1200 frames (20 s):
//   1) TWINKLE - 25 stars, slow drift + brightness blink
//   2) FLY     - 25 stars fly outward from center, accelerating
//
// Load spreading:
//   - 5 stars per frame, 5 phases -> each star updated every 5 frames
//   - erase on line 4 (pre), move+draw on line 5 (post)
//   - deferred clear: 4 rows per frame -> 13 frames
//   - staged init: 5 stars per frame -> 5 frames
//   - static UI on its own frame after init
// ============================================================
#include <RA4M1_VGA_Text.h>

#define DEMO_MODE         RA4M1_VGA_Text::TEXT_64x50
#define STAR_COUNT        25
#define STARS_PER_FRAME   5
#define SCENE_FRAMES      1200
#define SCENE_TWINKLE     0
#define SCENE_FLY         1
#define SCENE_COUNT       2

#define FLY_CX            32
#define FLY_CY            24
#define FLY_TOP           3
#define FLY_BOTTOM        46
#define FLY_LEFT          0
#define FLY_RIGHT         63

RA4M1_VGA_Text vga;

static uint16_t _rng_state = 0xACE1;
static uint8_t  _scene = SCENE_TWINKLE;
static uint32_t _scene_start = 0;
static uint8_t  _clear_pending = 0;
static uint8_t  _clear_row = 0;
static uint8_t  _init_pending = 0;
static uint8_t  _init_star = 0;
static uint8_t  _ui_pending = 0;

static uint16_t rng() {
    _rng_state ^= _rng_state << 7;
    _rng_state ^= _rng_state >> 9;
    _rng_state ^= _rng_state << 8;
    return _rng_state;
}

static char brightness_char(uint8_t b) {
    if (b == 0) return '.';
    if (b == 1) return '*';
    return (char)0xFE;
}

// ------------------------------------------------------------
// TWINKLE
// ------------------------------------------------------------
struct StarTw {
    int16_t x, y;
    int8_t  vx, vy;
    uint8_t bright;
    uint8_t timer;
    int16_t ax, ay;
};

static StarTw _tw[STAR_COUNT];

static void twinkle_init_one(uint8_t i) {
    uint16_t r = rng();
    _tw[i].x = (int16_t)(r & 63u);
    _tw[i].y = FLY_TOP + (int16_t)((r >> 6) % (FLY_BOTTOM - FLY_TOP));
    _tw[i].vx = (int8_t)((rng() & 7u) - 3);
    _tw[i].vy = (int8_t)((rng() & 7u) - 3);
    _tw[i].bright = (uint8_t)(rng() % 3u);
    _tw[i].timer = 30 + (uint8_t)(rng() % 60u);
    _tw[i].ax = 0;
    _tw[i].ay = 0;
}

static void twinkle_init_all() {
    for (uint8_t i = 0; i < STAR_COUNT; i++) twinkle_init_one(i);
}

static void twinkle_pre() {
    uint8_t phase = vga.frameCount() % 5;
    uint8_t s = phase * STARS_PER_FRAME;
    for (uint8_t i = s; i < s + STARS_PER_FRAME; i++) {
        vga.setChar(_tw[i].x, _tw[i].y, ' ');
    }
}

static void twinkle_post() {
    uint8_t phase = vga.frameCount() % 5;
    uint8_t s = phase * STARS_PER_FRAME;

    for (uint8_t i = s; i < s + STARS_PER_FRAME; i++) {
        StarTw *t = &_tw[i];
        t->ax += t->vx;
        t->ay += t->vy;
        if (t->ax >= 10 || t->ax <= -10) { t->x += (t->ax > 0 ? 1 : -1); t->ax = 0; }
        if (t->ay >= 10 || t->ay <= -10) { t->y += (t->ay > 0 ? 1 : -1); t->ay = 0; }
        if (t->x < 0)  t->x = 63;
        if (t->x > 63) t->x = 0;
        if (t->y < FLY_TOP)    t->y = FLY_BOTTOM;
        if (t->y > FLY_BOTTOM) t->y = FLY_TOP;
        if (--t->timer == 0) {
            t->bright = (uint8_t)(rng() % 3u);
            t->timer = 30 + (uint8_t)(rng() % 60u);
        }
        vga.setChar(t->x, t->y, brightness_char(t->bright));
    }
}

// ------------------------------------------------------------
// FLY (Windows 98 style)
// ------------------------------------------------------------
struct StarFly {
    int16_t ax, ay;
    int8_t  dx, dy;
    uint8_t accel_timer;
    uint8_t bright;
};

static StarFly _fly[STAR_COUNT];

static void fly_init_one(uint8_t i) {
    uint16_t r = rng();
    int16_t ox = (int16_t)((r & 3u) - 1);
    int16_t oy = (int16_t)(((r >> 2) & 3u) - 1);
    _fly[i].ax = ox;
    _fly[i].ay = oy;
    int8_t dx = (int8_t)(((r >> 4) & 3u) + 1);
    int8_t dy = (int8_t)(((r >> 6) & 3u) + 1);
    if (ox < 0) dx = -dx;
    if (oy < 0) dy = -dy;
    _fly[i].dx = dx;
    _fly[i].dy = dy;
    _fly[i].accel_timer = 20 + (uint8_t)(rng() & 31u);
    _fly[i].bright = 0;
}

static void fly_init_all() {
    for (uint8_t i = 0; i < STAR_COUNT; i++) fly_init_one(i);
}

static void fly_pre() {
    uint8_t phase = vga.frameCount() % 5;
    uint8_t s = phase * STARS_PER_FRAME;

    for (uint8_t i = s; i < s + STARS_PER_FRAME; i++) {
        int16_t x = FLY_CX + (_fly[i].ax >> 2);
        int16_t y = FLY_CY + (_fly[i].ay >> 2);
        if (x >= FLY_LEFT && x <= FLY_RIGHT && y >= FLY_TOP && y <= FLY_BOTTOM) {
            vga.setChar(x, y, ' ');
        }
    }
}

static void fly_post() {
    uint8_t phase = vga.frameCount() % 5;
    uint8_t s = phase * STARS_PER_FRAME;

    for (uint8_t i = s; i < s + STARS_PER_FRAME; i++) {
        StarFly *f = &_fly[i];
        f->ax += f->dx;
        f->ay += f->dy;
        int16_t x = FLY_CX + (f->ax >> 2);
        int16_t y = FLY_CY + (f->ay >> 2);

        if (x < FLY_LEFT || x > FLY_RIGHT || y < FLY_TOP || y > FLY_BOTTOM) {
            fly_init_one(i);
            continue;
        }

        if (--f->accel_timer == 0) {
            f->accel_timer = 30;
            if (f->dx > -16 && f->dx < 16) f->dx <<= 1;
            if (f->dy > -16 && f->dy < 16) f->dy <<= 1;
        }

        int16_t d = (f->ax < 0 ? -f->ax : f->ax) + (f->ay < 0 ? -f->ay : f->ay);
        if (d > 40)      f->bright = 2;
        else if (d > 15) f->bright = 1;
        else             f->bright = 0;

        vga.setChar(x, y, brightness_char(f->bright));
    }
}

// ------------------------------------------------------------
// Static UI: drawn once per scene, never in the hot path
// ------------------------------------------------------------
static void put_line(uint8_t row, const char *s) {
    char *line = vga.getLine(row);
    if (!line) return;
    uint8_t i = 0;
    while (*s && i < 64) line[i++] = *s++;
    while (i < 64) line[i++] = ' ';
}

static void draw_static_ui() {
    put_line(0, _scene == SCENE_TWINKLE
        ? "STARFIELD v1.2.1 - TWINKLE (drift+blink)"
        : "STARFIELD v1.2.1 - FLY (Windows 98 style)");
    char *l = vga.getLine(1);
    if (l) { for (uint8_t c = 0; c < 64; c++) l[c] = (char)0xC4; }
    put_line(2, _scene == SCENE_TWINKLE
        ? "25 stars, 5/frame, 5 phases"
        : "25 stars fly outward from center");
    l = vga.getLine(47);
    if (l) { for (uint8_t c = 0; c < 64; c++) l[c] = (char)0xC4; }
    put_line(48, "auto-switch every 20s");
}

// ------------------------------------------------------------
// Dispatch
// ------------------------------------------------------------
static void dispatch_pre() {
    if (_clear_pending || _init_pending || _ui_pending) return;
    if (_scene == SCENE_TWINKLE) twinkle_pre();
    else fly_pre();
}

static void dispatch_post() {
    if (_ui_pending) {
        _ui_pending = 0;
        draw_static_ui();
        return;
    }

    if (_init_pending) {
        uint8_t e = _init_star + STARS_PER_FRAME;
        if (e > STAR_COUNT) e = STAR_COUNT;
        for (uint8_t i = _init_star; i < e; i++) {
            if (_scene == SCENE_TWINKLE) twinkle_init_one(i);
            else fly_init_one(i);
        }
        _init_star = e;
        if (_init_star >= STAR_COUNT) {
            _init_pending = 0;
            _init_star = 0;
            _ui_pending = 1;
        }
        return;
    }

    if (_clear_pending) {
        for (uint8_t i = 0; i < 4 && _clear_row < 50; i++) {
            char *line = vga.getLine(_clear_row);
            if (line) memset(line, ' ', 64);
            _clear_row++;
        }
        if (_clear_row >= 50) {
            _clear_pending = 0;
            _clear_row = 0;
            _init_pending = 1;
            _init_star = 0;
        }
        return;
    }

    if (_scene == SCENE_TWINKLE) twinkle_post();
    else fly_post();

    uint32_t fc = vga.frameCount();
    if (fc - _scene_start >= SCENE_FRAMES) {
        _scene_start = fc;
        _scene = (_scene + 1) % SCENE_COUNT;
        _clear_pending = 1;
        _clear_row = 0;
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

    _rng_state = (uint16_t)(DWT->CYCCNT & 0xFFFF);
    if (_rng_state == 0) _rng_state = 0xACE1;

    vga.clear();
    vga.setCursorType(RA4M1_VGA_Text::CURSOR_NONE);

    _scene = SCENE_TWINKLE;
    _scene_start = 0;
    _clear_pending = 0;
    _clear_row = 0;
    _init_pending = 0;
    _init_star = 0;
    _ui_pending = 0;

    twinkle_init_all();
    draw_static_ui();

    vga.setUserCallbackPre(dispatch_pre);
    vga.setUserCallback(dispatch_post);
}

void loop() { vga.run(); }