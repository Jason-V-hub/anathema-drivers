// histcheck.cpp: the history and the previous record from boot to boot, through persist_open() and persist_close() of src/kext/persist.cpp.
// Whatever was in the files before: this boot's line is the last one, nothing old is behind it, no line is there twice. Run by build.sh.
// SPDX-License-Identifier: MIT
#include <map>
#include <string>
#include <vector>
#include "kernel.h"
// what persist.cpp needs of kext.h, without the IOKit classes in it
#define NVCLEAN_KEXT_H
#include "../mk.h"
#include "accelkeep.h"
uint64_t mk_load_ns(void);
bool screen_wanted(void);
void persist_close(void);
#include PERSIST

struct File { std::string d; uint32_t vid = 1; };
static std::map<std::string, File> disk;
static int fails, setattrFails;
static uint32_t clock_s = 1767139200;
#define CHECK(x) do { if (!(x)) { printf("FAIL histcheck: %s: %s (line %d)\n", what, #x, __LINE__); fails++; } } while (0)

IOLock *IOLockAlloc() { return (IOLock *)malloc(1); }
IOSimpleLock *IOSimpleLockAlloc() { return (IOSimpleLock *)malloc(1); }
int vnode_open(const char *path, int flags, int, int, vnode_t *v, vfs_context_t)
{
	if (!disk.count(path) && !(flags & O_CREAT)) return ENOENT;
	*v = &disk[path];               // O_TRUNC: nothing happens
	return 0;
}
int vnode_close(vnode_t, int, vfs_context_t) { return 0; }
int vnode_isreg(vnode_t) { return 1; }
uint32_t vnode_vid(vnode_t v) { return v->vid; }
int vnode_getwithvid(vnode_t v, uint32_t vid) { return v->vid == vid ? 0 : ENOENT; }
int vnode_put(vnode_t) { return 0; }
int vnode_getattr(vnode_t, vnode_attr *, vfs_context_t) { return EIO; }
int vnode_setattr(vnode_t v, vnode_attr *a, vfs_context_t)
{
	if (setattrFails) return EIO;
	if (a->va_active) v->d.resize((size_t)a->va_data_size);
	return 0;
}
uio_t uio_create(int, off_t at, int, int how) { return new Uio{how == UIO_WRITE, at, nullptr, 0}; }
void uio_addiov(uio_t u, uintptr_t p, size_t n) { u->p = (char *)p; u->left = n; }
size_t uio_resid(uio_t u) { return u->left; }
void uio_free(uio_t u) { delete u; }
int VNOP_READ(vnode_t v, uio_t u, int, vfs_context_t)
{
	size_t at = (size_t)u->at, n = at < v->d.size() ? v->d.size() - at : 0;
	if (n > u->left) n = u->left;
	memcpy(u->p, v->d.data() + at, n);
	u->left -= n;
	return 0;
}
int VNOP_WRITE(vnode_t v, uio_t u, int, vfs_context_t)
{
	if (v->d.size() < (size_t)u->at + u->left) v->d.resize((size_t)u->at + u->left);
	memcpy(&v->d[(size_t)u->at], u->p, u->left);
	u->left = 0;
	return 0;
}
int VNOP_IOCTL(vnode_t, int, void *, int, vfs_context_t) { return 0; }
vfs_context_t vfs_context_create(vfs_context_t) { return (vfs_context_t)1; }
void vfs_context_rele(vfs_context_t) {}

extern "C" {
const uint8_t *cs_get_cdhash(proc_t) { return nullptr; }
uint64_t proc_uniqueid(proc_t) { return 0; }
vnode_t proc_getexecutablevnode(proc_t) { return nullptr; }
void mk_log(const char *, ...) {}
void mk_console(const char *, ...) {}
void mk_stack_probe(const char *) {}
uint64_t mk_boot_arg(const char *, uint64_t def) { return def; }
uint64_t mk_now_ns(void) { static uint64_t t; return t += 1000; }
void mk_wall_time(uint32_t *s, uint32_t *us) { *s = clock_s; *us = 0; }
int mk_thread_start(mk_thread_fn *, void *) { return 1; }       // no writer, no flusher: persist_open() and persist_close() write themselves
uint32_t mk_start_limit_s(void) { return 60; }
void *mk_alloc(size_t size) { abort(); }
void mk_free(void *p, size_t size) { abort(); }
}
uint64_t mk_load_ns(void) { return 1000000; }
bool screen_wanted(void) { return true; }
void persist_field(const char *rec, const char *key, char *out, size_t size)
{
	const std::string r = std::string("\n") + rec, k = std::string("\n") + key + " ";
	const size_t a = r.find(k);
	const std::string v = a == r.npos ? "" : r.substr(a + k.size(), r.find('\n', a + 1) - a - k.size());
	snprintf(out, size, "%s", v.c_str());
}

typedef std::vector<std::string> Lines;
static Lines lines(const std::string &s)
{
	Lines r;
	for (size_t i = 0, e; i < s.size(); i = e + 1) { e = s.find('\n', i); if (e == s.npos) e = s.size(); r.push_back(s.substr(i, e - i)); }
	return r;
}
static std::string date() { char d[24]; mk_date(d, sizeof(d)); return d; }
static std::string padded(std::string s) { s.resize(kHistLine - 1, ' '); return s + "\n"; }
// an old boot's line, told from the others by its number in the date's place
static std::string old(int n)
{
	char l[kHistLine];
	snprintf(l, sizeof(l), "%-12s %-19d %-8s lit 1.000 s", "aaaaaaaaaaaa", n, "ok");
	return padded(l);
}

// One boot; then the history has the comment, the wanted number of old boots and this one's line, and ends there.
static void boot(const char *what, size_t olds)
{
	clock_s += 60;
	const std::string before = disk[kPath].d;
	strlcpy(result, "running", sizeof(result));
	persist_init(nullptr);
	persist_open(0);
	persist_close();
	const std::string &h = disk[kHistPath].d;
	const Lines l = lines(h);
	std::map<std::string, int> seen;
	int twice = 0;
	for (auto &x : l) twice += seen[x.substr(0, 32)]++ > 0;
	printf("%-58s %3zu lines, %5zu bytes, this boot's is %s\n", what, l.size(), h.size(), !l.empty() && l.back().find(date()) != std::string::npos ? "the last" : "NOT the last");
	CHECK(!l.empty() && l.back().find(date()) != std::string::npos);
	CHECK(l.size() == olds + 2 && h.size() == (olds + 2) * kHistLine);
	CHECK(!twice);
	CHECK(disk[kPath].d.size() == kRecord);
	if (!before.empty()) CHECK(disk[kPrevPath].d == before);
}

int main()
{
	const std::string note = padded("# nvclean");
	std::string &h = disk[kHistPath].d;
	for (size_t i = 0; i < 103; i++) if (i < 2 || i > 97) boot("a boot", i < 99 ? i : 99); else { clock_s += 60; strlcpy(result, "running", sizeof(result)); persist_init(nullptr); persist_open(0); persist_close(); }

	h += "somebody's own line\n";
	boot("a full file and a line of somebody else", 99);
	boot("the boot after it", 99);

	h = note; for (int i = 0; i < 150; i++) h += old(i);
	boot("150 boots", 99);
	{ const char *what = "150 boots"; CHECK(lines(h)[1].find(" 51 ") != std::string::npos); }

	h = note + old(1) + old(2) + std::string(30000, ' ') + "\n";
	boot("two boots and 30000 blanks", 2);
	boot("the boot after it", 3);

	h = note + old(1) + std::string(5 * kHistLine, '\0') + old(2);
	boot("a hole, and the line it runs into (left out)", 1);

	h = note; for (int i = 0; i < 300; i++) h += old(i);
	boot("300 boots, more than is read", 99);

	setattrFails = 1;
	h = note; for (int i = 0; i < 150; i++) h += old(i);
	persist_init(nullptr); persist_open(0); persist_close();
	{ const char *what = "the file cannot be cut"; CHECK(h.size() == 151 * kHistLine && h.find(date()) != std::string::npos); }
	printf(fails ? "histcheck: %d FAILED\n" : "histcheck: all passed\n", fails);
	return fails != 0;
}
