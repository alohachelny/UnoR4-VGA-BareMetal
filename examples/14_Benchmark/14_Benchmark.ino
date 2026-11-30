// ============================================================
// RA4M1_VGA_Text - Benchmark v3.1
// Synthetic integer / FPU / memory benchmark + retro reference.
//
// All tests run in setup() BEFORE vga.run():
//   - no per-line time limit (video is not scanning yet)
//   - interrupts already disabled by begin()
//   - DWT->CYCCNT running (initialised in begin())
//
// Reports GROSS cyc/op: cost of the operation inside a real loop,
// loop overhead included. An empty-loop baseline is measured too
// (raw block) so the reader can estimate the overhead separately.
//
// v3.1 vs v3:
//   - live Fr field written at the correct column (5, not 6)
//   - column header aligned with show_op()
//   - rounding instead of truncation in show_op()
//
// Reference values measured on Arduino Uno R4 Minima (RA4M1 @ 48 MHz):
//   empty loop      3.00 cyc/iteration
//   INT add         2.00 cyc/op    24.0 Mops/s
//   INT div big    16.00 cyc/op     3.0 Mops/s
//   INT div small  10.73 cyc/op     4.5 Mops/s
//   FP mul          2.50 cyc/op    19.2 Mops/s
//   FP div         15.00 cyc/op     3.2 Mops/s
//   memcpy 3200 aligned    467 us
//   memcpy 3200 unaligned 4671 us   (10x slower!)
//   memset 3200 aligned    400 us
//   Fr (free frame time, bare core) = 67%
//
// IMPORTANT: these are PEAK SYNTHETIC numbers. With video running,
// user code gets ~3000 cycles/frame (0.4% of the frame).
// ============================================================
#include <RA4M1_VGA_Text.h>

RA4M1_VGA_Text vga;

#define OPS_FAST    500000UL
#define OPS_SLOW    100000UL
#define MEM_REPEAT  200UL
#define MEM_SIZE    3200UL

// Keep the float accumulator in an FPU register across the asm barrier.
// If "+w" ever fails to compile, change to "+r" - but then the float
// results include FPU<->core register moves and are no longer comparable.
#define KEEPF(x)  asm volatile("" : "+w"(x))

static volatile uint32_t sink_u;
static volatile float    sink_f;

// Both arrays 4-byte aligned; misalignment is forced by a +1 offset.
static uint8_t mem_a[MEM_SIZE + 4] __attribute__((aligned(4)));
static uint8_t mem_b[MEM_SIZE + 4] __attribute__((aligned(4)));

// ------------------------------------------------------------
// Empty loop: pure overhead, no nops
// ------------------------------------------------------------
static uint32_t bench_loop(uint32_t iters) {
    uint32_t i;
    uint32_t t0 = DWT->CYCCNT;
    for (i = 0; i < iters; i++) { asm volatile(""); }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = i;
    return t1 - t0;
}

// ------------------------------------------------------------
// Integer ops written in asm: the compiler cannot fold them away
// ------------------------------------------------------------
static uint32_t bench_int_add() {
    uint32_t a = 12345;
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < OPS_FAST / 4; i++) {
        asm volatile("add %0,%0,#7\n\tadd %0,%0,#7\n\t"
                     "add %0,%0,#7\n\tadd %0,%0,#7"
                     : "+r"(a) :: "cc");
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = a;
    return t1 - t0;
}

// Large dividend: bit31 set -> worst-case UDIV
static uint32_t bench_div_big() {
    uint32_t a = 0x80000000UL, d = 7, r = 0;
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < OPS_SLOW; i++) {
        asm volatile("udiv %0,%1,%2" : "=r"(r) : "r"(a), "r"(d));
        a += 1; asm volatile("" : "+r"(a));
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = r;
    return t1 - t0;
}

// Small dividend: early termination expected
static uint32_t bench_div_small() {
    uint32_t a = 1, d = 7, r = 0;
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < OPS_SLOW; i++) {
        asm volatile("udiv %0,%1,%2" : "=r"(r) : "r"(a), "r"(d));
        a = (a & 0xFF) + 1; asm volatile("" : "+r"(a));
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = r;
    return t1 - t0;
}

// ------------------------------------------------------------
// FPU: dependent chain -> latency-bound, not pure throughput
// ------------------------------------------------------------
static uint32_t bench_fp_mul() {
    float f = 1.0001f;
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < OPS_FAST / 4; i++) {
        f *= 1.0000001f; KEEPF(f);
        f *= 1.0000001f; KEEPF(f);
        f *= 1.0000001f; KEEPF(f);
        f *= 1.0000001f; KEEPF(f);
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_f = f;
    return t1 - t0;
}

static uint32_t bench_fp_div() {
    float f = 1000000.0f;
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < OPS_SLOW; i++) { f /= 1.0000001f; KEEPF(f); }
    uint32_t t1 = DWT->CYCCNT;
    sink_f = f;
    return t1 - t0;
}

// ------------------------------------------------------------
// Memory: memcpy and memset. clear()/fillScreen() use memset.
// ------------------------------------------------------------
static uint32_t bench_copy(uint8_t *dst, const uint8_t *src) {
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < MEM_REPEAT; i++) {
        memcpy(dst, src, MEM_SIZE);
        asm volatile("" ::: "memory");
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = dst[0];
    return t1 - t0;
}

static uint32_t bench_set(uint8_t *dst) {
    uint32_t t0 = DWT->CYCCNT;
    for (uint32_t i = 0; i < MEM_REPEAT; i++) {
        memset(dst, 0x20, MEM_SIZE);
        asm volatile("" ::: "memory");
    }
    uint32_t t1 = DWT->CYCCNT;
    sink_u = dst[0];
    return t1 - t0;
}

// ------------------------------------------------------------
// Output helpers
// ------------------------------------------------------------
static void put_line(uint8_t row, const char *s) {
    char *l = vga.getLine(row);
    if (!l) return;
    uint8_t i = 0;
    while (s[i] && i < 64) { l[i] = s[i]; i++; }
    while (i < 64) l[i++] = ' ';
}

static void rule(uint8_t row) {
    char *l = vga.getLine(row);
    if (l) for (uint8_t c = 0; c < 64; c++) l[c] = (char)0xC4;
}

// name at 0, cyc/op at 12, Mops/s at 22 (rounded, not truncated)
static void show_op(uint8_t row, const char *name, uint32_t cyc, uint32_t ops) {
    uint32_t g = (uint32_t)(((uint64_t)cyc * 100u + ops / 2u) / ops);
    uint32_t m = (uint32_t)(((uint64_t)ops * 480u + cyc / 2u) / cyc);
    if (g == 0) g = 1;
    vga.printAt(0, row, name);
    vga.printfAt(12, row, "%3u.%02u", g / 100u, g % 100u);
    vga.printfAt(22, row, "%2u.%u",   m / 10u,  m % 10u);
}

static void show_mem(uint8_t row, const char *name, uint32_t cyc) {
    uint32_t us10 = (uint32_t)(((uint64_t)cyc * 10u) / (48u * MEM_REPEAT));
    vga.printAt(0, row, name);
    vga.printfAt(20, row, "%u.%u us", us10 / 10u, us10 % 10u);
}

// ------------------------------------------------------------
// Live Fr / PK: direct digit writes only (05_ApiInfo pattern).
// Row 17 layout: "  Fr=00   PK=000"
//                 index 5,6 = Fr digits; 13,14,15 = PK digits
// ------------------------------------------------------------
static void wr2(uint8_t x, uint8_t y, uint8_t v) {
    char *l = vga.getLine(y); if (!l) return;
    if (v > 99) v = 99;
    l[x] = '0' + (v / 10); l[x + 1] = '0' + (v % 10);
}

static void wr3(uint8_t x, uint8_t y, uint16_t v) {
    char *l = vga.getLine(y); if (!l) return;
    if (v > 999) v = 999;
    l[x] = '0' + (v / 100); l[x + 1] = '0' + ((v / 10) % 10); l[x + 2] = '0' + (v % 10);
}

void user_logic() {
    uint32_t fc = vga.frameCount();
    if ((fc % 120) < 4) return;      // library builds status on these frames
    if ((fc % 30) != 0) return;
    wr2(5, 17, vga.getCpuFree());
    wr3(13, 17, vga.getCpuPeakLine());
}

// ------------------------------------------------------------
void setup() {
    if (!vga.begin(RA4M1_VGA_Text::TEXT_64x50)) {
        pinMode(LED_BUILTIN, OUTPUT);
        while (1) { digitalWrite(LED_BUILTIN, HIGH); delay(200);
                    digitalWrite(LED_BUILTIN, LOW);  delay(200); }
    }
    vga.clear();
    vga.setCursorType(RA4M1_VGA_Text::CURSOR_NONE);
    for (uint32_t i = 0; i < MEM_SIZE + 4; i++) mem_a[i] = (uint8_t)i;

    // ---- run tests (video not scanning yet, no time limit) ----
    uint32_t lp4 = bench_loop(OPS_FAST / 4);
    uint32_t lp1 = bench_loop(OPS_SLOW);
    uint32_t add = bench_int_add();
    uint32_t dvb = bench_div_big();
    uint32_t dvs = bench_div_small();
    uint32_t fmu = bench_fp_mul();
    uint32_t fdi = bench_fp_div();
    uint32_t mal = bench_copy(mem_b, mem_a);          // aligned
    uint32_t mun = bench_copy(mem_b + 1, mem_a + 1);  // unaligned
    uint32_t mst = bench_set(mem_b);

    // ---- results ----
    put_line(0, "RA4M1 BENCHMARK v3.1");
    rule(1);
    put_line(2, "Cortex-M4 48 MHz, FPU single precision");
    put_line(3, "gross cyc/op, loop overhead included");
    rule(4);
    put_line(5, "TEST        cyc/op    Mops/s");
    show_op(6,  "INT add",     add, OPS_FAST);
    show_op(7,  "INT div big", dvb, OPS_SLOW);
    show_op(8,  "INT div sml", dvs, OPS_SLOW);
    show_op(9,  "FP mul",      fmu, OPS_FAST);
    show_op(10, "FP div",      fdi, OPS_SLOW);
    rule(11);
    show_mem(12, "memcpy aligned:",   mal);
    show_mem(13, "memcpy unaligned:", mun);
    show_mem(14, "memset aligned:",   mst);
    rule(15);
    put_line(16, "Live:");
    put_line(17, "  Fr=00   PK=000");
    rule(18);
    put_line(19, "Retro reference (approximate MIPS):");
    put_line(20, " ZX Spectrum  Z80     3.5 MHz  ~0.5");
    put_line(21, " PC XT        8088    4.77 MHz ~0.3");
    put_line(22, " PC 286 AT    80286   6 MHz    ~0.9");
    put_line(23, " Amiga 500    68000   7 MHz    ~1.0");
    put_line(24, " Atari ST     68000   8 MHz    ~1.1");
    rule(25);
    put_line(26, "SYNTHETIC vs REAL:");
    put_line(27, " Above = peak, video stopped.");
    put_line(28, " With video: ~3000 cyc/frame = 0.4%.");
    rule(29);
    put_line(30, "Raw cycles (report these):");
    vga.printfAt(1, 31, "lp4  %lu  lp1  %lu",
                 (unsigned long)lp4, (unsigned long)lp1);
    vga.printfAt(1, 32, "add  %lu  dvb  %lu",
                 (unsigned long)add, (unsigned long)dvb);
    vga.printfAt(1, 33, "dvs  %lu  fmu  %lu",
                 (unsigned long)dvs, (unsigned long)fmu);
    vga.printfAt(1, 34, "fdi  %lu", (unsigned long)fdi);
    vga.printfAt(1, 35, "mal  %lu  mun  %lu",
                 (unsigned long)mal, (unsigned long)mun);
    vga.printfAt(1, 36, "mst  %lu", (unsigned long)mst);
    rule(37);
    put_line(38, "INT ops in asm, not foldable.");
    put_line(39, "UDIV divisor in register.");
    put_line(40, "Alignment: use aligned(4) buffers.");
    put_line(48, "Benchmark done. Video running.");

    vga.setUserCallback(user_logic);
}

void loop() { vga.run(); }