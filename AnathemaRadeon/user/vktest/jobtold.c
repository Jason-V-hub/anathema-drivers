/*
 * jobtold: is a program told which of its jobs the driver cut off? vkWaitSemaphores calls an endless job that was put out a success;
 * vk_icdAnathemaJobStatus must not (patches/mesa-radv-jobstatus.patch).
 *   jobtold [--library PATH] cut          a good job, one that never ends (it waits for an event nobody sets, no shader), a good one behind it
 *   jobtold [--library PATH] good SECONDS a neighbour: its jobs all end well and must all be called good
 * The endless one is cut off (ENODATA); when the driver had to reset the block for it, it is thrown out with all that was on the ring (ECANCELED).
 * Each good job leaves its number in memory, so "ended well" is checked against what is really there.
 * Exit code: 0 right, 1 wrong, 2 not tested.
 */
#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan_core.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static VkInstance inst;
static VkDevice dev;
static PFN_vkGetInstanceProcAddr gipa;
static int (*told)(VkDevice, VkSemaphore, uint64_t, uint64_t);
#define IFN(f) PFN_##f f = (PFN_##f)gipa(inst, #f)
#define DFN(f) PFN_##f f = (PFN_##f)vkGetDeviceProcAddr(dev, #f)

static void check(VkResult r, const char *what)
{
	if (r != VK_SUCCESS) {
		printf("jobtold: FAIL: %s returned %d\n", what, (int)r);
		exit(1);
	}
}

int main(int argc, char **argv)
{
	const char *lib = "/Library/Anathema/Vulkan/lib/libvulkan_radeon.dylib";
	int a = 1, cut, seconds;
	if (argc > 3 && !strcmp(argv[1], "--library")) { lib = argv[2]; a = 3; }
	cut = a < argc && !strcmp(argv[a], "cut");
	seconds = !cut && a + 1 < argc && !strcmp(argv[a], "good") ? atoi(argv[a + 1]) : 0;
	if (!cut && seconds <= 0) { printf("jobtold: cut, or good SECONDS\n"); return 2; }
	setvbuf(stdout, NULL, _IOLBF, 0);
	void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
	if (!h) { printf("jobtold: %s\n", dlerror()); return 2; }
	gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vk_icdGetInstanceProcAddr");
	if (!gipa) { printf("jobtold: no driver in %s\n", lib); return 2; }
	told = (int (*)(VkDevice, VkSemaphore, uint64_t, uint64_t))dlsym(h, "vk_icdAnathemaJobStatus");
	PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2 };
	check(vkCreateInstance(&(VkInstanceCreateInfo){ .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app }, NULL, &inst), "vkCreateInstance");
	IFN(vkEnumeratePhysicalDevices); IFN(vkGetPhysicalDeviceProperties); IFN(vkGetPhysicalDeviceMemoryProperties); IFN(vkCreateDevice); IFN(vkGetDeviceProcAddr);
	VkPhysicalDevice pd;
	uint32_t n = 1;
	if (vkEnumeratePhysicalDevices(inst, &n, &pd) < 0 || !n) { printf("jobtold: no device\n"); return 2; }
	VkPhysicalDeviceProperties pp;
	vkGetPhysicalDeviceProperties(pd, &pp);
	printf("jobtold: %s, the driver %s\n", pp.deviceName, told ? "can be asked" : "CAN'T BE ASKED");
	float one = 1;
	VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .timelineSemaphore = 1 };
	check(vkCreateDevice(pd, &(VkDeviceCreateInfo){ .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f12, .queueCreateInfoCount = 1,
		.pQueueCreateInfos = &(VkDeviceQueueCreateInfo){ .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &one } }, NULL, &dev), "vkCreateDevice");
	DFN(vkGetDeviceQueue); DFN(vkCreateBuffer); DFN(vkGetBufferMemoryRequirements); DFN(vkAllocateMemory); DFN(vkBindBufferMemory); DFN(vkMapMemory);
	DFN(vkCreateCommandPool); DFN(vkAllocateCommandBuffers); DFN(vkBeginCommandBuffer); DFN(vkEndCommandBuffer); DFN(vkCmdFillBuffer); DFN(vkCmdPipelineBarrier);
	DFN(vkCreateEvent); DFN(vkCmdWaitEvents); DFN(vkCreateSemaphore); DFN(vkQueueSubmit); DFN(vkWaitSemaphores);
	VkQueue q;
	vkGetDeviceQueue(dev, 0, 0, &q);
	VkBuffer buf;
	check(vkCreateBuffer(dev, &(VkBufferCreateInfo){ .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT }, NULL, &buf), "vkCreateBuffer");
	VkMemoryRequirements mr;
	vkGetBufferMemoryRequirements(dev, buf, &mr);
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(pd, &mp);
	const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	uint32_t t = 0;
	while (t < mp.memoryTypeCount && !((mr.memoryTypeBits >> t & 1) && (mp.memoryTypes[t].propertyFlags & want) == want)) t++;
	VkDeviceMemory m;
	volatile uint32_t *seen;
	check(vkAllocateMemory(dev, &(VkMemoryAllocateInfo){ .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = t }, NULL, &m), "vkAllocateMemory");
	check(vkBindBufferMemory(dev, buf, m, 0), "vkBindBufferMemory");
	check(vkMapMemory(dev, m, 0, VK_WHOLE_SIZE, 0, (void **)&seen), "vkMapMemory");
	memset((void *)seen, 0, 4096);
	VkEvent never;
	check(vkCreateEvent(dev, &(VkEventCreateInfo){ .sType = VK_STRUCTURE_TYPE_EVENT_CREATE_INFO }, NULL, &never), "vkCreateEvent");
	/* 0 and 2: their number into their word; 1: the same, behind the event that never comes */
	VkCommandPool pool;
	VkCommandBuffer cb[3];
	check(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }, NULL, &pool), "vkCreateCommandPool");
	check(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 3 }, cb), "vkAllocateCommandBuffers");
	for (uint32_t i = 0; i < 3; i++) {
		VkMemoryBarrier mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
		check(vkBeginCommandBuffer(cb[i], &(VkCommandBufferBeginInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }), "vkBeginCommandBuffer");
		if (i == 1) vkCmdWaitEvents(cb[i], 1, &never, VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, NULL, 0, NULL, 0, NULL);
		vkCmdFillBuffer(cb[i], buf, 64 * i, 64, i + 1);
		vkCmdPipelineBarrier(cb[i], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
		check(vkEndCommandBuffer(cb[i]), "vkEndCommandBuffer");
	}
	VkSemaphoreTypeCreateInfo tl = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE };
	VkSemaphore line;
	check(vkCreateSemaphore(dev, &(VkSemaphoreCreateInfo){ .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &tl }, NULL, &line), "vkCreateSemaphore");

	const time_t end = time(NULL) + seconds;
	uint64_t jobs = 0, bad = 0;
	VkResult sent[4] = { 0 };
	do {
		const uint64_t from = jobs + 1, to = jobs + (cut ? 3 : 1);
		for (uint64_t v = from; v <= to; v++) {
			seen[16 * ((v - 1) % 3)] = 0;
			sent[(v - 1) % 3] = vkQueueSubmit(q, 1, &(VkSubmitInfo){ .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
				.pNext = &(VkTimelineSemaphoreSubmitInfo){ .sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO, .signalSemaphoreValueCount = 1, .pSignalSemaphoreValues = &v },
				.commandBufferCount = 1, .pCommandBuffers = &cb[cut ? v - 1 : 0], .signalSemaphoreCount = 1, .pSignalSemaphores = &line }, VK_NULL_HANDLE);
		}
		for (uint64_t v = from; v <= to; v++) {
			if (sent[(v - 1) % 3]) { printf("jobtold: job %d not taken (%d)\n", (int)v, (int)sent[(v - 1) % 3]); bad += !cut || v < 3; continue; }
			VkResult w = vkWaitSemaphores(dev, &(VkSemaphoreWaitInfo){ .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &line, .pValues = &v }, 20000000000ull);
			int s = told ? told(dev, line, v, 20000000000ull) : 0;	/* a driver that can't be asked: all there is is vkWaitSemaphores */
			if (!told && w) s = EIO;
			int there = seen[16 * (cut ? v - 1 : 0)] == (cut ? v : 1);
			int right = cut && v == 2 ? !there && (s == ENODATA || s == ECANCELED) : there ? s == 0 : cut && s == ECANCELED;
			bad += !right;
			if (cut || !right) printf("jobtold: job %d: vkWaitSemaphores %d, its result %s, the driver says %s%s\n", (int)v, (int)w, there ? "is there" : "is NOT there",
				s == 0 ? "good" : s == ENODATA ? "cut off" : s == ECANCELED ? "never ran, or thrown out by a reset" : s == ETIME ? "still at work" : s == ENOENT ? "unknown" : "lost", right ? "" : "  WRONG");
		}
		jobs = to;
		if (!cut) memset((void *)seen, 0, 4096);
	} while (!cut && !bad && time(NULL) < end);
	printf("jobtold: %s: %d wrong of %d jobs\n", bad ? "FAIL" : "ok", (int)bad, (int)jobs);
	return bad != 0;
}
