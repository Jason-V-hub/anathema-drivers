/* The rules for task ports on a Mac with SIP on, from spec 27, 6. Log only, see taskport.h. */
#include "taskport.h"

const struct anx_tp_key anx_tp_keys[] = {
    {"com.apple.system-task-ports", ANX_TP_E_CONTROL},
    {"com.apple.system-task-ports.safe", ANX_TP_E_CONTROL},
    {"com.apple.system-task-ports.control", ANX_TP_E_CONTROL},
    {"com.apple.system-task-ports.control.safe", ANX_TP_E_CONTROL},
    {"internal.com.apple.system-task-ports.control", ANX_TP_E_CONTROL},
    {"com.apple.system-task-ports.read", ANX_TP_E_READ},
    {"com.apple.system-task-ports.read.safe", ANX_TP_E_READ},
    {"com.apple.system-task-ports.inspect", ANX_TP_E_INSPECT},
    {"com.apple.system-task-ports.inspect.safe", ANX_TP_E_INSPECT},
    {"com.apple.private.cs.debugger", ANX_TP_E_DEBUGGER},
    {"com.apple.private.cs.debugger.safe", ANX_TP_E_DEBUGGER},
    {"com.apple.security.cs.debugger", ANX_TP_E_DEBUGGER},
    {"com.apple.security.cs.debugger.root", ANX_TP_E_DEBUGGER_ROOT},
    {"com.apple.security.cs.debugger.read.root", ANX_TP_E_READER_ROOT},
    {0, 0},
};

static int same(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

/* what some of Apple's own programs hold by their name; a name counts only on platform code */
unsigned anx_tp_identity(int platform, const char *identity) {
    if (!platform || !identity) return 0;
    if (same(identity, "com.apple.debugserver") || same(identity, "com.apple.GPUToolsAgent")) return ANX_TP_E_DEBUGGER;
    if (same(identity, "com.apple.plockstat") || same(identity, "com.apple.dtrace")) return ANX_TP_E_DEBUGGER_ROOT;
    return 0;
}

enum anx_tp_rule anx_tp_judge(const struct anx_tp_ask *a) {
    unsigned enough = ANX_TP_E_CONTROL;
    int debugger;
    if (a->flavor == ANX_TP_NAME) return ANX_TP_ALLOWED;
    if (a->flavor == ANX_TP_READ) enough |= ANX_TP_E_READ;
    if (a->flavor == ANX_TP_INSPECT) enough |= ANX_TP_E_INSPECT;
    if (a->held & enough) return ANX_TP_ALLOWED;
    if (a->kernel) return ANX_TP_KERNEL;
    if (a->self || (a->flags & ANX_TP_CS_GET_TASK_ALLOW)) return ANX_TP_ALLOWED;
    debugger = (a->held & ANX_TP_E_DEBUGGER) || (a->root && (a->held & ANX_TP_E_DEBUGGER_ROOT)) ||
               (a->root && a->flavor != ANX_TP_CONTROL && (a->held & ANX_TP_E_READER_ROOT));
    if (a->platform) return debugger ? ANX_TP_PLATFORM_DEBUGGER : ANX_TP_PLATFORM;
    if (debugger) return ANX_TP_ALLOWED;
    if (a->flags & ANX_TP_CS_RUNTIME) return ANX_TP_HARDENED;
    if (a->restricted) return ANX_TP_RESTRICTED;
    return a->root ? ANX_TP_ALLOWED : ANX_TP_PLAIN;
}

const char *anx_tp_says(enum anx_tp_rule r) {
    switch (r) {
    case ANX_TP_ALLOWED: return "allowed";
    case ANX_TP_KERNEL: return "the kernel's port needs system-task-ports";
    case ANX_TP_PLATFORM: return "a system program without get-task-allow";
    case ANX_TP_HARDENED: return "hardened runtime without get-task-allow";
    case ANX_TP_RESTRICTED: return "restricted without get-task-allow";
    case ANX_TP_PLATFORM_DEBUGGER: return "a system program, asked by a declared debugger (unclear)";
    case ANX_TP_PLAIN: return "plain program without get-task-allow: (a) refuses, (b) allows";
    }
    return "?";
}

int anx_tp_may_log(unsigned now, unsigned *second, unsigned *lines, unsigned limit) {
    if (now != *second) *second = now, *lines = 0;
    if (*lines >= limit) return 0;
    ++*lines;
    return 1;
}
