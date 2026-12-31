/* Host test of taskport.c: each rule of spec 27, 6, one row each. */
#include <stdio.h>
#include <string.h>
#include "../taskport.h"
static int fails;
#define ROOT 1
#define SELF 2
#define KERNEL 4
#define PLATFORM 8
#define RESTRICTED 16
#define GTA ANX_TP_CS_GET_TASK_ALLOW
#define HARD ANX_TP_CS_RUNTIME
static const struct { const char *what; int flavor; unsigned held; int how; unsigned flags; enum anx_tp_rule want; } T[] = {
    {"name port of a system program", ANX_TP_NAME, 0, PLATFORM, HARD, ANX_TP_ALLOWED},
    {"name port of the kernel", ANX_TP_NAME, 0, KERNEL, 0, ANX_TP_ALLOWED},
    {"itself, hardened", ANX_TP_CONTROL, 0, SELF, HARD, ANX_TP_ALLOWED},
    {"plain program", ANX_TP_CONTROL, 0, 0, 0, ANX_TP_PLAIN},
    {"plain program, read", ANX_TP_READ, 0, 0, 0, ANX_TP_PLAIN},
    {"plain program, root", ANX_TP_CONTROL, 0, ROOT, 0, ANX_TP_ALLOWED},
    {"plain program, debugger", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER, 0, 0, ANX_TP_ALLOWED},
    {"permits it", ANX_TP_CONTROL, 0, 0, GTA, ANX_TP_ALLOWED},
    {"permits it, hardened", ANX_TP_CONTROL, 0, 0, GTA | HARD, ANX_TP_ALLOWED},
    {"permits it, system program", ANX_TP_CONTROL, 0, PLATFORM, GTA, ANX_TP_ALLOWED},
    {"permits it, restricted", ANX_TP_CONTROL, 0, RESTRICTED, GTA, ANX_TP_ALLOWED},
    {"hardened", ANX_TP_CONTROL, 0, 0, HARD, ANX_TP_HARDENED},
    {"hardened, root", ANX_TP_CONTROL, 0, ROOT, HARD, ANX_TP_HARDENED},
    {"hardened, root, inspect", ANX_TP_INSPECT, 0, ROOT, HARD, ANX_TP_HARDENED},
    {"hardened, debugger", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER, 0, HARD, ANX_TP_ALLOWED},
    {"hardened, root debugger as root", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER_ROOT, ROOT, HARD, ANX_TP_ALLOWED},
    {"hardened, root debugger as user", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER_ROOT, 0, HARD, ANX_TP_HARDENED},
    {"hardened, reader as root, read", ANX_TP_READ, ANX_TP_E_READER_ROOT, ROOT, HARD, ANX_TP_ALLOWED},
    {"hardened, reader as root, control", ANX_TP_CONTROL, ANX_TP_E_READER_ROOT, ROOT, HARD, ANX_TP_HARDENED},
    {"hardened, reader as user, read", ANX_TP_READ, ANX_TP_E_READER_ROOT, 0, HARD, ANX_TP_HARDENED},
    {"restricted", ANX_TP_CONTROL, 0, 0 | RESTRICTED, 0, ANX_TP_RESTRICTED},
    {"restricted, root", ANX_TP_CONTROL, 0, ROOT | RESTRICTED, 0, ANX_TP_RESTRICTED},
    {"system program", ANX_TP_CONTROL, 0, PLATFORM, 0, ANX_TP_PLATFORM},
    {"system program, root, read", ANX_TP_READ, 0, PLATFORM | ROOT, 0, ANX_TP_PLATFORM},
    {"system program, debugger", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER, PLATFORM | ROOT, 0, ANX_TP_PLATFORM_DEBUGGER},
    {"system program, holder", ANX_TP_CONTROL, ANX_TP_E_CONTROL, PLATFORM, HARD, ANX_TP_ALLOWED},
    {"system program, control holder reads", ANX_TP_READ, ANX_TP_E_CONTROL, PLATFORM, 0, ANX_TP_ALLOWED},
    {"system program, reader reads", ANX_TP_READ, ANX_TP_E_READ, PLATFORM, 0, ANX_TP_ALLOWED},
    {"system program, reader wants control", ANX_TP_CONTROL, ANX_TP_E_READ, PLATFORM, 0, ANX_TP_PLATFORM},
    {"system program, inspector inspects", ANX_TP_INSPECT, ANX_TP_E_INSPECT, PLATFORM, 0, ANX_TP_ALLOWED},
    {"system program, inspector reads", ANX_TP_READ, ANX_TP_E_INSPECT, PLATFORM, 0, ANX_TP_PLATFORM},
    {"kernel, root", ANX_TP_READ, 0, KERNEL | ROOT, 0, ANX_TP_KERNEL},
    {"kernel, debugger", ANX_TP_CONTROL, ANX_TP_E_DEBUGGER, KERNEL | ROOT, 0, ANX_TP_KERNEL},
    {"kernel, holder", ANX_TP_CONTROL, ANX_TP_E_CONTROL, KERNEL, 0, ANX_TP_ALLOWED},
};
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", "taskport_test.c", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static unsigned bit(const char *name) {
    for (const struct anx_tp_key *k = anx_tp_keys; k->name; k++) if (!strcmp(k->name, name)) return k->bit;
    return 0;
}
int main(void) {
    unsigned second = 0, lines = 0, n = 0;
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        struct anx_tp_ask a = {T[i].flavor, !!(T[i].how & SELF), !!(T[i].how & ROOT), T[i].held, !!(T[i].how & KERNEL),
                               !!(T[i].how & PLATFORM), !!(T[i].how & RESTRICTED), T[i].flags};
        CHECK(anx_tp_judge(&a) == T[i].want, "%s: %s, want %s", T[i].what, anx_tp_says(anx_tp_judge(&a)), anx_tp_says(T[i].want));
    }
    CHECK(anx_tp_identity(1, "com.apple.debugserver") == ANX_TP_E_DEBUGGER && anx_tp_identity(1, "com.apple.GPUToolsAgent") == ANX_TP_E_DEBUGGER, "the debugger by name");
    CHECK(anx_tp_identity(1, "com.apple.dtrace") == ANX_TP_E_DEBUGGER_ROOT && anx_tp_identity(1, "com.apple.plockstat") == ANX_TP_E_DEBUGGER_ROOT, "the root debugger by name");
    CHECK(!anx_tp_identity(0, "com.apple.debugserver") && !anx_tp_identity(1, "com.apple.debugserver2") && !anx_tp_identity(1, "com.apple.debug") && !anx_tp_identity(1, 0), "a name counted that must not");
    CHECK(bit("com.apple.system-task-ports") == ANX_TP_E_CONTROL && bit("com.apple.system-task-ports.read") == ANX_TP_E_READ &&
          bit("com.apple.system-task-ports.inspect.safe") == ANX_TP_E_INSPECT && bit("com.apple.private.cs.debugger") == ANX_TP_E_DEBUGGER &&
          bit("com.apple.security.cs.debugger.root") == ANX_TP_E_DEBUGGER_ROOT && bit("com.apple.security.cs.debugger.read.root") == ANX_TP_E_READER_ROOT, "the keys");
    for (int i = 0; i < 100; i++) n += anx_tp_may_log(7, &second, &lines, 8);
    CHECK(n == 8, "%u lines in one second", n);
    CHECK(anx_tp_may_log(8, &second, &lines, 8), "no line in the next second");
    printf("taskport: %zu rows, %d failures\n", sizeof T / sizeof T[0], fails);
    return fails != 0;
}
