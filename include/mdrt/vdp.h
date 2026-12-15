/* The VDP (Yamaha YM7101): registers, the control and data ports, VRAM / CRAM / VSRAM, DMA, the
 * status word and the HV counter. Mode 5 (Mega Drive) only. Timing is not modelled: DMA completes
 * at once and the FIFO is always empty, because clients wait for the vertical blank
 * cooperatively. Everything a game can read that depends on time (HV counter, status timing bits)
 * can be supplied by the client, so recorded runs replay exactly.
 *
 * The struct is public so it can be embedded; its fields are not API and may change. Read the
 * state through the functions (mdrt_vdp_reg, mdrt_vdp_get_state). */
#ifndef MDRT_VDP_H
#define MDRT_VDP_H
#include <stddef.h>
#include <stdint.h>

/* the state a game can observe, and a snapshot carries */
typedef struct mdrt_vdp_state {
    uint8_t reg[24];
    uint8_t vram[0x10000];      /* VDP byte order: the word at an even address is vram[a] << 8 | vram[a + 1] */
    uint16_t cram[64];          /* bus format 0000BBB0GGG0RRR0 */
    uint16_t vsram[40];         /* 11 bits */
} mdrt_vdp_state;

/* a byte of the 68k address space (DMA sources): the client's ROM and work RAM */
typedef uint8_t (*mdrt_read8_fn)(void *user, uint32_t addr);
/* the HV counter word (V counter high byte, H counter low byte) at the moment of the read */
typedef uint16_t (*mdrt_hv_fn)(void *user);
/* after a write that can change a line being drawn: a register (what 0-23; changed: the bits that
 * changed), a CRAM colour (what 64 + the colour; changed nonzero when its value changed) or a
 * VSRAM word (what 128 + the word; changed as for CRAM) */
typedef void (*mdrt_vdp_write_fn)(void *user, int what, unsigned changed);
/* after each port access (a recorder): what it was, as the .vdptrace's tags, and its value (HV8:
 * the address's low byte << 8 | the value) */
enum { MDRT_VDP_CTRL16 = 1, MDRT_VDP_CTRL32, MDRT_VDP_DATA16, MDRT_VDP_DATA32, MDRT_VDP_READ16, MDRT_VDP_STATUS,
       MDRT_VDP_HV8, MDRT_VDP_HV16 };
typedef void (*mdrt_vdp_access_fn)(void *user, int access, uint32_t value);

typedef struct mdrt_vdp {
    mdrt_vdp_state s;
    uint8_t sat[0x280];         /* sprite attribute cache: bytes 0-3 of each entry (80 x 8) */
    uint16_t addr;              /* access address */
    uint16_t addr_hi;           /* A15-A14, from the second command word */
    uint8_t code;               /* CD5-CD0 */
    uint8_t pending;            /* the first command word was written */
    uint8_t fill;               /* a DMA fill waits for the next data port write */
    uint8_t fifo_idx;
    uint16_t fifo[4];           /* the last four words written (unused bits of CRAM / VSRAM reads) */
    uint8_t pal;                /* status bit 0 */
    uint8_t vblank;             /* status bit 3 (the frame layer sets it) */
    uint8_t vint_pending;       /* status bit 7 */
    uint16_t line, hpos;        /* the beam position the default HV counter reports */
    mdrt_read8_fn read8;
    void *read8_user;
    mdrt_hv_fn hv;
    void *hv_user;
    mdrt_vdp_write_fn write_hook;
    void *write_user;
    mdrt_vdp_access_fn observe;
    void *observe_user;
} mdrt_vdp;

void mdrt_vdp_init(mdrt_vdp *v, int pal);
void mdrt_vdp_set_memory(mdrt_vdp *v, mdrt_read8_fn fn, void *user);
void mdrt_vdp_set_write_hook(mdrt_vdp *v, mdrt_vdp_write_fn fn, void *user);
void mdrt_vdp_set_observer(mdrt_vdp *v, mdrt_vdp_access_fn fn, void *user);
/* replace the HV counter model (lockstep: the recorded values); NULL restores the model */
void mdrt_vdp_set_hv_source(mdrt_vdp *v, mdrt_hv_fn fn, void *user);
/* the beam position the HV counter model reports: line 0-261 (312 PAL), hpos 0-341 (H32) or
 * 0-419 (H40) in pixel clocks */
void mdrt_vdp_set_position(mdrt_vdp *v, uint16_t line, uint16_t hpos);
/* the HV counter word the hardware shows at that beam position (the V counter's jump back in the
 * vertical blank, the H counter's in the horizontal blank) */
uint16_t mdrt_vdp_hv_at(const mdrt_vdp *v, unsigned line, unsigned hpos);

/* 68k accesses: move.w / move.l to the control port ($C00004) and the data port ($C00000) */
void mdrt_vdp_ctrl16(mdrt_vdp *v, uint16_t w);
void mdrt_vdp_ctrl32(mdrt_vdp *v, uint32_t l);
void mdrt_vdp_data16(mdrt_vdp *v, uint16_t w);
void mdrt_vdp_data32(mdrt_vdp *v, uint32_t l);
uint16_t mdrt_vdp_read16(mdrt_vdp *v);                    /* move.w from the data port */
uint16_t mdrt_vdp_status(mdrt_vdp *v);                    /* move.w from the control port */
uint16_t mdrt_vdp_hv16(mdrt_vdp *v);                      /* move.w from $C00008 */
uint8_t mdrt_vdp_hv8(mdrt_vdp *v, int odd);               /* move.b from $C00008 (V) or $C00009 (H) */

/* register n (0-23) as last written */
uint8_t mdrt_vdp_reg(const mdrt_vdp *v, int n);

/* snapshots: get copies the observable state out; set loads it and resets the port state */
void mdrt_vdp_get_state(const mdrt_vdp *v, mdrt_vdp_state *out);
void mdrt_vdp_set_state(mdrt_vdp *v, const mdrt_vdp_state *in);

/* the whole VDP, ports and caches included, as bytes (the same on every host): save returns the
 * size (out NULL: only that); load returns 0, or -1 for the wrong size (then nothing changed) */
size_t mdrt_vdp_save(const mdrt_vdp *v, uint8_t *out);
int mdrt_vdp_load(mdrt_vdp *v, const uint8_t *in, size_t size);

/* the frame layer: the vertical blank flag in the status word */
void mdrt_vdp_set_vblank(mdrt_vdp *v, int on);

/* the active area: 256 or 320 wide (H32 / H40), 224 or 240 high (V28 / V30) */
int mdrt_vdp_width(const mdrt_vdp *v);
int mdrt_vdp_height(const mdrt_vdp *v);

/* draw the active area into out (9-bit colours in bus format, pitch in pixels); _lines draws lines
 * from to to - 1 only, with the state as it stands */
void mdrt_vdp_render(const mdrt_vdp *v, uint16_t *out, int pitch);
void mdrt_vdp_render_lines(const mdrt_vdp *v, uint16_t *out, int pitch, int from, int to);

/* A frame drawn a line at a time as the beam passes each line's start (mdrt_vdp_line_start), the
 * way the oracle draws: the owner (the composition's clock, a trace's replay) sets `now` (master
 * clocks since the frame began) before each write and draws the lines it has passed. A write in
 * the horizontal blank at a line's start (its first 860 master clocks) still changes that line, as
 * on the oracle: the backdrop register and CRAM recolour it, the window's name table register and
 * turning the display on or off draw it again (later in the line the display bit blanks the rest
 * of it, or draws the rest). Plane A and B's name table registers change the line from the first
 * 2-cell column the VDP fetches after the write (in H40; in H32 the first 860 master clocks change
 * all of it). The vertical scroll follows the VDP's two latches (one a plane): set from VSRAM words
 * 0 and 1 at each line's start in whole-screen mode, and from each 2-cell column's words as the
 * VDP fetches the column in 2-cell mode (R11 bit 2), so a VSRAM or R11 write changes the columns
 * fetched after it. Everything else shows from the next line. The beam is the VDP's write hook
 * while it is started. */
typedef struct mdrt_vdp_beam {
    mdrt_vdp *v;
    uint16_t *out;
    int pitch;
    int drawn;                  /* the lines drawn this frame */
    uint32_t now;               /* master clocks since the frame began */
    uint8_t idx[320];           /* the last line drawn: each pixel's colour (0 the backdrop) */
    int quiet;                  /* the lines counted, not drawn (a frame played again: mdrt_set_quiet) */
    uint32_t tab[2][320];       /* the last line drawn: plane A and B's name table for each pixel */
    uint16_t scroll[4];         /* and its scroll as the VDP took it: A and B's horizontal, then the
                                 * vertical latches (A, B) at the line's start */
    int latched;                /* tab and scroll hold that line's (not after a state loaded) */
    uint16_t vlat[42][2];       /* the vertical latches (A, B) after each of the line's column
                                 * fetches: column 0's A and B, then columns 1-20's */
    int vlat_line;              /* the line vlat is for (-1: none) */
    uint16_t vs[2][320];        /* each pixel's vertical scroll, plane A then B */
} mdrt_vdp_beam;
void mdrt_vdp_beam_start(mdrt_vdp_beam *b, mdrt_vdp *v, uint16_t *out, int pitch);   /* a new frame */
void mdrt_vdp_beam_line(mdrt_vdp_beam *b);              /* draw the next line */
void mdrt_vdp_beam_to(mdrt_vdp_beam *b, uint32_t t);    /* now = t, the lines started by then drawn */
/* the frame's timing, from the start of the vertical blank (the active height's line, where the
 * frame begins): lines a frame (262 NTSC, 313 PAL), and the master clock at which line n of the
 * active area begins and is drawn (a write at or after it shows from the next line; as the oracle
 * draws) */
int mdrt_vdp_lines(const mdrt_vdp *v);
uint32_t mdrt_vdp_line_start(const mdrt_vdp *v, int n);
/* a bus format colour to 0x00RRGGBB, 3-bit levels expanded by the curve: linear (level x 255 / 7),
 * the levels x 34 Genesis Plus GX uses for normal colours, or the console's own (its video output
 * measured, as published on Sega Retro's palette page: 0 52 87 116 144 172 206 255, the steps
 * larger at the ends than in the middle) */
enum { MDRT_RGB_LINEAR, MDRT_RGB_GPGX, MDRT_RGB_CONSOLE };
uint32_t mdrt_vdp_rgb(uint16_t colour, int curve);

#endif
