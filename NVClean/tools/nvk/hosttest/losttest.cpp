// losttest DRIVER.so: what NVK says after the card cut a job off, on NVClean's client code and the model of RM and the GPU, as nvktest (nv-cleanroom/clean/nvk/test).
// Three jobs on one timeline: one that ends well, one that never ends, one behind it; another program and a second queue beside it; a new device after it.
// NVKTEST: the path of nvktest.cpp. SPDX-License-Identifier: MIT
#include NVKTEST
#include <errno.h>
static const uint64_t SEC1 = 1000000000ull;
static int (*hook)(VkDevice, VkSemaphore, uint64_t, uint64_t);
static const char *what(int e) { return e == 0 ? "ended well" : e == ETIME ? "still at work" : e == ENODATA ? "cut off" : e == ECANCELED ? "never ran" : e == ENOENT ? "not known" : "?"; }
static const char *res(VkResult r) { return r == VK_SUCCESS ? "SUCCESS" : r == VK_ERROR_DEVICE_LOST ? "DEVICE_LOST" : r == VK_TIMEOUT ? "TIMEOUT" : r == VK_NOT_READY ? "NOT_READY" : "another result"; }
static uint32_t fam;
static void load(const char *path)
{
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL); if (!h) { printf("FAIL dlopen %s\n", dlerror()); _exit(1); }
    gipa = (decltype(gipa))dlsym(h, "vk_icdGetInstanceProcAddr"); hook = (decltype(hook))dlsym(h, "vk_icdAnathemaJobStatus");
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(0, "vkCreateInstance");
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, 0, "losttest", 1, 0, 0, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ii = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, 0, 0, &app }; MUST(ci(&ii, 0, &inst), "instance");
    F(vkEnumeratePhysicalDevices); F(vkGetPhysicalDeviceMemoryProperties); F(vkGetPhysicalDeviceQueueFamilyProperties);
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    uint32_t n = 1; MUST(vkEnumeratePhysicalDevices(inst, &n, &pd), "GPUs"); vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    VkQueueFamilyProperties qf[8]; n = 8; vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, qf);
    for (uint32_t i = 0; i < n; i++) if (!(qf[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT))) fam = i;
}
// A program with a device: nvktest's globals, taken in turn. The helpers there keep the first device's function pointers, which are the same for every device of a driver.
struct Prog { VkDevice d; VkQueue q; VkCommandPool p; Buf a, b; VkCommandBuffer c; VkSemaphore t; VkFence f[3]; };
static void use(const Prog &p) { dev = p.d; queue = p.q; pool = p.p; }
static Prog program_(task_t who)
{
    program = who; Prog p = {}; dev = 0; F(vkCreateDevice);
    float one = 1; VkDeviceQueueCreateInfo q[2] = { { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, 0, 1, &one }, { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, fam, 1, &one } };
    VkPhysicalDeviceTimelineSemaphoreFeatures tl = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, 0, 1 };
    VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &tl, 0, 2, q };
    MUST(vkCreateDevice(pd, &di, 0, &p.d), "device"); dev = p.d;
    F(vkGetDeviceQueue); F(vkCreateCommandPool); F(vkCreateFence); vkGetDeviceQueue(dev, fam, 0, &p.q); queue = p.q;
    VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, 0, 0, fam }; MUST(vkCreateCommandPool(dev, &pi, 0, &p.p), "command pool"); pool = p.p;
    p.a = buffer(true); p.b = buffer(true); VkBuffer chain[] = { p.a.b, p.b.b }; p.c = copies(chain, 2); p.t = sem(true);
    VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; for (VkFence &f : p.f) MUST(vkCreateFence(dev, &fi, 0, &f), "fence");
    return p;
}
static VkResult waitFor(const Prog &p, uint64_t v, uint64_t ns = 20 * SEC1) { F(vkWaitSemaphores); VkSemaphoreWaitInfo w = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, 0, 0, 1, &p.t, &v }; return vkWaitSemaphores(p.d, &w, ns); }
static VkResult good(const Prog &p, uint64_t v, uint32_t seed, uint32_t *w)
{
    use(p); fill(p.a, seed); memset(p.b.cpu, 0, LEN); VkResult r = submit(p.c, 0, 0, p.t, v, 0); if (!r) r = waitFor(p, v); *w = wrong(p.b, seed); return r;
}
static void finish(Prog &p)
{
    use(p); F(vkDestroyBuffer); F(vkFreeMemory); F(vkDestroySemaphore); F(vkDestroyFence); F(vkDestroyCommandPool); F(vkDestroyDevice);
    for (Buf *x : { &p.a, &p.b }) { vkDestroyBuffer(dev, x->b, 0); vkFreeMemory(dev, x->m, 0); }
    for (VkFence f : p.f) vkDestroyFence(dev, f, 0);
    vkDestroySemaphore(dev, p.t, 0); vkDestroyCommandPool(dev, p.p, 0); vkDestroyDevice(dev, 0);
}
int main(int argc, char **argv)
{
    setenv("MODEL_COPY_QUEUE", "1", 0); verbose = getenv("V") != nullptr; alarm(120); setvbuf(stdout, 0, _IOLBF, 0); if (argc < 2) return 2;
    test_uid = 501; model_lenient = 1; start(); load(argv[1]); T(hook != nullptr, "the driver has vk_icdAnathemaJobStatus"); if (!hook) return 1;
    // which: how the program first hears of it: 0 vkWaitSemaphores for the job cut off, 1 for the one behind it, 2 for the one before, 3 vkWaitForFences, 4 vkQueueWaitIdle, 5 vkGetFenceStatus
    static const char *const how[] = { "vkWaitSemaphores, the job cut off", "vkWaitSemaphores, the job behind it", "vkWaitSemaphores, the job before it", "vkWaitForFences, the job cut off", "vkQueueWaitIdle", "vkGetFenceStatus, the job cut off" };
    for (int which = 0; which < 6; which++) {
        printf("---- %s\n", how[which]);
        Prog o = program_((task_t)(uintptr_t)(100 + which)), p = program_((task_t)(uintptr_t)(200 + which)); uint32_t w = 0; VkResult r;
        F(vkWaitForFences); F(vkQueueWaitIdle); F(vkGetFenceStatus); F(vkGetSemaphoreCounterValue);
        r = good(o, 1, 11, &w); T(!r && !w, "another program's job before: %s, %u wrong words", res(r), w);
        use(p); fill(p.a, 5); memset(p.b.cpu, 0, LEN);
        VkResult s1 = submit(p.c, 0, 0, p.t, 1, p.f[0]); r = waitFor(p, 1); T(!s1 && !r && !wrong(p.b, 5), "job 1, before the loss: %s, %u wrong words", res(r), wrong(p.b, 5));
        r = vkGetFenceStatus(p.d, p.f[0]); T(!r, "its fence: %s", res(r));
        __atomic_store_n(&model_endless, 1, __ATOMIC_RELEASE);
        VkResult s2 = submit(p.c, 0, 0, p.t, 2, p.f[1]), s3 = submit(p.c, 0, 0, p.t, 3, p.f[2]); T(!s2 && !s3, "job 2, which never ends, and job 3 behind it: %s %s", res(s2), res(s3));
        for (int i = 0; __atomic_load_n(&model_endless, __ATOMIC_ACQUIRE) && i < 5000; i++) usleep(1000);
        T(!__atomic_load_n(&model_endless, __ATOMIC_ACQUIRE), "job 2 is on the card");
        const uint64_t t0 = msNow(); r = waitFor(p, 2, 100000000); T(r == VK_TIMEOUT, "while it is at work, 0.1 s: %s", res(r));
        r = waitFor(p, 1); T(!r, "and job 1 meanwhile: %s after %llu ms", res(r), (unsigned long long)(msNow() - t0));
        // the time limit runs only while somebody else wants the card (as on an RTX 3070): the other program's job waits behind job 2 and must come through
        use(o); fill(o.a, 12); memset(o.b.cpu, 0, LEN); r = submit(o.c, 0, 0, o.t, 2, 0); T(!r, "another program's job meanwhile: %s", res(r));
        if (which == 5) { hook(p.d, p.t, 3, 20 * SEC1); r = vkGetFenceStatus(p.d, p.f[1]); }
        else if (which == 3) r = vkWaitForFences(p.d, 1, &p.f[1], 1, 20 * SEC1);
        else if (which == 4) r = vkQueueWaitIdle(p.q);
        else { if (which == 2) hook(p.d, p.t, 3, 20 * SEC1); r = waitFor(p, which == 0 ? 2 : which == 1 ? 3 : 1); }
        // vkGetFenceStatus only looks at the fence: Mesa's runtime asks the driver after waits and before submissions, not there (vk_fence.c), and Vulkan allows either answer. The wait after it must know
        T(r == VK_ERROR_DEVICE_LOST || (which == 5 && r == VK_SUCCESS), "%s: %s after %llu ms", how[which], res(r), (unsigned long long)(msNow() - t0));
        static const int want[] = { 0, ENODATA, ECANCELED, ENOENT };
        for (uint64_t v = 1; v <= 4; v++) { int k = hook(p.d, p.t, v, v == 4 ? 0 : 20 * SEC1); T(k == want[v - 1], "the hook on the lost device, %s: %s", v == 4 ? "a point nobody submitted" : v == 1 ? "job 1" : v == 2 ? "job 2" : "job 3", what(k)); }
        for (uint64_t v = 1; v <= 3; v++) { r = waitFor(p, v); T(r == VK_ERROR_DEVICE_LOST, "vkWaitSemaphores, job %llu, from now on: %s", (unsigned long long)v, res(r)); }
        use(p); r = submit(p.c, 0, 0, p.t, 5, 0); T(r == VK_ERROR_DEVICE_LOST, "a new job on the lost device: %s", res(r));
        r = waitFor(o, 2); w = wrong(o.b, 12); T(!r && !w && !hook(o.d, o.t, 2, 0), "which came through: %s, %u wrong words, the hook: %s", res(r), w, what(hook(o.d, o.t, 2, 0)));
        r = good(o, 3, 14, &w); T(!r && !w && !hook(o.d, o.t, 3, 0), "and its next one: %s, %u wrong words, the hook: %s", res(r), w, what(hook(o.d, o.t, 3, 0)));
        finish(p);
        Prog n = program_((task_t)(uintptr_t)(200 + which)); r = good(n, 1, 13, &w); T(!r && !w && !hook(n.d, n.t, 1, 0), "a new device of the same program: %s, %u wrong words, the hook: %s", res(r), w, what(hook(n.d, n.t, 1, 0)));
        r = vkQueueWaitIdle(n.q); T(!r, "its queue idle: %s", res(r));
        finish(n); finish(o);
    }
    ((PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance"))(inst, 0);
    T(within(clean), "nothing left in the kernel client or RM");
    printf("losttest: %s, %d failed steps, %d failed checks\n", bad_ || fails ? "FAILED" : "ok", bad_, (int)fails);
    return bad_ || fails ? 1 : 0;
}
