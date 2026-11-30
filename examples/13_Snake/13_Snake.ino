// ============================================================
// RA4M1_VGA_Text — Snake v1.6 (autoplay + O(1) grid + phase split)
// v1.6:
//   - grid[FIELD_H][FIELD_W] occupancy map for O(1) collision & food checks
//   - autopilot() runs on frame TICK_FRAMES - 1, snake step on TICK_FRAMES
//   - removed O(N) body scans and 50*N food search loops
// v1.5:
//   - AUTOPLAY = 1: greedy pilot with jitter, plays by itself,
//     may crash, restarts automatically
//   - ring_next() instead of % FIELD_CELLS (10x faster)
//   - update_hud_partial() skips status-bar frames
//   - AUTOPLAY = 0: manual control (D4=< D5=> D7=RST)
// ============================================================
#include <RA4M1_VGA_Text.h>
#include <string.h>

#define DEMO_MODE  RA4M1_VGA_Text::TEXT_64x50
#define AUTOPLAY   1

#define BTN_LEFT   4
#define BTN_RIGHT  5
#define BTN_RESET  7

#define FIELD_W    60
#define FIELD_H    30
#define FIELD_X    2
#define FIELD_Y    3
#define FIELD_CELLS (FIELD_W * FIELD_H)

#define TICK_FRAMES   6
#define GAMEOVER_FRAMES 60
#define WAIT_START_FRAMES 120

enum CellType : uint8_t {
    CELL_EMPTY = 0,
    CELL_SNAKE = 1,
    CELL_FOOD  = 2
};

RA4M1_VGA_Text vga;

static uint16_t snake[FIELD_CELLS];
static uint8_t  grid[FIELD_H][FIELD_W];
static uint16_t snake_len, snake_head, snake_tail;
static int8_t   dir_x, dir_y;
static int8_t   pend_x, pend_y;
static uint8_t  food_x, food_y;
static uint16_t score, high_score;
static bool     game_over;
static uint16_t game_over_frames;
static uint16_t tick_counter;
static uint16_t rng_state;
#if !AUTOPLAY
static bool     restart_last = true;
#endif
static uint8_t  hud_phase = 0;
static uint8_t  hud_init_pending = 0;
static bool     waiting_start = true;
static uint16_t wait_start_counter = 0;

// ------------------------------------------------------------
// Helpers
// ------------------------------------------------------------
static inline uint16_t pack(uint8_t x, uint8_t y) { return ((uint16_t)x << 8) | y; }
static inline uint8_t  get_x(uint16_t p) { return (uint8_t)(p >> 8); }
static inline uint8_t  get_y(uint16_t p) { return (uint8_t)(p & 0xFF); }

// Ring buffer: advance index without division
static inline uint16_t ring_next(uint16_t i) {
    i++;
    if (i >= FIELD_CELLS) i -= FIELD_CELLS;
    return i;
}

static uint16_t rng() {
    rng_state ^= rng_state << 7;
    rng_state ^= rng_state >> 9;
    rng_state ^= rng_state << 8;
    return rng_state;
}

static void put_num(uint8_t x, uint8_t y, uint16_t v, uint8_t min_digits) {
    char b[6]; uint8_t n = 0;
    if (v == 0) b[n++] = '0';
    else {
        char t[6]; uint8_t m = 0;
        while (v > 0 && m < 6) { t[m++] = '0' + (v % 10); v /= 10; }
        while (m > 0) b[n++] = t[--m];
    }
    while (n < min_digits) {
        for (int8_t i = n; i > 0; i--) b[i] = b[i-1];
        b[0] = '0'; n++;
    }
    for (uint8_t i = 0; i < n; i++) vga.setChar(x + i, y, b[i]);
}

// HUD drawn in 3 slices. Skip if on status-bar frame.
static void update_hud_partial() {
    uint32_t fc = vga.frameCount();
    if ((fc % 120) < 4) return;   // don't collide with status build

    switch (hud_phase) {
        case 0:
            for (uint8_t i = 0; i < 5; i++) vga.setChar(i, 0, "SNAKE"[i]);
            for (uint8_t i = 0; i < 6; i++) vga.setChar(8 + i, 0, "Score:"[i]);
            break;
        case 1:
            put_num(15, 0, score, 4);
            break;
        case 2:
            for (uint8_t i = 0; i < 5; i++) vga.setChar(30 + i, 0, "Best:"[i]);
            put_num(36, 0, high_score, 4);
            break;
    }
    hud_phase = (hud_phase + 1) % 3;
}

static void draw_border() {
    uint8_t x0 = FIELD_X - 1, y0 = FIELD_Y - 1;
    uint8_t x1 = FIELD_X + FIELD_W, y1 = FIELD_Y + FIELD_H;
    vga.setChar(x0, y0, 0xC9); vga.setChar(x1, y0, 0xBB);
    vga.setChar(x0, y1, 0xC8); vga.setChar(x1, y1, 0xBC);
    for (uint8_t x = x0 + 1; x < x1; x++) {
        vga.setChar(x, y0, 0xCD); vga.setChar(x, y1, 0xCD);
    }
    for (uint8_t y = y0 + 1; y < y1; y++) {
        vga.setChar(x0, y, 0xBA); vga.setChar(x1, y, 0xBA);
    }
}

static void spawn_food() {
    for (uint16_t a = 0; a < 50; a++) {
        uint8_t fx = FIELD_X + (rng() % FIELD_W);
        uint8_t fy = FIELD_Y + (rng() % FIELD_H);
        uint8_t gx = fx - FIELD_X;
        uint8_t gy = fy - FIELD_Y;
        if (grid[gy][gx] == CELL_EMPTY) {
            grid[gy][gx] = CELL_FOOD;
            food_x = fx; food_y = fy;
            vga.setChar(fx, fy, '*');
            return;
        }
    }
    game_over = true;
}

static void reset_game() {
    vga.clear();
    memset(grid, CELL_EMPTY, sizeof(grid));
#if AUTOPLAY
    for (uint8_t i = 0; i < 8; i++) vga.setChar(i, 1, "AUTOPLAY"[i]);
#else
    for (uint8_t i = 0; i < 16; i++) vga.setChar(i, 1, "D4=< D5=> D7=RST"[i]);
#endif
    draw_border();

    snake_tail = 0;
    snake[0] = pack(FIELD_X + FIELD_W / 2 - 2, FIELD_Y + FIELD_H / 2);
    snake[1] = pack(FIELD_X + FIELD_W / 2 - 1, FIELD_Y + FIELD_H / 2);
    snake[2] = pack(FIELD_X + FIELD_W / 2,     FIELD_Y + FIELD_H / 2);
    snake_head = 2;
    snake_len = 3;

    dir_x = 1; dir_y = 0;
    pend_x = 1; pend_y = 0;
    score = 0;
    game_over = false;
    game_over_frames = 0;
    tick_counter = 0;
#if !AUTOPLAY
    restart_last = true;
#endif

    uint16_t idx = snake_tail;
    for (uint16_t i = 0; i < snake_len; i++) {
        uint16_t p = snake[idx];
        uint8_t sx = get_x(p);
        uint8_t sy = get_y(p);
        grid[sy - FIELD_Y][sx - FIELD_X] = CELL_SNAKE;
        vga.setChar(sx, sy, 0xB0);
        idx = ring_next(idx);
    }
    spawn_food();

    const char *rdy = "READY!";
    for (uint8_t i = 0; rdy[i]; i++) vga.setChar(28 + i, 17, rdy[i]);
    waiting_start = true;
    wait_start_counter = 0;
    hud_phase = 0;
    hud_init_pending = 3;
}

// ------------------------------------------------------------
// Autopilot: greedy toward food, avoid walls and body.
// Jitter breaks ties so the snake does not lock into a loop.
// If all three directions are unsafe it keeps course and dies.
// ------------------------------------------------------------
#if AUTOPLAY
static bool auto_safe(int8_t x, int8_t y) {
    if (x < FIELD_X || x >= FIELD_X + FIELD_W ||
        y < FIELD_Y || y >= FIELD_Y + FIELD_H) return false;
    return grid[(uint8_t)y - FIELD_Y][(uint8_t)x - FIELD_X] != CELL_SNAKE;
}

static void autopilot() {
    uint8_t hx = get_x(snake[snake_head]);
    uint8_t hy = get_y(snake[snake_head]);

    // straight, turn one way, turn the other way (no reverse)
    int8_t cx[3] = { dir_x, (int8_t)dir_y,  (int8_t)-dir_y };
    int8_t cy[3] = { dir_y, (int8_t)-dir_x, (int8_t)dir_x  };

    int8_t  best   = -1;
    int16_t best_d = 32767;

    for (uint8_t i = 0; i < 3; i++) {
        int8_t nx = (int8_t)hx + cx[i];
        int8_t ny = (int8_t)hy + cy[i];
        if (!auto_safe(nx, ny)) continue;
        int16_t d = (int16_t)(abs((int)food_x - (int)nx) +
                              abs((int)food_y - (int)ny));
        d += (int16_t)(rng() & 3);
        if (d < best_d) { best_d = d; best = (int8_t)i; }
    }
    if (best >= 0) { pend_x = cx[best]; pend_y = cy[best]; }
}
#endif

static void update_snake() {
    if (pend_x != -dir_x || pend_y != -dir_y) {
        dir_x = pend_x; dir_y = pend_y;
    }

    uint8_t hx = get_x(snake[snake_head]), hy = get_y(snake[snake_head]);
    int8_t nx = (int8_t)hx + dir_x, ny = (int8_t)hy + dir_y;

    if (nx < FIELD_X || nx >= FIELD_X + FIELD_W ||
        ny < FIELD_Y || ny >= FIELD_Y + FIELD_H) {
        game_over = true; return;
    }

    uint8_t gx = (uint8_t)nx - FIELD_X;
    uint8_t gy = (uint8_t)ny - FIELD_Y;
    bool ate = (nx == food_x && ny == food_y);

    uint16_t tp = snake[snake_tail];
    uint8_t tx = get_x(tp);
    uint8_t ty = get_y(tp);

    // If not eating, tail cell frees up before checking collision with new head
    if (!ate) {
        grid[ty - FIELD_Y][tx - FIELD_X] = CELL_EMPTY;
        vga.setChar(tx, ty, ' ');
        snake_tail = ring_next(snake_tail);
    }

    if (grid[gy][gx] == CELL_SNAKE) {
        game_over = true;
        return;
    }

    snake_head = ring_next(snake_head);
    snake[snake_head] = pack((uint8_t)nx, (uint8_t)ny);
    grid[gy][gx] = CELL_SNAKE;
    vga.setChar(nx, ny, 0xB0);

    if (ate) {
        if (snake_len < FIELD_CELLS) snake_len++;
        score += 10;
        if (score > high_score) high_score = score;
        if (snake_len >= FIELD_CELLS) { game_over = true; return; }
        spawn_food();
        update_hud_partial();
    }
}

static void draw_gameover() {
    uint8_t row = FIELD_Y + FIELD_H / 2;
    const char *m = "  GAME OVER  ";
    for (uint8_t i = 0; m[i]; i++) vga.setChar(20 + i, row, m[i]);
#if AUTOPLAY
    const char *s = " AUTO RESTART ";
#else
    const char *s = "D7 = RESTART";
#endif
    for (uint8_t i = 0; s[i]; i++) vga.setChar(20 + i, row + 1, s[i]);
}

void user_logic() {
    // Slice 1: HUD build, one part per frame
    if (hud_init_pending > 0) {
        update_hud_partial();
        hud_init_pending--;
        return;
    }

    // Slice 2: "READY!" pause
    if (waiting_start) {
        if (++wait_start_counter >= WAIT_START_FRAMES) {
            waiting_start = false;
            wait_start_counter = 0;
            for (uint8_t i = 0; i < 7; i++) vga.setChar(28 + i, 17, ' ');
        }
        return;
    }

    if (game_over) {
        if (game_over_frames < GAMEOVER_FRAMES) { game_over_frames++; return; }
#if AUTOPLAY
        reset_game();
#else
        bool cur = (digitalRead(BTN_RESET) == LOW);
        if (cur && !restart_last) { reset_game(); return; }
        restart_last = cur;
#endif
        return;
    }

#if !AUTOPLAY
    static bool last_l = false, last_r = false;
    bool l = (digitalRead(BTN_LEFT) == LOW);
    bool r = (digitalRead(BTN_RIGHT) == LOW);
    if (l && !last_l) {
        int8_t tx = dir_y, ty = -dir_x;
        if (tx != -dir_x || ty != -dir_y) { pend_x = tx; pend_y = ty; }
    }
    if (r && !last_r) {
        int8_t tx = -dir_y, ty = dir_x;
        if (tx != -dir_x || ty != -dir_y) { pend_x = tx; pend_y = ty; }
    }
    last_l = l; last_r = r;
#endif

    tick_counter++;
#if AUTOPLAY
    if (tick_counter == TICK_FRAMES - 1) {
        autopilot();
        return;
    }
#endif
    if (tick_counter >= TICK_FRAMES) {
        tick_counter = 0;
        update_snake();
        if (game_over) draw_gameover();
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
#if !AUTOPLAY
    pinMode(BTN_LEFT,  INPUT_PULLUP);
    pinMode(BTN_RIGHT, INPUT_PULLUP);
    pinMode(BTN_RESET, INPUT_PULLUP);
#endif

    rng_state = (uint16_t)(DWT->CYCCNT & 0xFFFF);
    if (rng_state == 0) rng_state = 0xACE1u;
    for (uint8_t i = 0; i < 8; i++) rng();

    reset_game();
    vga.setUserCallback(user_logic);
}

void loop() {
    vga.run();
}