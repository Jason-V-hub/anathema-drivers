/*
 * mtltold SECONDS: the same question as jobtold.c, asked through Metal, on a chip that runs shaders. Three command buffers on one queue: a short one, one of
 * SECONDS (the driver cuts it off after 0.9 s when others wait), a short one behind it. Right: the first is completed; the long one says error, or its
 * result is whole; the last says error or left its result. mtltold good SECONDS: a neighbour, only short ones, none may end with an error.
 * Exit code: 0 right, 1 wrong, 2 no device.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <stdatomic.h>

static NSString *const src = @"#include <metal_stdlib>\nusing namespace metal;\n"
"kernel void busy(device uint *out [[buffer(0)]], constant uint &n [[buffer(1)]], uint g [[thread_position_in_grid]]) {\n"
"  uint x = g + 1; for (uint i = 0; i < n; i++) x = x * 1664525u + 1013904223u; out[g] = x | 1u; }";
enum { WORDS = 4096 };
static id<MTLDevice> dev;
static id<MTLCommandQueue> q;
static id<MTLComputePipelineState> ps;
static atomic_int handled;

static id<MTLCommandBuffer> job(id<MTLBuffer> out, uint32_t rounds, int times)
{
	memset(out.contents, 0, WORDS * 4);
	id<MTLCommandBuffer> cb = [q commandBuffer];
	for (int i = 0; i < times; i++) {
		id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
		[e setComputePipelineState:ps];
		[e setBuffer:out offset:0 atIndex:0];
		[e setBytes:&rounds length:4 atIndex:1];
		[e dispatchThreads:MTLSizeMake(WORDS, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
		[e endEncoding];
	}
	[cb addCompletedHandler:^(id<MTLCommandBuffer> b) { atomic_fetch_add(&handled, 1); }];
	[cb commit];
	return cb;
}
static BOOL whole(id<MTLBuffer> b)
{
	const uint32_t *w = b.contents;
	for (int i = 0; i < WORDS; i++) if (!w[i]) return NO;
	return YES;
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		const BOOL good = argc > 2 && !strcmp(argv[1], "good");
		const double seconds = argc > 1 ? atof(argv[argc - 1]) : 0;
		setvbuf(stdout, NULL, _IOLBF, 0);
		dev = MTLCreateSystemDefaultDevice();
		NSError *err = nil;
		id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&err];
		if (seconds <= 0 || !lib || !(ps = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"busy"] error:&err])) { printf("mtltold: no device or no program: %s\n", err.description.UTF8String); return 2; }
		q = [dev newCommandQueue];
		id<MTLBuffer> out[3];
		for (int i = 0; i < 3; i++) out[i] = [dev newBufferWithLength:WORDS * 4 options:MTLResourceStorageModeShared];
		/* rounds that take about 50 ms. The shortest of three counts: a job also waits for its program to be made ready and behind other programs' jobs, and
		 * one such wait taken for work makes the long job so short that the driver has nothing to cut off (round j1, 12-31: 4 jobs, none cut) */
		uint32_t rounds = 1u << 14;
		double took = 0;
		int jobs = 0, bad = 0;
		while (took < 0.05 && rounds < 1u << 30) {
			rounds *= 2;
			took = 1e9;
			id<MTLCommandBuffer> cb = nil;
			for (int i = 0; i < 3 && took >= 0.05; i++) {
				NSDate *t = [NSDate date];
				cb = job(out[0], rounds, 1);
				[cb waitUntilCompleted];
				jobs++;
				took = MIN(took, -t.timeIntervalSinceNow);
				if (cb.status != MTLCommandBufferStatusCompleted || cb.error || !whole(out[0])) break;
			}
			if (cb.status != MTLCommandBufferStatusCompleted || cb.error || !whole(out[0])) { bad++; printf("mtltold: job %d while measuring: state %ld, error %s  WRONG\n", jobs, (long)cb.status, cb.error.description.UTF8String); break; }
		}
		printf("mtltold: pid %d on %s, %u rounds take %.0f ms\n", getpid(), dev.name.UTF8String, rounds, took * 1000);
		if (good) {
			NSDate *t = [NSDate date];
			while (!bad && -t.timeIntervalSinceNow < seconds) {
				id<MTLCommandBuffer> cb = job(out[0], rounds, 1);
				[cb waitUntilCompleted];
				jobs++;
				if (cb.status != MTLCommandBufferStatusCompleted || cb.error || !whole(out[0])) { bad++; printf("mtltold: job %d: state %ld, error %s, result %s  WRONG\n", jobs, (long)cb.status, cb.error.description.UTF8String, whole(out[0]) ? "whole" : "NOT whole"); }
			}
		} else if (!bad) {
			/* one encoder of all the time: a job is cut between two dispatches as well as in one, both count */
			id<MTLCommandBuffer> cb[3] = { job(out[0], rounds, 1), nil, nil };
			cb[1] = job(out[1], (uint32_t)MIN(4e9, rounds * (seconds / took)), 1);
			cb[2] = job(out[2], rounds, 1);
			NSDate *t = [NSDate date];
			for (int i = 0; i < 3; i++) {
				[cb[i] waitUntilCompleted];
				const BOOL w = whole(out[i]), ok = cb[i].status == MTLCommandBufferStatusCompleted && !cb[i].error, says = cb[i].status == MTLCommandBufferStatusError && cb[i].error;
				const BOOL right = i == 0 ? ok && w : w ? ok || says : says;
				jobs++;
				bad += !right;
				printf("mtltold: %s job: after %.2f s state %ld, error %s, result %s%s\n", i == 0 ? "first" : i == 1 ? "long" : "last", -t.timeIntervalSinceNow, (long)cb[i].status,
				    cb[i].error ? cb[i].error.localizedDescription.UTF8String : "none", w ? "whole" : "NOT whole", right ? "" : "  WRONG");
			}
			if (cb[1].status == MTLCommandBufferStatusCompleted) printf("mtltold: the long job was not cut off: this run says nothing\n");
		}
		for (int i = 0; i < 100 && atomic_load(&handled) < jobs; i++) usleep(20000);
		if (atomic_load(&handled) != jobs) { bad++; printf("mtltold: %d handlers called for %d jobs  WRONG\n", atomic_load(&handled), jobs); }
		printf("mtltold: %s: %d wrong of %d jobs\n", bad ? "FAIL" : "ok", bad, jobs);
		return bad != 0;
	}
}
