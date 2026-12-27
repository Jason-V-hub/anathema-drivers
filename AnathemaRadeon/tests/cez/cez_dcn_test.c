/* SPDX-License-Identifier: MIT */
/* The display's rules one by one, without a driver: only the model and a clock that the test moves. Then every rule and every fault switch is
 * broken on purpose, one at a time, and at least one check has to notice. */
#include "cez_int.h"
#include "cez_dcn_mutants.h"

#define HTOTAL 2200ull
#define VTOTAL 1245ull
#define LINE_AFTER_VSYNC 12	/* V_BLANK_END 41 - VSTARTUP 30 + 1 */
#define SCREEN 0x8d0000u
#define LINES "AnathemaRadeon: guard: 3 screens of 0x8d0000 bytes for flips at VRAM 0x8d0000\n"

static struct cez *chip;
static uint8_t *vram;
static uint64_t now;
static unsigned int errs, bad, checks;
static int loud = 1;
static char last[300];

static int t_dma(void *x, uint64_t pa, void *b, unsigned int n, int w) { return (-1); }
static void t_nothing(void *x) { }
static void t_error(void *x, const char *s) { errs++; snprintf(last, sizeof(last), "%s", s); }
static uint64_t t_now(void *x) { return (now); }

static uint32_t rd(uint32_t reg) { return (cez_mmio_read(chip, reg * 4)); }
static void wr(uint32_t reg, uint32_t v) { cez_mmio_write(chip, reg * 4, v); }

static void
check_(int ok, const char *what, int line)
{
	checks++;
	if (ok)
		return;
	bad++;
	if (loud)
		printf("  WRONG, line %d: %s (last error of the chip: %s)\n", line, what, last);
}
#define CHECK(x) check_(!!(x), #x, __LINE__)
/* what the chip must refuse, with a word of the reason */
#define REFUSED(word, ...) do { unsigned int e_ = errs; last[0] = 0; __VA_ARGS__; check_(errs == e_ + 1 && strstr(last, word), "refused: " #__VA_ARGS__, __LINE__); } while (0)

/* a new chip, just lit: frame 0, line 0 */
static void
lit(const char *how)
{
	static const struct cez_ops ops = { t_dma, t_nothing, t_error, t_nothing, t_now };

	free(chip);
	now = 5000000000ull;
	errs = 0;
	chip = cez_new(&ops, NULL, vram, 0x80000000ull);
	if (how != NULL)
		CHECK(cez_panel_set(chip, how) == 0);
}

/* to a line of a frame, in a 60 Hz mode, counted from the lighting */
static void
to(uint64_t frame, uint64_t line)
{
	now = 5000000000ull + (unsigned __int128)((frame * VTOTAL + line) * HTOTAL + 1100) * 1000000000 / 164340000;
}

static void
flip(uint64_t addr)
{
	wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS_HIGH, (uint32_t)(addr >> 32));
	wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS, (uint32_t)addr);
}

static int pending(void) { return (rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) >> 8 & 1); }
static uint32_t count(void) { return (rd(DCN_OTG0_OTG_STATUS_FRAME_COUNT)); }

/* dcn21_hubp.c's order: the type (read, change, write), high half, low half */
static void
flip_as(int immediate, uint64_t addr)
{
	wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, (rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) & ~2u) | (uint32_t)immediate << 1);
	flip(addr);
}

static uint64_t
inuse(void)
{
	uint32_t lo = rd(DCN_HUBPREQ0_DCSURF_SURFACE_INUSE);

	return ((uint64_t)rd(DCN_HUBPREQ0_DCSURF_SURFACE_INUSE_HIGH) << 32 | lo);
}

static uint64_t
earliest(void)
{
	uint32_t lo = rd(DCN_HUBPREQ0_DCSURF_SURFACE_EARLIEST_INUSE);

	return ((uint64_t)rd(DCN_HUBPREQ0_DCSURF_SURFACE_EARLIEST_INUSE_HIGH) << 32 | lo);
}

static struct cez_panel seen(void) { struct cez_panel p; cez_panel(chip, &p); return (p); }

#define BASE 0xf400000000ull
#define AT(k) (BASE + (uint64_t)SCREEN * (k))

static void
t_count(void)
{
	uint64_t k;

	lit(NULL);
	to(0, 1);
	CHECK(count() == 600);
	to(0, 1243);	/* the vertical blank has begun, the sync has not */
	CHECK((rd(DCN_OTG0_OTG_STATUS) & 7) == 1 && count() == 600);
	to(1, 0);
	CHECK((rd(DCN_OTG0_OTG_STATUS) & 7) == 5 && count() == 601);
	for (k = 2; k < 300; k++) {
		to(k, 500);
		CHECK(count() == 600 + k);
	}
	CHECK((rd(DCN_OTG0_OTG_STATUS) & 3) == 2 && (rd(DCN_OTG0_OTG_STATUS_POSITION) & 0x7fff) == 500);
	lit("count=0xfffffe");
	to(1, 5);
	CHECK(count() == 0xffffff);
	to(2, 5);
	CHECK(count() == 0);
	lit("hz=144");
	now += 1000000000ull + 1000;
	CHECK(count() == 744);
	CHECK(errs == 0);
	REFUSED("does not know", rd(DCN_OTG0_OTG_STATUS_HV_COUNT));
}

static void
t_flip(void)
{
	lit(NULL);
	CHECK(cez_panel_screens(chip, LINES) == 1);
	to(3, 200);
	CHECK(inuse() == BASE && !pending() && seen().offset == 0 && seen().lit);
	flip(AT(1));
	CHECK(pending() && inuse() == BASE && seen().offset == 0);
	to(3, 1243);			/* in the vertical blank, and still the old one */
	CHECK(pending() && inuse() == BASE);
	to(4, 2);			/* counted, and still the old one */
	CHECK(count() == 604 && pending());
	to(4, LINE_AFTER_VSYNC - 1);
	CHECK(pending());
	to(4, LINE_AFTER_VSYNC + 1);
	CHECK(!pending() && inuse() == AT(1) && seen().offset == SCREEN && seen().latched == 1);
	CHECK(earliest() == BASE);	/* AMD's driver waits for this one too */
	to(4, 42);
	CHECK(earliest() == AT(1));
	/* one written after the point of this frame waits for the next */
	to(5, LINE_AFTER_VSYNC + 1);
	flip(AT(2));
	to(5, 1000);
	CHECK(pending());
	to(6, LINE_AFTER_VSYNC + 1);
	CHECK(!pending() && inuse() == AT(2));
	/* taken over before the sync: the count follows later */
	lit("vstartup=44");
	cez_panel_screens(chip, LINES);
	to(3, 200);
	flip(AT(3));
	to(3, 1242);
	CHECK(pending());
	to(3, 1244);
	CHECK(!pending() && count() == 603 && inuse() == AT(3));
	/* immediate */
	lit("immediate=1");
	cez_panel_screens(chip, LINES);
	to(3, 200);
	flip(AT(1));
	CHECK(pending());
	to(3, 202);
	CHECK(!pending() && inuse() == AT(1));
	CHECK(errs == 0);
}

#define BUFFER 22	/* lines of 7680 bytes in 164 KB */

static void
t_immediate(void)
{
	int k;

	/* the type is written before each flip, and written again unchanged */
	lit(NULL);
	cez_panel_screens(chip, LINES);
	to(3, 200);
	flip_as(0, AT(1));
	CHECK(pending());
	to(4, 100);
	CHECK(!pending() && inuse() == AT(1));
	/* in the middle of a picture: the next line, no wait for VUPDATE, no new count */
	to(4, 500);
	flip_as(1, AT(2));
	CHECK((rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) & 2) && pending() && inuse() == AT(1));
	to(4, 501);
	CHECK(!pending() && inuse() == AT(2) && count() == 604 && seen().torn == 1);
	/* the old picture is let go of only when nothing read ahead of it is left */
	CHECK(earliest() == AT(1));
	to(4, 500 + BUFFER);
	CHECK(earliest() == AT(1));
	to(4, 501 + BUFFER);
	CHECK(earliest() == AT(2));
	/* the type stays until it is written again; in the blank nothing tears, and it does not wait there either */
	to(4, 1242);
	flip(AT(1));
	to(4, 1243);
	CHECK(!pending() && inuse() == AT(1) && count() == 604 && seen().torn == 1);
	to(5, LINE_AFTER_VSYNC + 5);
	flip(AT(3));
	to(5, LINE_AFTER_VSYNC + 6);
	CHECK(!pending() && inuse() == AT(3) && seen().torn == 1);
	/* the same picture again is no tear; two in one frame are one torn frame */
	to(5, 300);
	flip(AT(3));
	to(5, 400);
	CHECK(!pending() && seen().torn == 1);
	flip(AT(1));
	to(5, 600);
	flip(AT(2));
	to(5, 700);
	CHECK(inuse() == AT(2) && seen().torn == 2);
	/* back to flips with the frame */
	flip_as(0, AT(1));
	to(5, 1000);
	CHECK(pending() && inuse() == AT(2));
	to(6, 100);
	CHECK(!pending() && inuse() == AT(1) && seen().torn == 2);
	/* one after the other: each old one is let go of in its turn, though the newest never rests */
	to(7, 100);
	for (k = 0; k < 40; k++) {
		flip_as(1, AT(1 + k % 3));
		to(7, 102 + 2 * (uint64_t)k);
		CHECK(!pending() && inuse() == AT(1 + k % 3));
	}
	CHECK(earliest() == AT(1 + (39 - BUFFER / 2) % 3));
	CHECK(errs == 0);
	/* what stays forbidden */
	flip(AT(1));
	REFUSED("still pending", flip(AT(2)));
	to(9, 100);
	flip_as(0, AT(1));
	REFUSED("another flip type", wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, 2));
	CHECK(!(rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) & 2) && pending());
	wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL));
	to(11, 100);
	wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, 2);
	REFUSED("not at a page", flip(AT(1) + 0x200));
	to(13, 100);
	REFUSED("neither", flip(BASE + 0x10000000));
	/* one that never lands may be given up, with its type */
	lit("noflip=1");
	cez_panel_screens(chip, LINES);
	to(1, 100);
	flip_as(1, AT(1));
	to(4, 100);
	CHECK(pending() && inuse() == BASE && earliest() == BASE);
	flip_as(0, AT(2));
	to(6, 100);
	CHECK(!pending() && inuse() == AT(2) && errs == 0);
	/* blank or without timing */
	lit("dark=2");
	cez_panel_screens(chip, LINES);
	to(1, 100);
	REFUSED("blanked pipe", flip_as(1, AT(1)));
	lit("dark=1");
	cez_panel_screens(chip, LINES);
	REFUSED("without timing", flip_as(1, AT(1)));
	now += 1000000000;
	CHECK(pending());
	/* a torn frame's checksum is that of neither picture; the frame after it is whole again */
	memset(vram + SCREEN, 0x20, SCREEN);
	memset(vram + 2 * SCREEN, 0x30, SCREEN);
	memcpy(vram + 3 * SCREEN, vram + SCREEN, 460 * 7680);		/* by hand what a tear above row 460 shows */
	memset(vram + 3 * SCREEN + 460 * 7680, 0x30, SCREEN - 460 * 7680);
	{
		uint32_t one, two, both;

		lit(NULL);
		cez_panel_screens(chip, LINES);
		wr(DCN_OTG0_OTG_CRC0_WINDOWA_X_CONTROL, 1920 << 16);
		wr(DCN_OTG0_OTG_CRC0_WINDOWA_Y_CONTROL, 1200 << 16);
		wr(DCN_OTG0_OTG_CRC_CNTL, 0x11);
		flip(AT(1));
		to(6, 1242);
		one = rd(DCN_OTG0_OTG_CRC0_DATA_RG);
		flip(AT(3));
		to(8, 1242);
		both = rd(DCN_OTG0_OTG_CRC0_DATA_RG);
		flip(AT(1));
		to(10, 41 + 459);	/* row 459 is drawn, 460 comes from the new address */
		flip_as(1, AT(2));
		to(10, 1240);
		CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_RG) == one);
		to(10, 1242);
		CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_RG) == both);
		to(11, 1242);
		two = rd(DCN_OTG0_OTG_CRC0_DATA_RG);
		CHECK(one != two && one != both && two != both && seen().torn == 1 && errs == 0);
	}
}

/* all that dcn21_hubp.c writes before the picture's own address, in its order; amdgpu_dm_plane.c leaves all of it 0 for a plain RGB picture */
static const uint32_t rest[] = {
	DCN_HUBPREQ0_DCSURF_PRIMARY_META_SURFACE_ADDRESS_HIGH_C, DCN_HUBPREQ0_DCSURF_PRIMARY_META_SURFACE_ADDRESS_C,
	DCN_HUBPREQ0_DCSURF_PRIMARY_META_SURFACE_ADDRESS_HIGH, DCN_HUBPREQ0_DCSURF_PRIMARY_META_SURFACE_ADDRESS,
	DCN_HUBPREQ0_DCSURF_SECONDARY_META_SURFACE_ADDRESS_HIGH, DCN_HUBPREQ0_DCSURF_SECONDARY_META_SURFACE_ADDRESS,
	DCN_HUBPREQ0_DCSURF_SECONDARY_SURFACE_ADDRESS_HIGH, DCN_HUBPREQ0_DCSURF_SECONDARY_SURFACE_ADDRESS,
	DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS_HIGH_C, DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS_C };

static void
before_flip(int immediate)
{
	unsigned int i;

	wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, (rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) & ~0x30002u) | (uint32_t)immediate << 1);
	wr(DCN_HUBPREQ0_VMID_SETTINGS_0, rd(DCN_HUBPREQ0_VMID_SETTINGS_0) & ~0xfu);
	wr(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL, rd(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL) & ~0xf1111u);
	for (i = 0; i < sizeof(rest) / sizeof(rest[0]); i++)
		wr(rest[i], 0);
}

static void
t_whole_flip(void)
{
	static const uint32_t tmz[] = { 1, 0x10, 0x100, 0x1000, 0x10000, 0x20000, 0x40000, 0x80000, 0xf1111 };
	static const uint32_t dcc[] = { 2, 4, 0x20, 0x200, 0x400, 0x2000, 0x606 };
	unsigned int i;

	lit(NULL);
	cez_panel_screens(chip, LINES);
	to(3, 200);
	before_flip(0);
	CHECK(!pending() && inuse() == BASE && seen().flips == 0);	/* nothing starts by it */
	flip(AT(1));
	CHECK(pending());
	to(4, 100);
	CHECK(!pending() && inuse() == AT(1));
	to(4, 500);
	before_flip(1);
	flip(AT(2));
	to(4, 501);
	CHECK(!pending() && inuse() == AT(2) && seen().torn == 1);
	to(5, 100);
	before_flip(0);
	flip(AT(3));
	to(6, 100);
	CHECK(!pending() && inuse() == AT(3) && seen().flips == 3 && seen().latched == 3 && errs == 0);
	/* it does not stand in for the picture's own high half */
	before_flip(0);
	REFUSED("without the high", wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS, (uint32_t)AT(1)));
	to(8, 100);
	/* anything but a plain picture, each with its own words, and not kept */
	for (i = 1; i < 16; i++)
		REFUSED("VMID 0 only", wr(DCN_HUBPREQ0_VMID_SETTINGS_0, i));
	REFUSED("write to the display", wr(DCN_HUBPREQ0_VMID_SETTINGS_0, 0x10));
	for (i = 0; i < sizeof(tmz) / sizeof(tmz[0]); i++)
		REFUSED("protected memory", wr(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL, tmz[i]));
	for (i = 0; i < sizeof(dcc) / sizeof(dcc[0]); i++)
		REFUSED("DCC for a picture", wr(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL, dcc[i]));
	REFUSED("write to the display", wr(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL, 8));
	for (i = 0; i < sizeof(rest) / sizeof(rest[0]); i++) {
		REFUSED(i < 6 ? "meta address without DCC" : i < 8 ? "without stereo" : "chroma address", wr(rest[i], i & 1 ? 0x1000 : 0xf4));
		CHECK(rd(rest[i]) == 0);
	}
	CHECK(rd(DCN_HUBPREQ0_VMID_SETTINGS_0) == 0 && rd(DCN_HUBPREQ0_DCSURF_SURFACE_CONTROL) == 0);
	/* AMD's function does not write these two pairs */
	REFUSED("write to the display", wr(DCN_HUBPREQ0_DCSURF_SECONDARY_SURFACE_ADDRESS_C, 0x1000));
	REFUSED("write to the display", wr(DCN_HUBPREQ0_DCSURF_SECONDARY_META_SURFACE_ADDRESS_C, 0x1000));
	CHECK(!pending() && inuse() == AT(1));
}

static void
t_refusals(void)
{
	lit(NULL);
	cez_panel_screens(chip, LINES);
	to(1, 100);
	REFUSED("not at a page", flip(AT(1) + 0x200));
	to(3, 100);
	REFUSED("card's memory", flip(0x80000000ull));
	to(5, 100);
	REFUSED("card's memory", flip(BASE + CEZ_VRAM - 0x1000));
	to(7, 100);
	REFUSED("neither", flip(BASE + 0x10000000));
	to(9, 100);
	REFUSED("neither", flip(AT(3) + 0x100000));	/* begins in the last screen, ends behind it */
	to(11, 100);
	flip(AT(1));
	REFUSED("still pending", flip(AT(2)));
	to(13, 100);
	CHECK(inuse() == AT(2));
	wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS_HIGH, 0xf4);
	wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS, SCREEN);
	to(15, 100);
	REFUSED("without the high", wr(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS, 2 * SCREEN));
	to(17, 100);
	REFUSED("write to the display", wr(DCN_OTG0_OTG_CONTROL, 0));
	REFUSED("write to the display", wr(DCN_HUBP0_DCHUBP_CNTL, 1));
	REFUSED("write to the display", wr(DCN_OTG0_OTG_CRC_CNTL, 0x100011));
	REFUSED("write to the display", wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, 1));		/* the lock: AMD's driver has no use for it */
	REFUSED("write to the display", wr(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL, 0x12));
	CHECK((rd(DCN_HUBPREQ0_DCSURF_FLIP_CONTROL) & 0xff) == 0);
	REFUSED("write to the display", wr(DCN_OTG1_OTG_CONTROL, 1));
	CHECK(rd(DCN_OTG0_OTG_CONTROL) == 0x11001 && seen().lit);
	/* the screens are named after the flip */
	lit(NULL);
	to(1, 100);
	flip(AT(1));
	to(3, 100);
	flip(BASE + 0x10000000);
	CHECK(errs == 0);
	REFUSED("an earlier flip", cez_panel_screens(chip, LINES));
	cez_panel_end(chip);
	CHECK(errs == 1);
	lit(NULL);
	to(1, 100);
	flip(AT(1));
	REFUSED("nobody has said", cez_panel_end(chip));
	CHECK(cez_panel_screens(chip, "AnathemaRadeon: something else\n") == 0);
	REFUSED("too small", cez_panel_screens(chip, "guard: 3 screens of 0x1000 bytes for flips at VRAM 0x7f0000"));
}

static void
t_window(void)
{
	lit(NULL);
	/* what the real chip's firmware leaves: 1920 in the pitch, and rows of 7680 bytes all the same */
	CHECK(rd(DCN_HUBPREQ0_DCSURF_SURFACE_PITCH) == 1920 && seen().stride == 7680 && seen().width == 1920 && seen().height == 1200);
	lit("pitch=1919");		/* what AMD's driver would write */
	CHECK(rd(DCN_HUBPREQ0_DCSURF_SURFACE_PITCH) == 1919 && seen().stride == 7680);
	lit("pitch=2047");
	CHECK(seen().stride == 8192);
	CHECK(cez_panel_set(chip, "pitch=1000") == -1);
	lit(NULL);
	cez_panel_surfaces(chip, 0x2000000, SCREEN, 2);
	to(1, 100);
	flip(BASE + 0x2000000 + SCREEN);
	to(3, 100);
	CHECK(errs == 0 && seen().offset == 0x2000000 + SCREEN);
	REFUSED("neither", flip(BASE + 0x2000000 + 2 * SCREEN));
	lit(NULL);
	CHECK(rd(DCN_DCN_VM_FB_LOCATION_BASE) == 0xf400 && rd(DCN_DCN_VM_FB_LOCATION_TOP) == 0xf41f && rd(DCN_DCN_VM_FB_OFFSET) == 0x80);
	/* the display's own window: the screens on both sides of a 4 GB line */
	lit("fbbase=0xf3ff");
	cez_panel_screens(chip, LINES);
	to(1, 100);
	flip(0xf3ff000000ull + 1 * SCREEN);
	to(3, 100);
	CHECK(inuse() == 0xf3ff000000ull + 1 * SCREEN && errs == 0);
	flip(0xf3ff000000ull + 2 * SCREEN);
	(void)rd(DCN_HUBPREQ0_DCSURF_SURFACE_INUSE);
	to(5, 100);
	CHECK(rd(DCN_HUBPREQ0_DCSURF_SURFACE_INUSE_HIGH) == 0xf3);	/* kept since the low half was read */
	CHECK(inuse() == 0xf3ff000000ull + 2 * SCREEN && seen().offset == 2 * SCREEN && errs == 0);
	REFUSED("card's memory", flip(AT(0) + 0x20000000));
}

static void
t_crc(void)
{
	uint32_t a, b, e;
	int k;

	memset(vram, 0x20, SCREEN);
	memset(vram + SCREEN, 0x20, SCREEN);
	memset(vram + 2 * SCREEN, 0x20, SCREEN);
	vram[2 * SCREEN + 500 * 7680 + 4000] ^= 1;	/* blue */
	lit(NULL);
	cez_panel_screens(chip, LINES);
	to(1, 100);
	wr(DCN_OTG0_OTG_CRC_CNTL, 0x11);	/* no window: says nothing of the picture */
	to(6, 100);
	a = rd(DCN_OTG0_OTG_CRC0_DATA_B);
	flip(AT(2));
	to(9, 100);
	CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_B) == a);
	flip(AT(1));
	REFUSED("checksum runs", wr(DCN_OTG0_OTG_CRC0_WINDOWA_X_CONTROL, 1920 << 16));
	wr(DCN_OTG0_OTG_CRC_CNTL, 0);
	for (k = 0; k < 2; k++) {
		wr(k ? DCN_OTG0_OTG_CRC0_WINDOWB_X_CONTROL : DCN_OTG0_OTG_CRC0_WINDOWA_X_CONTROL, 1920 << 16);
		wr(k ? DCN_OTG0_OTG_CRC0_WINDOWB_Y_CONTROL : DCN_OTG0_OTG_CRC0_WINDOWA_Y_CONTROL, 1200 << 16);
	}
	to(12, 100);
	wr(DCN_OTG0_OTG_CRC_CNTL, 0x11);
	to(14, 100);
	e = rd(DCN_OTG0_OTG_CRC0_DATA_B);		/* the first two are none */
	to(20, 100);
	a = rd(DCN_OTG0_OTG_CRC0_DATA_RG), b = rd(DCN_OTG0_OTG_CRC0_DATA_B);
	CHECK(e != b);
	flip(AT(2));
	to(20, 1242);					/* armed, not shown */
	CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_B) == b);
	to(21, 1000);					/* being drawn */
	CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_B) == b);
	to(21, 1242);
	CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_B) != b && rd(DCN_OTG0_OTG_CRC0_DATA_RG) == a);
	flip(BASE);
	to(23, 1242);
	CHECK(rd(DCN_OTG0_OTG_CRC0_DATA_B) == b && rd(DCN_OTG0_OTG_CRC0_DATA_RG) == a);
	CHECK(errs == 1);
	lit("dark=1");
	REFUSED("without timing", wr(DCN_OTG0_OTG_CRC_CNTL, 0x11));
	lit(NULL);
	REFUSED("single checksum", wr(DCN_OTG0_OTG_CRC_CNTL, 1));
}

static void
t_faults(void)
{
	int k;

	/* N flips are never taken over; the driver gives up after some frames and writes the next */
	lit("noflip=1");
	cez_panel_screens(chip, LINES);
	to(1, 100);
	flip(AT(1));
	to(8, 100);
	CHECK(pending() && inuse() == BASE && count() == 608);
	flip(AT(2));
	to(10, 100);
	CHECK(!pending() && inuse() == AT(2) && errs == 0);
	cez_panel_set(chip, "noflip=-1");
	for (k = 0; k < 5; k++) {
		flip(AT(1));
		to(20 + 5 * (uint64_t)k, 100);
		CHECK(pending() && inuse() == AT(2));
	}
	/* the register stands, the pipe runs */
	lit(NULL);
	cez_panel_screens(chip, LINES);
	to(5, 100);
	cez_panel_set(chip, "nocount=1");
	flip(AT(1));
	to(9, 100);
	CHECK(count() == 605 && !pending());
	cez_panel_set(chip, "nocount=0");
	CHECK(count() == 609);
	/* the whole pipe stands */
	cez_panel_set(chip, "nocount=2");
	flip(AT(2));
	to(15, 100);
	CHECK(count() == 609 && pending());
	cez_panel_set(chip, "nocount=0");
	CHECK(count() == 609 && pending());
	to(17, 100);
	CHECK(count() == 611 && !pending());
	/* the card is gone */
	cez_panel_set(chip, "gone=1");
	flip(BASE + 5);
	CHECK(count() == 0xffffffff && rd(GC_GRBM_STATUS) == 0xffffffff && errs == 0);
	cez_panel_set(chip, "gone=0");
	CHECK(rd(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS) == 2 * SCREEN);
	cez_panel_set(chip, "goneflip=2");
	flip(AT(1));
	CHECK(count() != 0xffffffff);
	to(20, 100);
	flip(AT(2));
	CHECK(count() == 0xffffffff);
	cez_panel_set(chip, "gone=0,gonehalf=1");
	to(23, 100);
	flip(AT(1));
	CHECK(count() == 0xffffffff);
	cez_panel_set(chip, "gone=0");
	CHECK(rd(DCN_HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS) == 2 * SCREEN && !pending());
	CHECK(errs == 0);
	/* underflow */
	cez_panel_set(chip, "underflow=5");
	CHECK((rd(DCN_HUBP0_DCHUBP_CNTL) >> 28 & 7) == 5);
	wr(DCN_HUBP0_DCHUBP_CNTL, rd(DCN_HUBP0_DCHUBP_CNTL) | 1u << 31);
	CHECK(rd(DCN_HUBP0_DCHUBP_CNTL) >> 28 == 0);
	cez_panel_set(chip, "underflow=9");
	wr(DCN_HUBP0_DCHUBP_CNTL, rd(DCN_HUBP0_DCHUBP_CNTL) | 1u << 31);
	CHECK(rd(DCN_HUBP0_DCHUBP_CNTL) >> 28 == 0);
	to(24, 100);
	CHECK(rd(DCN_HUBP0_DCHUBP_CNTL) >> 28 == 1);
	CHECK(errs == 0);
	/* dark, in the three ways */
	for (k = 1; k <= 3; k++) {
		char s[16];

		snprintf(s, sizeof(s), "dark=%d", k);
		lit(s);
		now += 100000000;
		CHECK(!seen().lit && (rd(DCN_OTG0_OTG_CONTROL) & 1) == (k != 1) && (count() == 606) == (k != 1));
		CHECK((rd(DCN_HUBP0_DCHUBP_CNTL) & 1) == (k == 2) && (rd(DCN_OTG0_OTG_BLANK_CONTROL) & 1) == (k == 3));
		cez_panel_screens(chip, LINES);
		if (k == 1) {
			REFUSED("without timing", flip(AT(1)));
			now += 1000000000;
			CHECK(pending());
		}
	}
	/* a sleep */
	lit("s3=0");
	cez_panel_screens(chip, LINES);
	to(1, 100);
	flip(AT(1));
	to(3, 100);
	wr(NBIO_BIOS_SCRATCH_2, 0x55);
	cez_panel_set(chip, "wake=1");
	CHECK(seen().lit && seen().offset == 0 && !pending() && rd(NBIO_BIOS_SCRATCH_2) == 0 && (rd(DCN_BL_PWM_PERIOD_CNTL) & 0xffff) == 0xfa0);
	cez_panel_set(chip, "s3=1,s3bl=1,wake=1");
	CHECK(!seen().lit && rd(DCN_BL_PWM_PERIOD_CNTL) == 0 && seen().level == 0);
	CHECK(errs == 0);
	CHECK(cez_panel_set(chip, "nofilp=1") == -1 && cez_panel_set(chip, "gone") == -1 && cez_panel_set(chip, "hz=0") == -1);
}

/* dce_driver_set_backlight's steps */
static void
bl_set(uint32_t active)
{
	wr(DCN_BL_PWM_GRP1_REG_LOCK, rd(DCN_BL_PWM_GRP1_REG_LOCK) | 1u << 31 | 1);
	wr(DCN_BL_PWM_CNTL, (rd(DCN_BL_PWM_CNTL) & ~0xffffu) | active);
	wr(DCN_BL_PWM_GRP1_REG_LOCK, rd(DCN_BL_PWM_GRP1_REG_LOCK) & ~1u);
}

static void
t_backlight(void)
{
	lit(NULL);
	CHECK(seen().lamp && seen().level == 52429);	/* 80 % */
	wr(DCN_BL_PWM_GRP1_REG_LOCK, 1);
	wr(DCN_BL_PWM_CNTL, 0xc0006400);
	now += 100000000;
	CHECK(seen().level == 52429);			/* locked */
	REFUSED("left locked", cez_panel_end(chip));
	wr(DCN_BL_PWM_GRP1_REG_LOCK, 0);
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 1 && seen().level == 52429);
	now += 2000001;
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 0 && seen().level == 26214);
	bl_set(0xfa00);
	now += 2000001;
	CHECK(seen().level == 65536);
	wr(DCN_BL_PWM_CNTL, rd(DCN_BL_PWM_CNTL) & ~(1u << 31));
	now += 2000001;
	CHECK(seen().level == 0);
	wr(DCN_BL_PWM_CNTL, rd(DCN_BL_PWM_CNTL) | 1u << 31);
	now += 2000001;
	CHECK(seen().level == 65536);
	wr(DCN_LVTMA_PWRSEQ_CNTL, rd(DCN_LVTMA_PWRSEQ_CNTL) | 1u << 25);	/* the lamp by hand: off */
	CHECK(!seen().lamp && seen().level == 0 && !(rd(DCN_LVTMA_PWRSEQ_STATE) & 8));
	wr(DCN_LVTMA_PWRSEQ_CNTL, rd(DCN_LVTMA_PWRSEQ_CNTL) | 1u << 24);
	CHECK(seen().lamp && seen().level == 65536);
	CHECK(errs == 1);
	REFUSED("may only change", wr(DCN_LVTMA_PWRSEQ_CNTL, rd(DCN_LVTMA_PWRSEQ_CNTL) & ~0x10u));	/* the panel's power */
	REFUSED("may only change", wr(DCN_BL_PWM_PERIOD_CNTL, 0xc0100));
	REFUSED("may only change", wr(DCN_BL_PWM_CNTL, rd(DCN_BL_PWM_CNTL) & ~(1u << 30)));
	/* at the start of a frame; longer than the 10 ms AMD's driver waits */
	lit("blframe=1");
	to(1, 100);
	bl_set(0x6400);
	now += 10000000;
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 1 && seen().level == 52429);
	to(2, 1);
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 0 && seen().level == 26214);
	lit("blus=9000");
	bl_set(0x6400);
	now += 8999000;
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 1);
	now += 2000;
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 0);
	lit("nobl=1");
	bl_set(0x6400);
	now += 10000000000ull;
	CHECK((rd(DCN_BL_PWM_GRP1_REG_LOCK) >> 8 & 1) == 1 && seen().level == 52429);
	lit("blaux=1");
	bl_set(0x6400);
	now += 10000000;
	CHECK(seen().level == 65536);
	/* the values lost in a sleep may be put back */
	lit("s3bl=1,wake=1");
	wr(DCN_BL_PWM_CNTL, 0xc000c800);
	wr(DCN_BL_PWM_PERIOD_CNTL, 0x000c0fa0);
	now += 10000000;
	CHECK(seen().level == 52429 && errs == 0);
}

static void
all(void)
{
	bad = 0;
	t_count();
	t_flip();
	t_immediate();
	t_whole_flip();
	t_refusals();
	t_window();
	t_crc();
	t_faults();
	t_backlight();
}

int
main(void)
{
#define MUT_NAME(x) #x,
	static const char *const names[] = { "", MUTANTS(MUT_NAME) };
	int i, missed = 0, n = 0;

	vram = calloc(1, CEZ_VRAM);
	all();
	printf("display: %u checks, %u wrong\n", checks, bad);
	if (bad)
		return (1);
	loud = 0;
	for (i = 1; i < MUT_FAULTS + P_N; i++) {
		if (i == MUT_END)
			i = MUT_FAULTS;
		cez_mutant = i;
		all();
		n++;
		if (bad == 0) {
			missed++;
			if (i < MUT_END)
				printf("  NOT NOTICED: %s\n", names[i]);
			else
				printf("  NOT NOTICED: switch %d without effect\n", i - MUT_FAULTS);
		}
	}
	printf("display: %d wrong rules and dead switches, %d not noticed\n", n, missed);
	return (missed != 0);
}
