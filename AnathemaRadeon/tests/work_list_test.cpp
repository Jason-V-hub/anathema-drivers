// SPDX-License-Identifier: MIT
// What the registry says of the chip's work: AnathemaRadeon::serializeProperties itself, cut out of AnathemaRadeon.cpp by run.sh (serialize.inc).
// The totals always, the list of programs only with radeonprograms=1.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static const char *arg;		/* radeonprograms=, NULL: not given */
[[maybe_unused]] static bool PE_parse_boot_argn(const char *n, void *v, int) { if (arg == nullptr || strcmp(n, "radeonprograms")) return false; *(uint32_t *)v = (uint32_t)atoi(arg); return true; }

static int held, no_memory;	/* what the function has allocated and not given back */
#define IONewZero(t, n) (no_memory ? (t *)nullptr : (held++, (t *)calloc(n, sizeof(t))))
#define IODelete(p, t, n) (held--, free(p))
struct OSString { std::string s; static OSString *withCString(const char *c) { held++; return new OSString{c}; } void release() { held--; delete this; } };
struct OSArray { std::vector<std::string> v; static OSArray *withCapacity(int) { held++; return new OSArray; } void setObject(OSString *o) { v.push_back(o->s); } void release() { held--; delete this; } };
#define OSSafeReleaseNULL(o) do { if (o) (o)->release(); (o) = nullptr; } while (0)
struct OSSerialize {};
struct IOService {
	std::map<std::string, std::string> text;
	std::map<std::string, std::vector<std::string>> lists;
	void setProperty(const char *k, const char *v) { text[k] = v; }
	void setProperty(const char *k, OSArray *a) { lists[k] = a->v; }
	virtual bool serializeProperties(OSSerialize *) const { return true; }
	virtual ~IOService() {}
};
struct AnathemaRadeon : IOService { bool serializeProperties(OSSerialize *s) const override; };

struct xkpi_work { int pid, system; uint64_t jobs, ran; };
static int programs;		/* so many are connected */
static int xkpi_apps_use(uint64_t *v) { for (int i = 0; i < 8; i++) v[i] = i; return 8; }
static int xkpi_apps_work(uint64_t *v, xkpi_work *w, int max)
{
	int n = programs < max ? programs : max;
	v[0] = 7, v[1] = 7000, v[2] = 3, v[3] = 3000;
	for (int i = 0; i < n; i++)
		w[i] = { 100 + i, i == 0, (uint64_t)i, (uint64_t)i * 1000 };
	return n;
}
#pragma clang diagnostic ignored "-Wformat"
bool
#include "serialize.inc"

static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("work_list_test.cpp:%d: %s (radeonprograms=%s)\n", __LINE__, #x, arg ? arg : "-"); } } while (0)

int main()
{
	const char *args[] = { nullptr, "0", "1" };

	for (const char *a : args)
		for (int nomem = 0; nomem < 2; nomem++)
			for (int n : { 0, 2, 100 }) {
				AnathemaRadeon r;
				OSSerialize s;
				const bool list = a != nullptr && !strcmp(a, "1") && !nomem;
				arg = a, no_memory = nomem, programs = n;
				CHECK(r.serializeProperties(&s));
				CHECK(r.text["AnathemaRadeonWork"] == "graphics 7 jobs, 7 us; compute 3 jobs, 3 us");
				CHECK(r.text.count("AnathemaRadeonUse") == 1);
				CHECK(r.lists.count("AnathemaRadeonPrograms") == (list ? 1u : 0u));
				for (auto &t : r.text)
					CHECK(t.second.find("pid") == std::string::npos);
				if (list) {
					auto &l = r.lists["AnathemaRadeonPrograms"];
					CHECK(l.size() == (size_t)(n < 64 ? n : 64));
					if (n > 1)
						CHECK(l[0] == "pid 100 (system): 0 jobs, 0 us" && l[1] == "pid 101: 1 jobs, 1 us");
				}
				CHECK(held == 0);
			}
	printf("work list: %s\n", bad ? "FAILED" : "the totals always, programs only with radeonprograms=1");
	return bad != 0;
}
