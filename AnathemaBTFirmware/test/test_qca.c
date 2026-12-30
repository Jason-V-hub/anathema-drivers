/* SPDX-License-Identifier: BSD-2-Clause */
/* Qualcomm's AR3012, QCA6174 and QCA9377 against the model: test_qca [DIR of the real files, expected-qca.txt]. Without DIR files made by hand. */
#include "../btfw.h"
#include "model.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct model m;
static struct btfw b;
static struct { uint8_t *d; size_t len; char name[48]; } file[2];
static int fails, checks;
static char said[8192];
static const char *lacking;      /* a file nobody has */

static int op_control(void *c, const uint8_t *d, uint32_t n, uint32_t ms) { (void)c; (void)ms; return model_control(&m, d, n); }
static int op_event(void *c, uint8_t *d, uint32_t n, uint32_t ms) { (void)c; int r = model_event(&m, d, n, ms); return r == M_TIMEOUT ? BTFW_TIMEOUT : r; }
static int op_in(void *c, uint8_t *d, uint32_t n, uint32_t ms) { (void)c; return model_bulk_in(&m, d, n, ms); }
static int waited(int r, uint32_t ms) { if (r == M_TIMEOUT) m.now += ms; return r; }
static int op_out(void *c, const uint8_t *d, uint32_t n, uint32_t ms) { (void)c; return waited(model_bulk_out(&m, d, n), ms); }
static int op_setup(void *c, uint8_t t, uint8_t r, uint16_t v, uint16_t i, uint8_t *d, uint32_t n, uint32_t ms) { (void)c; return waited(model_setup(&m, t, r, v, i, d, n), ms); }
static uint64_t op_now(void *c) { (void)c; return m.now; }
static void op_sleep(void *c, uint32_t ms) { (void)c; m.now += ms; }
static bool op_known(void *c, const char *n) { (void)c; return n != lacking && (!strcmp(n, file[0].name) || !strcmp(n, file[1].name)); }
static bool op_file(void *c, const char *n, const uint8_t **d, size_t *len)
{
	int i = !strcmp(n, file[1].name);
	(void)c;
	*d = file[i].d;
	*len = file[i].len;
	return *d && !strcmp(n, file[i].name);
}
static void *op_alloc(size_t n) { return malloc(n); }
static void op_release(void *p, size_t n) { (void)n; free(p); }
static void op_say(void *c, const char *t) { (void)c; size_t n = strlen(said); snprintf(said + n, sizeof said - n, "%s\n", t); }
static const struct btfw_ops ops = { .control = op_control, .event = op_event, .bulk_out = op_out, .bulk_in = op_in, .setup = op_setup,
	.now_ms = op_now, .sleep = op_sleep, .known = op_known, .file = op_file, .alloc = op_alloc, .release = op_release, .say = op_say };

/* the pairs of ROM and crystal linux-firmware has files for, and the build in the patch */
static const struct chip { uint32_t rom, build; uint8_t clock, mhz; } chips[] = {
	{ 0x01020001, 0x27, 0, 26 }, { 0x01020200, 0x4e, 0, 26 }, { 0x01020200, 0x4e, 1, 40 }, { 0x01020201, 0xaa, 0, 26 }, { 0x01020201, 0xaa, 1, 40 },
	{ 0x11020000, 0x172, 1, 40 }, { 0x11020100, 0x3a, 1, 40 }, { 0x31010000, 0x3c, 1, 40 }, { 0x31010100, 0x15, 1, 40 }, { 0x41020000, 0x34, 1, 40 },
};
/* QCA6174 and QCA9377: no crystal in the name, no build in the file */
static const struct chip romes[] = { { 0x200, 0, 0, 0 }, { 0x201, 0, 0, 0 }, { 0x300, 0, 0, 0 }, { 0x302, 0, 0, 0 } };
static const struct chip *chip;
#define CHECK(x) do { checks++; if (!(x)) { if (fails++ < 30) printf("FAIL %08x:%d %s\n  %s | %s\n", chip->rom, __LINE__, #x, m.violation, said); } } while (0)
#define NONE "nothing"

static void put(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }

static void start(void)
{
	model_init(&m);
	model_set(&m, "kind", chip->rom < 0x10000 ? "rome" : "qca");
	m.chip = chip->rom;
	m.revision = chip->build - 1;
	m.clock = chip->clock;
	m.fw = file[0].d;
	m.fw_len = file[0].len;
	m.fw2 = file[1].d;
	m.fw2_len = file[1].len;
	said[0] = 0;
}
/* the release number is what the device descriptor says: 2 for a finished one */
static enum btfw_state identify(void)
{
	btfw_init(&b, &ops, 0, BTFW_QUALCOMM, 0xe004);
	b.release = m.running && !m.rome ? 2 : 1;       /* QCA6174 stays at 1 */
	return btfw_identify(&b);
}
static int load(void) { return identify() == BTFW_NEEDS ? btfw_load(&b) : 99; }

static void make(const char *dir)
{
	snprintf(file[0].name, 48, "AthrBT_0x%08x.dfu", chip->rom);
	snprintf(file[1].name, 48, "ramps_0x%08x_%u.dfu", chip->rom, chip->mhz);
	if (chip->rom < 0x10000) {
		uint32_t rom = chip->rom == 0x201 ? 0x200 : chip->rom;          /* linux-firmware has links for that one */
		snprintf(file[0].name, 48, "rampatch_usb_%08X.bin", rom);
		snprintf(file[1].name, 48, "nvm_usb_%08X.bin", rom);
	}
	for (int i = 0; i < 2; i++) {
		size_t len = i ? 264 : 20 + 2 * 4096 + 300;
		uint8_t *d = calloc(1, 1 << 20);
		if (dir) {
			char p[700];
			snprintf(p, sizeof p, "%s/%s", dir, file[i].name);
			FILE *f = fopen(p, "rb");
			if (!f) {
				printf("no %s\n", p);
				exit(1);
			}
			len = fread(d, 1, 1 << 20, f);
			fclose(f);
		} else {
			for (size_t k = 0; k < len; k++)
				d[k] = (uint8_t)(k * 7 + (k >> 8) + (size_t)i);
			put(d + 8, (uint32_t)len - 20);
			if (!i) {
				put(d + len - 8, chip->rom);
				put(d + len - 4, chip->build);
			}
		}
		file[i].d = realloc(d, len);            /* no byte more, so that the sanitizer sees a read outside */
		file[i].len = len;
	}
}

/* what FreeBSD's ath3kfw sent to the same chip (oracle/run.sh): the same bytes in the same order */
static void as_freebsd(const char *path)
{
	unsigned rom, mhz, mode, traced, n = 0;
	unsigned long long sum;
	char line[300], end[32];
	FILE *f = fopen(path, "r");
	while (f && fgets(line, sizeof line, f)) {
		if (sscanf(line, "%x %u %x RESULT running %llx %u resets=%*u %31s", &rom, &mhz, &mode, &sum, &traced, end) != 6 || rom != chip->rom || mhz != chip->mhz)
			continue;
		start();
		m.revision = 1;
		m.mode = m.state = (uint8_t)mode;
		CHECK(load() == 0 && m.running && m.trace == sum && m.traced == traced && !strcmp(end, "ok"));
		n++;
	}
	if (f)
		fclose(f);
	CHECK(n == 2);
}

static void one(void)
{
	start();
	m.gone = 1 << 30;               /* so that it counts transfers */
	CHECK(identify() == BTFW_NEEDS && b.nfiles == 2 && !strcmp(b.files[0], file[0].name) && !strcmp(b.files[1], file[1].name));
	CHECK(btfw_load(&b) == 0 && m.running && m.away && !m.violation[0]);
	CHECK(m.pieces == (file[0].len - 20 + 4095) / 4096 + (file[1].len - 20 + 4095) / 4096);
	unsigned answers = m.answers, transfers = m.transfers;
	CHECK(answers == transfers && answers > 10);
	model_usb_reset(&m);            /* it is back */
	unsigned before = m.answers;
	CHECK(identify() == BTFW_RUNNING && m.answers == before && !said[0]);
	model_power_off(&m);
	CHECK(load() == 0 && m.running && !m.violation[0]);

	start(); m.eager = true;        /* gone before it hears the last request */
	CHECK(load() == 0 && m.running && !m.violation[0]);
	start(); model_set(&m, "mode", "0x8e");          /* patched already, in normal mode already */
	CHECK(load() == 0 && m.running && !m.violation[0] && m.pieces == 1);
	start(); model_set(&m, "mode", "0xc3");          /* stopped before the last steps */
	CHECK(load() == 0 && m.running && !m.violation[0] && m.pieces == 1);
	start(); model_set(&m, "mode", "0x4e");          /* settings without a patch */
	CHECK(load() == 0 && m.running && !m.violation[0] && m.pieces > 1);
	start(); m.stubborn = true;
	CHECK(load() == 0 && !m.running && !m.violation[0]);
	model_usb_reset(&m);
	CHECK(identify() == BTFW_NEEDS && !m.violation[0]);
	/* the chip is as new as the file, or newer */
	for (uint32_t more = 0; more < 2; more++) {
		start(); m.revision = chip->build + more;
		CHECK(load() == BTFW_NOT_NEEDED && !m.pieces && !m.running && !m.violation[0]);
	}
	/* chips nobody has files for */
	static const struct { uint32_t rom; uint8_t clock; } odd[] = { { 0, 0 }, { 0xffffffff, 0xff }, { 0x01020202, 0 }, { 0, 3 }, { 0, 2 }, { 0, 0xff } };
	for (unsigned i = 0; i < sizeof odd / sizeof *odd; i++) {
		start();
		if (i < 3)
			m.chip = odd[i].rom;
		m.clock = odd[i].clock;
		if (i == 0)
			m.clock = chip->clock;
		CHECK(identify() == BTFW_REFUSED && !b.nfiles && !m.pieces && !m.violation[0] && strstr(said, "no firmware"));
	}
	/* each answer once lost, wrong, cut short: either the chip runs, or it is told so and the next try works */
	for (unsigned n = 1; n <= answers + 1; n++)
		for (int f = 0; f < 3; f++) {
			start();
			m.forget = n % 2;
			*(f == 0 ? &m.lose : f == 1 ? &m.bad : &m.junk) = (int)n;
			int r = load();
			CHECK((r == 0 || (r == -1 && !m.running)) && !m.violation[0] && m.now < 6000);
			CHECK(n > 4 || r == 0);         /* the questions at the start are asked again */
			CHECK(n + 4 <= answers || n == answers || m.running);   /* so are the last ones */
			m.lose = m.bad = m.junk = 0;
			model_usb_reset(&m);
			if (!m.running)
				CHECK(load() == 0 && !m.violation[0]);
			CHECK(m.running);
		}
	/* pulled out at each transfer */
	for (unsigned n = 1; n <= transfers; n++) {
		start();
		m.gone = (int)n;
		int r = load();
		CHECK(!m.running && !m.violation[0] && m.now < 1100 && (r == 0) == (n + 2 >= transfers - 1));
	}
	/* never the same twice: not believed. Never an answer: not for ever */
	start();
	m.lose = -1;
	struct btfw_ops deaf = ops;
	for (int i = 0; i < 2; i++) {
		start();
		lacking = b.files[i];
		CHECK(identify() == BTFW_REFUSED && !b.nfiles);
		lacking = 0;
	}
	int silent(void *, uint8_t, uint8_t, uint16_t, uint16_t, uint8_t *, uint32_t, uint32_t);
	deaf.setup = silent;
	btfw_init(&b, &deaf, 0, BTFW_QUALCOMM, 0xe004);
	CHECK(btfw_identify(&b) == BTFW_FAILED && m.now < 5000);
	int restless(void *, uint8_t, uint8_t, uint16_t, uint16_t, uint8_t *, uint32_t, uint32_t);
	deaf.setup = restless;
	btfw_init(&b, &deaf, 0, BTFW_QUALCOMM, 0xe004);
	CHECK(btfw_identify(&b) == BTFW_FAILED && strstr(said, "never the same"));
	int clipped(void *, uint8_t, uint8_t, uint16_t, uint16_t, uint8_t *, uint32_t, uint32_t);
	deaf.setup = clipped;
	start();
	btfw_init(&b, &deaf, 0, BTFW_QUALCOMM, 0xe004);
	CHECK(btfw_identify(&b) == BTFW_FAILED && !m.pieces);

	/* damaged files: never a read outside, never a byte to the chip from a patch for another one */
	for (int i = 0; i < 2; i++) {
		uint8_t *whole = file[i].d;
		size_t len = file[i].len;
		for (size_t n = 0; n < len; n += n < 60 ? 1 : 1 + len / 31) {
			file[i].d = whole;
			file[i].len = len;
			start();                        /* the model knows the whole one */
			file[i].d = malloc(n ? n : 1);
			memcpy(file[i].d, whole, n);
			file[i].len = n;
			int r = load();
			CHECK(i == 0 ? r == -1 && !m.pieces : n <= 20 ? r == -1 && !m.pieces : r <= 0);
			free(file[i].d);
		}
		file[i].d = whole;
		file[i].len = len;
	}
	start();
	uint8_t *f = file[0].d, old = f[file[0].len - 8];
	f[file[0].len - 8] ^= 1;
	CHECK(load() == -1 && !m.pieces && strstr(said, " is for "));
	f[file[0].len - 8] = old;
	/* nothing but a trailer that is right */
	start();
	size_t all = file[0].len;
	file[0].d += all - 24;
	file[0].len = 24;
	CHECK(load() == -1 && m.traced == 0);
	file[0].d = f;
	file[0].len = all;
	start();
	const uint8_t *keep = file[1].d;
	file[1].d = 0;
	CHECK(load() == -1 && !m.pieces);
	file[1].d = (uint8_t *)(uintptr_t)keep;
}

static void rome(void)
{
	start();
	m.gone = 1 << 30;
	CHECK(identify() == BTFW_NEEDS && b.stays && b.nfiles == 2 && !strcmp(b.files[0], file[0].name) && !strcmp(b.files[1], file[1].name));
	unsigned asked = m.answers;
	CHECK(asked == 4 && !m.traced);                 /* questions only */
	CHECK(btfw_load(&b) == 0 && m.running && !m.away && !m.resets && !m.violation[0] && !m.nev);
	CHECK(m.pieces == (file[0].len - 28 + 4095) / 4096 + (file[1].len - 4 + 4095) / 4096);
	unsigned answers = m.answers, transfers = m.transfers, traced = m.traced;
	uint64_t sum = m.trace;
	/* the USB release never changes, the chip's own state tells: also after a reset of the bus that costs it nothing */
	CHECK(identify() == BTFW_RUNNING && !b.nfiles);
	model_usb_reset(&m);
	CHECK(identify() == BTFW_RUNNING && btfw_settle(&b) == 0 && m.traced == traced && m.trace == sum && !said[0]);
	m.forget = true;
	model_usb_reset(&m);
	CHECK(load() == 0 && m.running && !m.violation[0]);
	model_power_off(&m);
	CHECK(load() == 0 && m.running && !m.violation[0]);

	start(); model_set(&m, "mode", "0x80");         /* only the settings are lacking */
	CHECK(load() == 0 && m.running && !m.violation[0] && m.pieces == (file[1].len - 4 + 4095) / 4096);
	/* takes both and never says a word: a failure, not for ever, and not taken for running by us */
	start(); m.stubborn = true;
	CHECK(load() == -1 && !m.violation[0] && m.now < 7000 && strstr(said, "no answer to a reset"));
	/* the same requests must not mix up the two kinds */
	static const uint32_t odd[] = { 0, 0x100, 0x202, 0x303, 0xffff, 0x10000, 0x00130200, 0xffffffff };
	for (unsigned i = 0; i < sizeof odd / sizeof *odd; i++) {
		start();
		m.chip = odd[i];
		CHECK(identify() == BTFW_REFUSED && !b.nfiles && !m.traced && !m.violation[0] && strstr(said, "no firmware"));
		CHECK(b.stays == (odd[i] && odd[i] < 0x10000));
	}
	for (int i = 0; i < 2; i++) {
		start();
		lacking = b.files[i];
		CHECK(identify() == BTFW_REFUSED && !b.nfiles);
		lacking = 0;
	}
	/* each answer once lost, wrong, cut short: it runs, or it is told so and the next try works, with and without the memory of it */
	for (unsigned n = 1; n <= answers + 1; n++)
		for (int f = 0; f < 6; f++) {
			start();
			m.forget = f > 2;
			*(f % 3 == 0 ? &m.lose : f % 3 == 1 ? &m.bad : &m.junk) = (int)n;
			int r = load();
			CHECK((r == 0) == m.running || (n == answers && r == -1));
			CHECK(!m.violation[0] && m.now < 9000);
			m.lose = m.bad = m.junk = 0;
			model_usb_reset(&m);
			enum btfw_state st = identify();
			CHECK(m.running ? st == BTFW_RUNNING : st == BTFW_NEEDS);
			if (st == BTFW_NEEDS)
				CHECK(btfw_load(&b) == 0);
			CHECK(m.running && btfw_settle(&b) == 0 && !m.violation[0]);
		}
	/* pulled out at each transfer */
	for (unsigned n = 1; n <= transfers; n++) {
		start();
		m.gone = (int)n;
		CHECK(load() != 0 && !m.violation[0] && m.now < 5100);
	}
	/* short files and missing ones: never a byte to the chip */
	for (int i = 0; i < 2; i++) {
		uint8_t *whole = file[i].d;
		size_t len = file[i].len;
		for (size_t n = 0; n <= (i ? 4 : 28); n++) {
			start();
			file[i].d = malloc(n ? n : 1);
			memcpy(file[i].d, whole, n);
			file[i].len = n;
			CHECK(load() == -1 && !m.traced && strstr(said, "is no firmware"));
			free(file[i].d);
			file[i].len = len;
		}
		file[i].d = 0;
		start();
		CHECK(load() == -1 && !m.traced);
		file[i].d = whole;
	}
}

int silent(void *c, uint8_t t, uint8_t r, uint16_t v, uint16_t i, uint8_t *d, uint32_t n, uint32_t ms)
{
	(void)c; (void)t; (void)r; (void)v; (void)i; (void)d; (void)n;
	m.now += ms;
	return BTFW_TIMEOUT;
}
int restless(void *c, uint8_t t, uint8_t r, uint16_t v, uint16_t i, uint8_t *d, uint32_t n, uint32_t ms)
{
	static uint8_t k;
	(void)c; (void)t; (void)r; (void)v; (void)i; (void)ms;
	memset(d, ++k, n);
	return (int)n;
}

int clipped(void *c, uint8_t t, uint8_t r, uint16_t v, uint16_t i, uint8_t *d, uint32_t n, uint32_t ms)
{
	int k = op_setup(c, t, r, v, i, d, n, ms);
	return k > 0 ? k - 1 : k;
}

int main(int argc, char **argv)
{
	unsigned kinds = 0;
	for (unsigned i = 0; i < sizeof chips / sizeof *chips; i++) {
		chip = &chips[i];
		make(argc > 1 ? argv[1] : 0);
		if (argc > 2)
			as_freebsd(argv[2]);
		one();
		free(file[0].d);
		free(file[1].d);
		kinds++;
	}
	for (unsigned i = 0; i < sizeof romes / sizeof *romes; i++) {
		chip = &romes[i];
		make(argc > 1 ? argv[1] : 0);
		rome();
		free(file[0].d);
		free(file[1].d);
		kinds++;
	}
	printf("qualcomm: %u chips, %d checks, %d failed\n", kinds, checks, fails);
	return fails != 0;
}
