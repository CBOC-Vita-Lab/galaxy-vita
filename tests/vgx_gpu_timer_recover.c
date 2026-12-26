// The GPU timers' ring overflow and its recovery (tools/vitagl/gpu_timers.py), in simulated time: a render thread that submits pictures of
// four scenes, a GPU that finishes them in order at known costs, and the real watcher functions as coroutines, one of which is kept off
// the CPU long enough to overflow the ring. Every picture handed out must carry its exact cost, before, during and after.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

typedef unsigned char GLboolean;
typedef int SceUID;
typedef unsigned SceSize;
typedef struct { int unused; } SceGxmContext;
typedef struct { volatile unsigned int *address; uint32_t value; } SceGxmNotification;
typedef struct { uint32_t busy_us, span_us, tail_us; uint16_t scenes, timed; } vglRtGpuFrame;
typedef struct { uint32_t seq, frame, tag, begin_us, submit_us, vdone_us, fdone_us; uint8_t timed, vtimed, lost, pad1; } vglRtGpuScene;
#define GL_FALSE 0
#define GL_TRUE 1
#define VGL_RT_GPU_TIMERS 8
#define GPU_TIMERS
#define vgl_log(...) ((void)0)

static unsigned int region[129];
static SceGxmNotification query_fence = { &region[0], 0 };
static uint32_t now_us = 1000;
typedef struct { ucontext_t ctx; int kind; int sema; SceGxmNotification n; int asleep; char *stack; } Co; // kind: 0 ready, 1 semaphore, 2 notification
static Co co[2];
static int cur = -1, semas[4], nsemas = 0;
static ucontext_t main_ctx;
static uint32_t sceKernelGetProcessTimeLow(void) { return now_us; }
static void *sceGxmGetNotificationRegion(void) { return region; }
static int sceKernelCreateSema(const char *s, int a, int b, int c, void *d) { return nsemas++; }
static int sceKernelCreateThread(const char *s, int (*f)(SceSize, void *), int a, int b, int c, int d, void *e) { return 1; }
static int sceKernelStartThread(int t, int n, void *p) { return 0; }
static int sceKernelSignalSema(int s, int n) { semas[s] += n; return 0; }
static void block(int kind) { co[cur].kind = kind; swapcontext(&co[cur].ctx, &main_ctx); }
static int sceKernelWaitSema(int s, int n, void *p) { co[cur].sema = s; block(1); return 0; }
static void sceGxmNotificationWait(const SceGxmNotification *n) { co[cur].n = *n; block(2); }

// the GPU: each scene's words are written at its completion times
#define MAXS 60000
typedef struct { SceGxmNotification v, f; int has_v; uint32_t vdone, fdone; } Job;
static Job jobs[MAXS];
static uint32_t njobs = 0, vnext = 0, fnext = 0, cost_next = 0;
static int sceGxmEndScene(SceGxmContext *c, const SceGxmNotification *v, const SceGxmNotification *f) {
	assert(njobs < MAXS);
	Job *j = &jobs[njobs];
	const uint32_t pv = njobs ? jobs[njobs - 1].vdone : 0, pf = njobs ? jobs[njobs - 1].fdone : 0;
	j->has_v = v != NULL;
	if (v) j->v = *v;
	j->f = *f;
	j->vdone = (pv > now_us ? pv : now_us) + 100;
	j->fdone = (pf > now_us ? pf : now_us) + cost_next;
	njobs++;
	return 0;
}
static void gpu_run(void) {
	while (vnext < njobs && jobs[vnext].vdone <= now_us) { if (jobs[vnext].has_v) *jobs[vnext].v.address = jobs[vnext].v.value; vnext++; }
	while (fnext < njobs && jobs[fnext].fdone <= now_us) { *jobs[fnext].f.address = jobs[fnext].f.value; fnext++; }
}

#include "rt_gpu_fixture.inc"

static void run_f(void) { rt_watcher(0, NULL); }
static void run_v(void) { rt_vwatcher(0, NULL); }
static void co_step(int i) {
	Co *c = &co[i];
	for (;;) {
		if (c->asleep) return;
		if (c->kind == 1) { if (semas[c->sema] == 0) return; semas[c->sema]--; }
		if (c->kind == 2 && (int32_t)(*c->n.address - c->n.value) < 0) return;
		c->kind = 0;
		cur = i;
		swapcontext(&main_ctx, &c->ctx);
		cur = -1;
	}
}
static uint32_t base = 0;
static uint32_t picture_cost(uint32_t f) { return base + f; } // (tells the picture)

int main(int argc, char **argv) {
	assert(argc == 4);
	setvbuf(stdout, NULL, _IONBF, 0);
	const int gpu_bound = !strcmp(argv[1], "gpu");   // the GPU slower than the display: the ring never empties
	const int sleeper = !strcmp(argv[2], "vertex");  // which watcher is kept off the CPU
	const uint32_t sleep_pics = (uint32_t)atoi(argv[3]);
	const uint32_t kPics = 1400, kEpisodes = 6;
	base = gpu_bound ? 18000 : 9000;
	vglRtSetRingGuard(1);
	vglRtSetup(VGL_RT_GPU_TIMERS, 1, 1);
	assert(vglRtSetupScenes(1, 1) == 1);
	for (int i = 0; i < 2; i++) {
		getcontext(&co[i].ctx);
		co[i].stack = malloc(256 * 1024);
		co[i].ctx.uc_stack.ss_sp = co[i].stack;
		co[i].ctx.uc_stack.ss_size = 256 * 1024;
		co[i].ctx.uc_link = NULL;
		makecontext(&co[i].ctx, i ? run_v : run_f, 0);
	}
	uint32_t head_seen = 0, handed = 0, wrong = 0, last_pic = 0, first_after = 0, worst_gap = 0;
	uint32_t pics_scene = 0, wrong_scene = 0, sc_frame = 0xFFFFFFFF, sc_busy = 0, sc_n = 0, last_f = 0, have_f = 0;
	uint32_t last_seq = 0, have_seq = 0;
	int sc_lost = 0;
	uint32_t t_pic = now_us, fence_early = 0;
	for (uint32_t pic = 0; pic < kPics; pic++) {
		const uint32_t in = pic % 200;
		co[sleeper].asleep = pic / 200 < kEpisodes && in >= 100 && in < 100 + sleep_pics;
		for (int s = 0; s < 4; s++) {
			uint32_t at = t_pic + 1000u * s;
			if (gpu_bound && s == 0 && njobs >= 8 && jobs[njobs - 5].fdone > at) at = t_pic = jobs[njobs - 5].fdone; // (one picture ahead of the GPU at most)
			while (now_us < at) { now_us += 20; gpu_run(); co_step(0); co_step(1); }
			vgl_rt_scene_begin();
			cost_next = s == 3 ? picture_cost(pic) - 3 * 2000 : 2000;
			++query_fence.value;
			vgl_rt_end_scene(NULL);
			gpu_run(); co_step(0); co_step(1);
			if (region[0] > fnext) fence_early++; // (the fence never certifies a scene the GPU has not finished)
		}
		vgl_rt_frame_end();
		t_pic += 16660;
		// the consumer, once a picture: the frames handed out since
		vglRtGpuFrame g;
		const uint32_t head = vglRtLastGpuFrame(&g);
		for (uint32_t h = head_seen; h < head; h++) {
			const vglRtGpuFrame *f = &rt_gpu_frames[h % RT_FRAMES];
			if (f->timed != f->scenes) continue; // (the reader's own rule: a picture not wholly timed is unknown)
			const uint32_t p = f->busy_us - base;
			// (time moves in steps of 20 us: a completion is seen up to 20 us late, at both ends)
			const uint32_t lo = handed ? last_pic + 1 : 0;
			int32_t err = 1 << 30;
			for (uint32_t c = lo; c < pic + 1; c++) if (abs((int)p - (int)c) < abs(err)) err = (int)p - (int)c;
			if (abs(err) > 40) wrong++;
			handed++;
			last_pic = (uint32_t)((int)p < (int)lo ? (int)lo : (int)p > (int)pic ? (int)pic : (int)p);
		}
		if (head == head_seen) { if (++first_after > worst_gap) worst_gap = first_after; } else first_after = 0;
		head_seen = head;
		// the back end's reader (gpuscenes::Take): a picture with no scene marked lost sums to its cost
		vglRtGpuScene r[64];
		uint32_t n;
		while ((n = vglRtReadScenes(r, 64)) != 0)
			for (uint32_t i = 0; i < n; i++) {
				const int gap = (r[i].lost & 1) || (have_seq && r[i].seq != last_seq + 1); // (as Take: this reader fell behind)
				last_seq = r[i].seq; have_seq = 1;
				if (gap) sc_lost = 1;
				if (r[i].frame != sc_frame) {
					if (sc_frame != 0xFFFFFFFF && !sc_lost && sc_n == 4) {
						pics_scene++;
						if (abs((int)sc_busy - (int)picture_cost(sc_frame)) > 40) wrong_scene++;
					} else if (sc_frame != 0xFFFFFFFF && !sc_lost) wrong_scene++; // (short and not marked)
					sc_frame = r[i].frame; sc_busy = sc_n = 0; sc_lost = 0;
				}
				if (gap) sc_lost = 1;
				if (!r[i].timed) { sc_lost = 1; continue; }
				const uint32_t st = have_f && (int32_t)(last_f - r[i].submit_us) > 0 ? last_f : r[i].submit_us;
				sc_busy += r[i].fdone_us - st; last_f = r[i].fdone_us; have_f = 1; sc_n++;
			}
	}
	uint32_t overflows, lost, out;
	vglRtRingStats(&overflows, &lost, &out);
	printf("%s-bound, %s watcher asleep for %u pictures x %u: drops %u, overflows %u, pictures left out %u, handed out %u of %u (wrong %u), scene reader %u (wrong %u), longest silence %u pictures, fence early %u, out of step at the end %u\n",
	       argv[1], argv[2], sleep_pics, kEpisodes, vglRtRingDrops(), overflows, lost, handed, kPics, wrong, pics_scene, wrong_scene, worst_gap, fence_early, out);
	assert(fence_early == 0 && out == 0);
	if (vglRtRingDrops()) {
		assert(wrong == 0 && wrong_scene == 0);
		assert(overflows == kEpisodes);                       // one an episode, not one a scene
		assert(worst_gap <= sleep_pics + 6);                  // timed again within a few pictures of the watcher's return
		assert(handed + lost + 4 >= kPics && handed + lost <= kPics);
		assert(handed >= kPics - kEpisodes * (sleep_pics + 6) - 2);
	} else assert(overflows == 0 && lost == 0);
	for (int i = 0; i < 2; i++) free(co[i].stack);
	printf("PASS\n");
	return 0;
}
