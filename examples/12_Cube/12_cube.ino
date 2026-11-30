// ============================================================
// RA4M1_VGA_Text — 3D Wireframe Cube v1.0
// Demonstrates: direct buffer access via getTextBufferPtr,
// setUserCallbackPre (erase on line 4) / setUserCallback
// (draw on line 5), integer 3D projection with a 256-entry
// sine table, and Bresenham line drawing.
// One edge drawn per frame, 12 frames per full cube cycle.
// ============================================================
#include <RA4M1_VGA_Text.h>
#include <math.h>
#include <string.h>

RA4M1_VGA_Text vga;

#define FW 64
#define FH 50
#define CX 32
#define CY 24
#define SCALE 450

// Rotation step per 12-frame cycle.
// Lower = smoother rotation, higher = faster.
#define STEPX 1
#define STEPY 2
#define STEPZ 1

static int16_t stab[256];
static char *tb = nullptr;

static uint8_t ax = 0, ay = 0, az = 0;
static int16_t cur_vx[8], cur_vy[8];
static int16_t nxt_vx[8], nxt_vy[8];
static uint8_t edge_idx = 0;

static const int16_t V[8][3] = {
    {-100,-100,-100},{100,-100,-100},{-100,100,-100},{100,100,-100},
    {-100,-100, 100},{100,-100, 100},{-100,100, 100},{100,100, 100}
};

static const uint8_t E[12][2] = {
    {0,1},{1,3},{3,2},{2,0},
    {4,5},{5,7},{7,6},{6,4},
    {0,4},{1,5},{2,6},{3,7}
};

static void make_sintab() {
    for (int i = 0; i < 256; i++) {
        float a = (float)i * 6.2831853f / 256.0f;
        stab[i] = (int16_t)(sinf(a) * 256.0f);
    }
}

static void project(uint8_t anx, uint8_t any, uint8_t anz, int16_t *vx, int16_t *vy) {
    int16_t sx = stab[anx], cx = stab[(uint8_t)(anx + 64)];
    int16_t sy = stab[any], cy = stab[(uint8_t)(any + 64)];
    int16_t sz = stab[anz], cz = stab[(uint8_t)(anz + 64)];

    for (int i = 0; i < 8; i++) {
        int32_t x = V[i][0], y = V[i][1], z = V[i][2];
        int32_t y1 = (y * cx - z * sx) >> 8;
        int32_t z1 = (y * sx + z * cx) >> 8;
        int32_t x2 = (x * cy + z1 * sy) >> 8;
        int32_t z2 = (z1 * cy - x * sy) >> 8;
        int32_t x3 = (x2 * cz - y1 * sz) >> 8;
        int32_t y3 = (x2 * sz + y1 * cz) >> 8;

        int16_t X = CX + (int16_t)((x3 * SCALE) >> 12);
        int16_t Y = CY + (int16_t)((y3 * SCALE) >> 12);

        if (X < 0) X = 0; if (X >= FW) X = FW - 1;
        if (Y < 0) Y = 0; if (Y >= FH) Y = FH - 1;

        vx[i] = X;
        vy[i] = Y;
    }
}

// Fast put: coordinates already clamped in project(),
// shift instead of multiply. This is the main load optimization.
static inline void put(int16_t x, int16_t y, char c) {
    tb[(y << 6) + x] = c;
}

static void bline_draw(int16_t x0, int16_t y0, int16_t x1, int16_t y1, char c) {
    int32_t dx = x1 > x0 ? (int32_t)x1 - x0 : (int32_t)x0 - x1;
    int16_t sx = x0 < x1 ? 1 : -1;
    int32_t dy = y1 > y0 ? (int32_t)y0 - y1 : (int32_t)y1 - y0;
    int16_t sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy;
    int guard = 64;

    for (;;) {
        put(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        if (--guard <= 0) break;
        int32_t e2 = err << 1;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// Line 4: erase the edge at its old position
static void cb_pre() {
    if (!tb) return;
    uint8_t e = edge_idx;
    bline_draw(cur_vx[E[e][0]], cur_vy[E[e][0]],
               cur_vx[E[e][1]], cur_vy[E[e][1]], ' ');
}

// Line 5: draw the edge at its new position, advance the cycle
static void cb_main() {
    if (!tb) return;

    if (edge_idx == 0) {
        ax += STEPX; ay += STEPY; az += STEPZ;
        project(ax, ay, az, nxt_vx, nxt_vy);
    }

    uint8_t e = edge_idx;
    bline_draw(nxt_vx[E[e][0]], nxt_vy[E[e][0]],
               nxt_vx[E[e][1]], nxt_vy[E[e][1]], '*');

    edge_idx++;
    if (edge_idx >= 12) {
        edge_idx = 0;
        memcpy(cur_vx, nxt_vx, sizeof(cur_vx));
        memcpy(cur_vy, nxt_vy, sizeof(cur_vy));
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
    vga.setCursorType(RA4M1_VGA_Text::CURSOR_NONE);
    vga.drawBox(0, 0, FW, FH, RA4M1_VGA_Text::BOX_SINGLE);
    vga.printfAt(2, 1, "CUBE 450 SMOOTH");

    make_sintab();
    tb = vga.getTextBufferPtr();

    // Initial cube drawn entirely in setup (no time limit there)
    project(ax, ay, az, cur_vx, cur_vy);
    memcpy(nxt_vx, cur_vx, sizeof(nxt_vx));
    memcpy(nxt_vy, cur_vy, sizeof(nxt_vy));

    if (tb) {
        for (int e = 0; e < 12; e++) {
            bline_draw(cur_vx[E[e][0]], cur_vy[E[e][0]],
                       cur_vx[E[e][1]], cur_vy[E[e][1]], '*');
        }
    }

    edge_idx = 0;

    vga.setUserCallbackPre(cb_pre);
    vga.setUserCallback(cb_main);
}

void loop() { vga.run(); }