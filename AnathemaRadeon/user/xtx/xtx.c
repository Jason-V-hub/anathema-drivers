// SPDX-License-Identifier: MIT
#define _GNU_SOURCE 1
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "copy.h"
#ifdef __APPLE__
#include "../andrm.h"
static int xtx_open_node(void) {
    int fd=andrm_open();
    if (fd<0) return -1;
    struct anradeon_info id={0};
    int status=andrm_info(fd,&id);
    if (!status)
        fprintf(stderr,"AnathemaRadeon PCI %02x:%02x.%x %04x:%04x rev %02x subsystem %04x:%04x\n",
                id.bus,id.slot,id.func,id.vendor,id.device,id.revision,id.subvendor,id.subdevice);
    if (status || id.vendor!=0x1002 || id.device!=0x744c ||
        id.subvendor!=0x1eae || id.subdevice!=0x7901 || id.revision!=0xc8 || id.func) {
        fputs("Unexpected PCI identity or gate ABI.\n",stderr);
        andrm_close(fd); return -1;
    }
    return fd;
}
#define do_ioctl andrm_ioctl
#define do_map andrm_mmap
#define do_unmap andrm_munmap
#define do_close andrm_close
#define BACKEND "Anathema"
#elif defined(__linux__)
#include "linux_node.h"
#define do_ioctl ioctl
#define do_map mmap
#define do_unmap munmap
#define do_close close
#define BACKEND "Linux comparison"
#else
#error unsupported platform
#endif

static int issue(int fd,unsigned long cmd,void *arg) {
    int r=do_ioctl(fd,cmd,arg);
    if (r<0) fprintf(stderr,"DRM request 0x%lx: %s\n",cmd&255UL,strerror(errno));
    return r;
}
static void *map_bo(int fd,uint64_t offset) {
    void *p=do_map(NULL,XTX_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)offset);
    if (p==MAP_FAILED) { perror("buffer mapping"); return NULL; }
    return p;
}
static int unmap_bo(void *p) {
    if (do_unmap(p,XTX_SIZE)) { perror("release CPU mapping"); return -1; }
    return 0;
}
// Keep the close exit status without losing an earlier probe or copy error.
static int xtx_result(const char *err,int close_error) {
    if (close_error) perror("render connection close");
    if (err) fprintf(stderr,BACKEND ": %s\n",err);
    return close_error ? 4 : err ? 3 : 0;
}
int main(int argc,char **argv) {
    int submit=argc==2 && !strcmp(argv[1],"--copy");
    if (argc>2 || (argc==2 && !submit && strcmp(argv[1],"--probe"))) {
        fputs("usage: xtx [--probe | --copy]\n",stderr); return 64;
    }
    _Static_assert(sizeof(void*)==8 && sizeof(off_t)==8,"64-bit clients only");
    int fd=xtx_open_node();
    if (fd<0) { fputs(BACKEND ": no matching accessible XTX render connection.\n",stderr); return 2; }
    struct transport t={fd,issue,map_bo,unmap_bo};
    const char *err=run_copy(&t,submit,(uint32_t)ticks()^(uint32_t)getpid());
    int status=xtx_result(err,do_close(fd));
    if (status) return status;
    if (submit) puts(BACKEND ": SDMA fence completed. All 57,344 payload bytes, source and guards verified.");
    else puts(BACKEND ": matching XTX, SDMA ring advertised. Probe only, no submission.");
    return 0;
}
