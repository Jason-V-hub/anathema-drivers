/* SPDX-License-Identifier: MIT */
/* Just enough of macOS for cez_mac.c on a Linux host, in a Mac without the chip: no AnathemaRadeon service, or (NOCHIP=refused)
 * one that lets nobody in. run.sh starts every test like that: it has to say so and fail, and not run into addresses it never got. */
#ifndef NOCHIP_H
#define NOCHIP_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef int kern_return_t, vm_prot_t, boolean_t;
typedef unsigned int io_service_t, io_iterator_t, io_connect_t, mach_port_t;
typedef uint64_t mach_vm_address_t;
typedef const void *CFTypeRef, *CFDictionaryRef, *CFMutableDictionaryRef, *CFStringRef;
enum { KERN_SUCCESS = 0, FALSE = 0, kIOReturnNotReady = 0x2d8, kIOReturnNotPrivileged = 0x2c1, kIOMainPortDefault = 0, VM_FLAGS_ANYWHERE = 1,
    VM_INHERIT_NONE = 2, kIORegistryIterateParents = 1, kIORegistryIterateRecursively = 2, kCFStringEncodingUTF8 = 1 };
#define kIOServicePlane "IOService"
#define kCFBooleanTrue ((CFTypeRef)1)
#define CFSTR(s) ((CFStringRef)(s))
static inline int nochip_refused(void) { return (getenv("NOCHIP") != NULL && strcmp(getenv("NOCHIP"), "refused") == 0); }
static inline mach_port_t mach_task_self(void) { return (1); }
static inline CFDictionaryRef IOServiceMatching(const char *n) { return (n); }
static inline io_service_t IOServiceGetMatchingService(mach_port_t p, CFDictionaryRef d) { return (nochip_refused() ? 2 : 0); }
static inline kern_return_t IOServiceGetMatchingServices(mach_port_t p, CFDictionaryRef d, io_iterator_t *i) { *i = 0; return (0); }
static inline io_service_t IOIteratorNext(io_iterator_t i) { return (0); }
static inline kern_return_t IOObjectRelease(unsigned int o) { return (0); }
static inline kern_return_t IOServiceOpen(io_service_t s, mach_port_t t, uint32_t k, io_connect_t *c) { return (kIOReturnNotPrivileged); }
static inline kern_return_t IOServiceClose(io_connect_t c) { return (0x2d5); }
static inline kern_return_t IOConnectCallMethod(io_connect_t c, uint32_t s, const uint64_t *in, uint32_t n, const void *is, size_t isn, uint64_t *out,
    uint32_t *on, void *os, size_t *osn) { return (0x10000003); }	/* no such port, as macOS says it for connection 0 */
static inline CFTypeRef IORegistryEntrySearchCFProperty(io_service_t s, const char *p, CFStringRef k, void *a, int o) { return (NULL); }
static inline kern_return_t IORegistryEntryCreateCFProperties(io_service_t s, CFMutableDictionaryRef *d, void *a, int o) { return (0x2f0); }
static inline CFTypeRef CFDictionaryGetValue(CFDictionaryRef d, CFTypeRef k) { return (NULL); }
static inline int CFStringGetCString(CFStringRef s, char *b, long n, int e) { return (0); }
static inline void CFRelease(CFTypeRef o) { }
static inline kern_return_t mach_vm_remap(mach_port_t t, mach_vm_address_t *a, size_t n, size_t m, int f, mach_port_t s, mach_vm_address_t from, int copy,
    vm_prot_t *c, vm_prot_t *x, int i) { return (1); }
static inline kern_return_t mach_vm_deallocate(mach_port_t t, mach_vm_address_t a, size_t n) { return (1); }
static inline int sysctlbyname(const char *n, void *o, size_t *l, void *w, size_t wl) { *(uint64_t *)o = 4ull << 30; return (0); }
#endif
