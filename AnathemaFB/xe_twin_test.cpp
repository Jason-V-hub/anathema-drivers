// Host test of the surface twins on Intel Xe: AnathemaFB.cpp's own table, show, release and calls (glue_parts.sh cuts them out) on hw_gen12.cpp's
// own flip, with the Metal layer's side of it (texture.mm, readbackSurfaceIn) in a few lines. A picture is a number that only grows. The rule:
// the screen never goes back to an older picture, and it has the newest one after at most three frames.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main gen12_main
#include "gen12_test.cpp"
#undef main
#pragma GCC diagnostic pop
#include <map>
#include <string>
#pragma GCC diagnostic ignored "-Wunused-variable"

struct IOLock { bool held; };
static void IOLockLock(IOLock *l) { CHECK(!l->held); l->held = true; }
static void IOLockUnlock(IOLock *l) { CHECK(l->held); l->held = false; }
static uint64_t clockNs = 1000000000000ull;
#define mach_absolute_time() clockNs
static void absolutetime_to_nanoseconds(uint64_t t, uint64_t *ns) { *ns = t; }
enum { kIOReturnBadArgument = 100, kIOReturnNotReady };
struct OSSymbol { std::string s; bool isEqualTo(const char *o) const { return s == o; } };
struct AnaScanoutFrame { uint32_t sid, w, h, stride; OSObject *surface; IOMemoryDescriptor *md; uint64_t mdOffset, seq; uint32_t addressFormat, compression; };
class IOService {};
#if __has_include("../shared/xe_twin.h")
#include "../shared/xe_twin.h"
#endif
[[maybe_unused]] static bool gMarksAsked;
#include "xe_table.inc"

struct AnathemaFB : IOService {
	FBHW hw; bool shadow = true, poweredOff = false;
	IOReturn show(AnaScanoutFrame *f) {
		AnathemaFB *fb = this;
#include "xe_show.inc"
		return kIOReturnUnsupported;
	}
	void release() {
		AnathemaFB *fb = this;
#include "xe_release.inc"
	}
	IOReturn call(const char *what, void *p1, void *p2) {
		const OSSymbol sym{what}, *name = &sym;
#include "xe_calls.inc"
		return kIOReturnUnsupported;
	}
};

static AnathemaFB fb;
static IOPCIDevice pci;
static const uint32_t kW = 1920, kH = 1080, kRow = 7680;
static const uint64_t kBytes = kRow * kH;
static uint64_t nextPA = 0x100000000ull;
static std::map<IOMemoryDescriptor *, int> picture;    // what each memory holds
static int screen, newest;                             // on the screen; the last one drawn
static bool switchedOff;                               // debug.anathema_xetwin=0, as AnathemaXe passes calls on then

static IOMemoryDescriptor *memory(uint64_t at = 0) { auto *m = new IOMemoryDescriptor(at ? at : nextPA, kBytes); nextPA += 0x1000000; picture[m] = 0; return m; }
static void gone(IOMemoryDescriptor *m) { picture.erase(m); m->release(); }

static uint32_t ask(uint32_t op, uint32_t sid, IOMemoryDescriptor *md = nullptr)
{
	if (switchedOff && op != 2) return 0;
	AnaIntelTwinReq r = {};
	r.sid = sid; r.md = md; r.size = kBytes; r.stride = kRow;
	return fb.call("AnathemaFBSurfaceTwin", (void *)(uintptr_t)op, &r) ? 0 : r.state;
}

struct Surface {
	uint32_t sid; IOMemoryDescriptor *pages, *twin; bool layer, twinSet = false, lost = false;
	explicit Surface(uint32_t id, uint64_t twinAt = 0, bool gpu = true) : sid(id), pages(memory()), twin(memory(twinAt)), layer(gpu) {}
	~Surface() { gone(pages); gone(twin); }
	void draw() {
		const int n = ++newest;
		if (!layer) { picture[pages] = n; return; }       // drawn by the processor: nobody asks about a twin
		const uint32_t state = ask(0, sid);
		if (twinSet && !(state & 2)) twinSet = false, lost = true;
		if (state) { picture[twin] = n; if (twinSet) return; }
		picture[pages] = n;
		if (state) twinSet = ask(1, sid, twin) & 2;
		if (lost) { if (!twinSet) ask(2, sid); lost = false; }
	}
	void show(uint32_t w = kW, uint32_t h = kH) {
		clockNs += 16000000;
		AnaScanoutFrame f = {sid, w, h, kRow, nullptr, pages, 0, 0, 0, 0};
		const IOReturn r = fb.show(&f);
		int now = screen;
		if (r) now = picture[pages];                       // the accelerator copies the pages
		else if (f.seq) {
			const uint64_t e = reg(kEntries + (reg(0x7019c) - 0x40000000) / 4096 * 8) | (uint64_t)reg(kEntries + (reg(0x7019c) - 0x40000000) / 4096 * 8 + 4) << 32;
			now = -1;
			for (auto &p : picture) if (p.first->pa == (e & 0x7ffffff000ull)) now = p.second;
			reg(0x701ac) = reg(0x7019c);
			CHECK(now >= 0);                               // memory that is still somebody's
		}
		if (now < screen) printf("surface %u: picture %d on the screen after %d\n", sid, now, screen), exit(1);
		screen = now;
	}
	void frame(uint32_t w = kW, uint32_t h = kH) { draw(); show(w, h); }
};
static void current(const char *what) { if (screen != newest) printf("%s: picture %d on the screen, %d was drawn\n", what, screen, newest), exit(1); }

static void begin()
{
	start(&fb.hw, &pci);
	gMarksLock = new IOLock();
	fb.poweredOff = switchedOff = false;
	for (uint32_t sid = 0; sid < 64; sid++) ask(2, sid);
	clockNs += 60000000000ull;
	newest = screen = 0;
}
static void finish() { fb.release(); fb.call("AnathemaFBSurfaceTwinDrop", nullptr, nullptr); delete gMarksLock; gMarksLock = nullptr; CHECK(!bound()); }

static int only;
#define CASE(n, name) for (bool go = !only || only == (n); go && (printf("  %s\n", name), fflush(stdout), begin(), true); finish(), go = false)

int main(int argc, char **argv)
{
	only = argc > 1 ? atoi(argv[1]) : 0;
	CASE(1, "three surfaces in turn: shown from their twins, nothing in the pages any more") {
		Surface a(1), b(2), c(3);
		for (int i = 0; i < 30; i++) { a.frame(); b.frame(); c.frame(); current("in turn"); }
		CHECK(a.twinSet && b.twinSet && c.twinSet && picture[a.pages] < 10);
	}
	CASE(2, "switched off while twins are shown, and on again") {
		Surface a(1), b(2);
		for (int i = 0; i < 5; i++) a.frame(), b.frame();
		CHECK(a.twinSet);
		switchedOff = true;
		for (int i = 0; i < 3; i++) a.frame(), b.frame();
		current("switched off"); CHECK(!a.twinSet && picture[a.pages] > picture[a.twin]);
		switchedOff = false;
		for (int i = 0; i < 5; i++) a.frame(), b.frame();
		current("on again"); CHECK(a.twinSet);
	}
	CASE(3, "a twin that is set, then a frame of another size than the screen's") {
		Surface a(1);
		for (int i = 0; i < 5; i++) a.frame();
		CHECK(a.twinSet);
		CHECK(gen12SetMode(&fb.hw, 1));
		for (int i = 0; i < 3; i++) a.frame();
		current("another size");
		CHECK(gen12SetMode(&fb.hw, 0));
		for (int i = 0; i < 6; i++) a.frame();
		current("back again"); CHECK(a.twinSet);
	}
	CASE(4, "the pipe is closed and opened: the frame that was drawn before is shown again") {
		Surface a(1);
		for (int i = 0; i < 5; i++) a.frame();
		fb.release();
		a.show(); current("opened again");
		for (int i = 0; i < 3; i++) a.frame();
		current("opened again");
	}
	CASE(5, "the machine sleeps while twins are shown") {
		Surface a(1);
		for (int i = 0; i < 5; i++) a.frame();
		fb.poweredOff = true; a.draw(); fb.poweredOff = false;
		for (int i = 0; i < 3; i++) a.frame();
		current("awake");
	}
	CASE(6, "a twin's memory is given back while it is shown") {
		Surface a(1);
		for (int i = 0; i < 5; i++) a.frame();
		CHECK(!fb.call("AnathemaFBSurfaceTwinDrop", a.twin, nullptr));
		CHECK(a.twin->wired);                              // the display keeps it until it shows something else
		a.show();
		for (int i = 0; i < 3; i++) a.frame();
		current("given back");
	}
	CASE(7, "the display server dies with four twins; the next one gets the same numbers, and draws one of them without the GPU") {
		{ Surface a(1), b(2), c(3), d(4);
		  for (int i = 0; i < 5; i++) { a.frame(); b.frame(); c.frame(); d.frame(); }
		  CHECK(d.twinSet);
		  for (Surface *s : {&a, &b, &c, &d}) fb.call("AnathemaFBSurfaceTwinDrop", s->twin, nullptr);
		  fb.call("AnathemaFBSurfaceTwinDrop", nullptr, nullptr); }
		Surface a(1, 0, false), b(9);
		for (int i = 0; i < 5; i++) { a.frame(); current("the next server"); b.frame(); }
		current("the next server"); CHECK(b.twinSet);
	}
	CASE(8, "calls with values that do not fit") {
		Surface a(1); a.frame();
		auto set = [&](uint32_t sid, uint64_t off, uint64_t size, uint32_t stride, IOMemoryDescriptor *md) { AnaIntelTwinReq r = {}; r.sid = sid; r.off = off; r.size = size; r.stride = stride; r.md = md; return fb.call("AnathemaFBSurfaceTwin", (void *)1, &r); };
		CHECK(set(0, 0, kBytes, kRow, a.twin) && set(1, 0, kBytes, kRow, nullptr) && set(1, 1, kBytes - 4096, kRow, a.twin) && set(1, 4096, kBytes, kRow, a.twin) &&
		      set(1, ~4095ull, kBytes, kRow, a.twin) && set(1, 0, kBytes, 7681, a.twin) && set(1, 0, 4096, kRow, a.twin) && set(1, 0, 0, kRow, a.twin) && set(1, 0, kBytes, 0, a.twin));
		CHECK(set(77, 0, kBytes, kRow, a.twin));           // never on the screen
		CHECK(!set(1, 0, kRow, kRow, a.twin));             // too short for the screen: never shown
		const int was = screen; a.show(); CHECK(screen == was);
		CHECK(!fb.call("AnathemaFBSurfaceTwin", (void *)2, [] { static AnaIntelTwinReq r; r.sid = 1; return &r; }()));
	}
	CASE(9, "memory the display engine cannot reach: the pages again, without an old picture in between") {
		Surface a(1, 1ull << 39), b(2);
		for (int i = 0; i < 4; i++) { a.frame(); b.frame(); }
		for (int i = 0; i < 4; i++) { a.frame(); current("refused"); b.frame(); current("refused"); }
		CHECK(!a.twinSet && !b.twinSet);                   // and no more of them on this boot, so this case is the last one
	}
	CHECK(picture.empty());
	printf("xe twins: ok\n");
}
