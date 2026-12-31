/* Who would be refused another program's task port on a Mac. Decides nothing: the hook in policy.c only logs the answer. */
#ifndef ANX_TASKPORT_H
#define ANX_TASKPORT_H

/* mach_task_flavor_t */
enum { ANX_TP_CONTROL, ANX_TP_READ, ANX_TP_INSPECT, ANX_TP_NAME };

#define ANX_TP_CS_GET_TASK_ALLOW 0x4u
#define ANX_TP_CS_RUNTIME 0x10000u

/* the caller's entitlements, one bit each; anx_tp_keys gives the names in the same order */
enum {
    ANX_TP_E_CONTROL = 1u << 0, ANX_TP_E_READ = 1u << 1, ANX_TP_E_INSPECT = 1u << 2, ANX_TP_E_DEBUGGER = 1u << 3,
    ANX_TP_E_DEBUGGER_ROOT = 1u << 4, ANX_TP_E_READER_ROOT = 1u << 5,
};
struct anx_tp_key { const char *name; unsigned bit; };
extern const struct anx_tp_key anx_tp_keys[];

struct anx_tp_ask {
    int flavor, self, root;          /* what is asked for; caller and target are the same; the caller is root */
    unsigned held;                   /* ANX_TP_E_*, with what anx_tp_identity adds */
    int kernel, platform, restricted; /* the target */
    unsigned flags;                  /* the target's code signing flags */
};

/* ALLOWED, or the rule that would refuse */
enum anx_tp_rule {
    ANX_TP_ALLOWED,
    ANX_TP_KERNEL,     /* the kernel's port needs the system-task-ports entitlement, for root too */
    ANX_TP_PLATFORM,   /* a system program without get-task-allow */
    ANX_TP_HARDENED,   /* hardened runtime without get-task-allow */
    ANX_TP_RESTRICTED, /* restricted entitlements without get-task-allow */
    ANX_TP_PLATFORM_DEBUGGER, /* a system program, but the caller is a declared debugger: the spec doesn't say */
    ANX_TP_PLAIN,      /* nothing protects the target, but it doesn't permit it either: spec 27, 6 (a) refuses, (b) allows */
};
unsigned anx_tp_identity(int platform, const char *identity);
enum anx_tp_rule anx_tp_judge(const struct anx_tp_ask *a);
const char *anx_tp_says(enum anx_tp_rule r);
/* one more line in this second? *second and *lines are the caller's state */
int anx_tp_may_log(unsigned now, unsigned *second, unsigned *lines, unsigned limit);
#endif
