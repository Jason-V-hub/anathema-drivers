#!/bin/sh
# SPDX-License-Identifier: MIT
# Mock the Vulkan loader, compile the actual argument parsing and selection code.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/check.c" "$tmp/check"; rmdir "$tmp"' EXIT
cat > "$tmp/check.c" <<'C'
// SPDX-License-Identifier: MIT
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int VkResult;
typedef char VkPhysicalDevice;
enum { VK_SUCCESS=0, VK_INCOMPLETE=5, VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU=2, inst=0 };
#define VK_API_VERSION_MAJOR(x) 1u
#define VK_API_VERSION_MINOR(x) 3u
typedef struct { unsigned vendorID, deviceID, deviceType; const char *deviceName; } VkPhysicalDeviceProperties;
static VkResult vkEnumeratePhysicalDevices(int unused, uint32_t *n, VkPhysicalDevice *out)
{
    (void)unused;
    const char *s=getenv("CARDS");
    size_t len=strlen(s);
    if (len < *n) *n=(uint32_t)len;
    memcpy(out,s,*n);
    return len > *n ? VK_INCOMPLETE : VK_SUCCESS;
}
static void vkGetPhysicalDeviceProperties(char id, VkPhysicalDeviceProperties *p)
{
    p->deviceName="mock";
    p->vendorID=id=='N'?0x10de:0x1002;
    p->deviceID=id=='I'?0x13c0:0x744c;
    p->deviceType=(id=='I'||id=='S')?1:2;
}
C
sed -n '/^static void check(/,/^}/p; /^int main(/,/step("loading Vulkan");/{ /step("loading Vulkan");/!p; }' vktest.c >> "$tmp/check.c"
echo '(void)lib; (void)stop_after; (void)h;' >> "$tmp/check.c"
sed -n '/VkPhysicalDevice pds\[/,/stop("list", stop_after);/{ /stop("list", stop_after);/!p; }' vktest.c >> "$tmp/check.c"
printf '%s\n' 'printf("selected=%u\n", pick); return 0; }' >> "$tmp/check.c"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror "$tmp/check.c" -o "$tmp/check"
run() {
    cards=$1 expected=$2
    shift 2
    status=0
    result=$(CARDS="$cards" "$tmp/check" "$@") || status=$?
    if [ "$expected" = reject ]; then
        [ "$status" -eq 1 ] && return 0
        want='exit 1'
    else
        if [ "$status" -eq 0 ] && printf '%s\n' "$result" | grep -qx "selected=$expected"; then
            return 0
        fi
        want="exit 0, selected=$expected"
    fi
    last=$(printf '%s\n' "$result" | tail -n 1)
    printf 'vktest cards="%s" args="%s": expected %s, got exit %s (%s)\n' \
        "$cards" "$*" "$want" "$status" "${last:-no output}" >&2
    exit 1
}
run XIN 0 --xtx
run NIX 2 --xtx --stop-after list
run IXN 1 --library mock --xtx
run X 0 --xtx
run XIN 1
for cards in '' I N S XX XIX XNNNNNNNX; do run "$cards" reject --xtx; done
echo 'vktest selector passed 12 synthetic cases'
