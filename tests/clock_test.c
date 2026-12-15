/* The composition's clock: the picture drawn a line at a time as the client's position passes each
 * line, the H-interrupt handler called on the lines register 10 picks, mdrt_wait_line,
 * mdrt_charge, the HV counter at the position, and a state taken in the middle of the display.
 * The timing rules are the oracle's (the vdptest vector's phases 8 and 9 check them against it);
 * here they are checked through the client's hooks. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "mdrt/mdrt.h"

static uint16_t shown[320 * 240];
static int shown_h;
static void present(void *user, const uint16_t *px, int w, int h, int pitch)
{
    (void)user;
    for (int y = 0; y < h; y++) memcpy(shown + y * 320, px + y * pitch, (size_t)w * 2);
    shown_h = h;
}

/* a console showing the backdrop only (planes of transparent tiles), colour n a different one for
 * each n: red n & 7, green n >> 3 */
static mdrt *console(void)
{
    mdrt_config c = { 0 };
    c.platform = (mdrt_platform){ .present = present };
    mdrt *m = mdrt_new(&c);
    mdrt_vdp *v = mdrt_get_vdp(m);
    static const uint8_t regs[] = { 0x04, 0x44, 0x30, 0x3C, 0x07, 0x6C, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x81, 0x37, 0x00, 0x02, 0x01 };
    for (int r = 0; r < (int)sizeof regs; r++) mdrt_vdp_ctrl16(v, (uint16_t)(0x8000 | r << 8 | regs[r]));
    mdrt_vdp_ctrl32(v, 0xC0000000);
    for (int i = 0; i < 64; i++) mdrt_vdp_data16(v, (uint16_t)((i & 7) << 1 | (i >> 3) << 5));
    return m;
}
static int backdrop(int line) { uint16_t c = shown[line * 320 + 100]; return (c >> 1 & 7) | (c >> 5 & 7) << 3; }   /* the colour a line showed */

static int bands;
static void hint(void *user)
{
    mdrt *m = user;
    mdrt_vdp_ctrl16(mdrt_get_vdp(m), (uint16_t)(0x8700 | ++bands));
}

/* H-interrupts every 8 lines, each setting the backdrop to the next colour: with the clock moved
 * by the client or not */
static void hints(int move)
{
    mdrt *m = console();
    mdrt_vdp *v = mdrt_get_vdp(m);
    mdrt_set_hint(m, hint, m);
    mdrt_vdp_ctrl16(v, 0x8A07);                           /* every 8 lines */
    mdrt_vdp_ctrl16(v, 0x8014);                           /* the H-interrupt on */
    mdrt_vdp_ctrl16(v, 0x8700);
    mdrt_wait_vblank(m);
    mdrt_vblank_end(m);
    mdrt_vdp_ctrl16(v, 0x8700);
    bands = 0;
    if (move) for (int i = 0; i < 100; i++) mdrt_charge(m, 1000);
    mdrt_wait_vblank(m);
    /* the counter: reloaded on line 261, so it runs out on lines 7, 15, 23 ...; the handler's
     * write comes at the start of that line, in its horizontal blank, so the line itself changes */
    int good = 0;
    for (int y = 0; y < 224; y++) good += backdrop(y) == (y + 1) / 8;
    printf("  H-interrupts%s: %d bands, %d of 224 lines as expected\n", move ? " (the clock moved)" : "", bands, good);
    CHECK_EQ(good, 224);
    CHECK_EQ(bands, 28);
    mdrt_free(m);
}

/* the H-interrupt held: with register 10 at 0 and the interrupt off, the counter runs out on each
 * line and the interrupt stays pending; the 68k's mask holds it once register 0 enables it, and it
 * comes as the mask drops, once */
static void held(void)
{
    mdrt *m = console();
    mdrt_vdp *v = mdrt_get_vdp(m);
    mdrt_set_hint(m, hint, m);
    mdrt_vdp_ctrl16(v, 0x8A00);
    mdrt_vdp_ctrl16(v, 0x8004);                           /* the H-interrupt off */
    mdrt_wait_vblank(m);
    mdrt_vblank_end(m);
    bands = 0;
    mdrt_wait_vblank(m);
    CHECK_EQ(bands, 0);
    mdrt_set_hint_masked(m, 1);
    mdrt_vdp_ctrl16(v, 0x8014);                           /* on, in the vertical blank, the mask up */
    mdrt_charge(m, 100);
    CHECK_EQ(bands, 0);
    mdrt_set_hint_masked(m, 0);
    printf("  the H-interrupt held by register 0 and the mask: %d taken as the mask drops\n", bands);
    CHECK_EQ(bands, 1);
    mdrt_vdp_ctrl16(v, 0x8004);
    mdrt_charge(m, 100);
    CHECK_EQ(bands, 1);
    mdrt_free(m);
}

/* plane A's name table changed late in line 100 (3,000 master clocks in): the 2-cell columns the
 * VDP fetches after it, from x = 288, show the new table; the line after it all of them. The
 * tables: tile 1 (colour 1 throughout) in palette 0 at $C000, in palette 1 at $E000 (colour 17). */
static void cut(void)
{
    mdrt *m = console();
    mdrt_vdp *v = mdrt_get_vdp(m);
    mdrt_vdp_ctrl16(v, 0x8405);                           /* plane B at $A000: tile 0, transparent */
    mdrt_vdp_ctrl32(v, 0x40200000);                       /* tile 1 */
    for (int i = 0; i < 16; i++) mdrt_vdp_data16(v, 0x1111);
    mdrt_vdp_ctrl32(v, 0x40000003);                       /* $C000 */
    for (int i = 0; i < 2048; i++) mdrt_vdp_data16(v, 0x0001);
    mdrt_vdp_ctrl32(v, 0x60000003);                       /* $E000 */
    for (int i = 0; i < 2048; i++) mdrt_vdp_data16(v, 0x2001);
    mdrt_wait_vblank(m);
    mdrt_vblank_end(m);
    mdrt_run_until(m, (38 + 100) * 3420 + 3000);
    mdrt_vdp_ctrl16(v, 0x8238);
    mdrt_wait_vblank(m);
    int good = 0;
    for (int y = 0; y < 224; y++)
        for (int x = 0; x < 320; x++) {
            uint16_t c = shown[y * 320 + x];
            int n = (c >> 1 & 7) | (c >> 5 & 7) << 3, want = y < 100 || (y == 100 && x < 288) ? 1 : 17;
            good += n == want;
        }
    printf("  plane A's name table changed in line 100: %d of %d pixels as expected\n", good, 224 * 320);
    CHECK_EQ(good, 224 * 320);
    mdrt_free(m);
}

/* 2-cell vertical scroll: a VSRAM word written in line 100 at 3000 master clocks, after the VDP
 * fetched column 18 (2972) and before column 19 (3100), moves column 19 (x 288-303) from that
 * line on */
static void column_scroll(void)
{
    mdrt *m = console();
    mdrt_vdp *v = mdrt_get_vdp(m);
    mdrt_vdp_ctrl16(v, 0x8405);                           /* plane B at $A000: tile 0, transparent */
    mdrt_vdp_ctrl16(v, 0x8B04);                           /* vertical scroll per 2-cell column */
    mdrt_vdp_ctrl32(v, 0x40200000);                       /* tile 1 */
    for (int i = 0; i < 16; i++) mdrt_vdp_data16(v, 0x1111);
    mdrt_vdp_ctrl32(v, 0x40000003);                       /* plane A at $C000: row 0 colour 1, the rest 17 */
    for (int i = 0; i < 2048; i++) mdrt_vdp_data16(v, i < 64 ? 0x0001 : 0x2001);
    mdrt_wait_vblank(m);
    mdrt_vblank_end(m);
    mdrt_run_until(m, (38 + 100) * 3420 + 3000);
    mdrt_vdp_ctrl32(v, 0x40480010);                       /* VSRAM word 36: column 19, plane A */
    mdrt_vdp_data16(v, 156);                              /* line 100 shows the plane's line 0 */
    mdrt_wait_vblank(m);
    int good = 0;
    for (int y = 0; y < 224; y++)
        for (int x = 0; x < 320; x++) {
            uint16_t c = shown[y * 320 + x];
            int n = (c >> 1 & 7) | (c >> 5 & 7) << 3, want = y < 8 || (y >= 100 && y < 108 && x >= 288 && x < 304) ? 1 : 17;
            good += n == want;
        }
    printf("  a column's vertical scroll changed in line 100: %d of %d pixels as expected\n", good, 224 * 320);
    CHECK_EQ(good, 224 * 320);
    mdrt_free(m);
}

int main(void)
{
    hints(0);
    hints(1);
    held();
    cut();
    column_scroll();

    /* the clock, mdrt_wait_line, mdrt_charge and the HV counter */
    mdrt *m = console();
    mdrt_vdp *v = mdrt_get_vdp(m);
    mdrt_wait_vblank(m);
    mdrt_vblank_end(m);
    CHECK_EQ(mdrt_now(m), 0);
    CHECK_EQ(mdrt_charge(m, 100), 0);
    CHECK_EQ(mdrt_now(m), 700);
    CHECK_EQ(mdrt_wait_line(m, 230), 0);                  /* a line of the vertical blank */
    CHECK_EQ(mdrt_now(m), 6 * 3420);
    CHECK_EQ(mdrt_wait_line(m, 100), 0);
    CHECK_EQ(mdrt_now(m), (38 + 100) * 3420);
    CHECK_EQ(mdrt_vdp_hv8(v, 0), 100);
    mdrt_vdp_ctrl16(v, 0x8705);                           /* in line 100's horizontal blank: from line 100 */
    mdrt_run_until(m, (38 + 150) * 3420 + 1500);
    mdrt_vdp_ctrl16(v, 0x8706);                           /* after it: from line 151 */
    CHECK_EQ(mdrt_wait_line(m, 120), 1);                  /* gone by */
    CHECK_EQ((mdrt_vdp_hv16(v) >> 8), 150);
    /* a state here, in the middle of the display, then the rest of the frame; and again from it */
    size_t n = mdrt_get_state(m, NULL, 0);
    uint8_t *st = malloc(n);
    mdrt_get_state(m, st, n);
    mdrt_wait_line(m, 200);
    mdrt_vdp_ctrl16(v, 0x8707);
    mdrt_wait_vblank(m);
    static uint16_t first[320 * 240];
    memcpy(first, shown, sizeof first);
    int good = 0;
    for (int y = 0; y < 224; y++) good += backdrop(y) == (y < 100 ? 0 : y < 151 ? 5 : y < 200 ? 6 : 7);
    printf("  mdrt_wait_line, mdrt_run_until: %d of 224 lines as expected\n", good);
    CHECK_EQ(good, 224);
    CHECK_EQ(mdrt_set_state(m, st, n), 0);
    CHECK_EQ(mdrt_now(m), (38 + 150) * 3420 + 1500);
    mdrt_wait_line(m, 200);
    mdrt_vdp_ctrl16(v, 0x8707);
    mdrt_wait_vblank(m);
    CHECK(!memcmp(first, shown, sizeof first));
    /* charged to the frame's end: the vertical blank is due */
    mdrt_vblank_end(m);
    CHECK_EQ(mdrt_charge(m, 896040 / 7 - 1), 0);
    CHECK_EQ(mdrt_charge(m, 10), 1);
    CHECK_EQ(mdrt_now(m), 896040);
    free(st);
    mdrt_free(m);
    return check_done("clock_test");
}
