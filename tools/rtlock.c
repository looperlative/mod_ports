/* LD_PRELOAD for lv2test: reports FFTW planning done inside run(). Planning is slow and holds a lock
 * shared by all plugins; if the audio thread is cancelled meanwhile, the next FFT plugin hangs mod-host. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
extern int in_run __attribute__((weak));
static int told;
#define WATCH(name) void *name(void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h) { \
	static void *(*r)(void *, void *, void *, void *, void *, void *, void *, void *); if (!r) r = dlsym(dlopen(strncmp(#name, "fftwf", 5) ? "libfftw3.so.3" : "libfftw3f.so.3", RTLD_LAZY), #name); \
	if (&in_run && in_run && !told) { told = 1; (void)!write(2, "RTPLAN: " #name "\n", 9 + strlen(#name)); } return r(a, b, c, d, e, f, g, h); }
WATCH(fftw_plan_dft_1d) WATCH(fftwf_plan_dft_1d) WATCH(fftwf_plan_dft_r2c_1d) WATCH(fftwf_plan_dft_c2r_1d) WATCH(fftw_plan_dft_r2c_1d) WATCH(fftw_plan_dft_c2r_1d)
WATCH(fftwf_plan_r2r_1d) WATCH(fftwf_plan_guru_split_dft_r2c) WATCH(fftwf_plan_guru_split_dft_c2r)
