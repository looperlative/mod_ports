/* render - run one LV2 plugin offline with chosen settings and save what comes out.
 *   render URI IN.f32 OUT.f32 [bpm=120] [symbol=value ...] [@seconds symbol=value ...]
 * IN is raw mono 48 kHz float, fed to every audio input ("in2=0" etc. mutes one). OUT is interleaved, one channel per output.
 * LIVE=1 runs at the pace of a sound card with 64-frame periods, at real-time priority if allowed, and prints the time used;
 * the result is only the same as without LIVE if plugins with threads of their own keep up.
 * Prints NAME=value for the latency port at the end. */
#define _GNU_SOURCE
#include <lilv/lilv.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/core/lv2.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define N 64
static char *uris[4096]; static uint32_t nu;
static LV2_URID map(LV2_URID_Map_Handle h, const char *u) { (void)h; for (uint32_t i = 0; i < nu; i++) if (!strcmp(uris[i], u)) return i + 1; uris[nu++] = strdup(u); return nu; }
static const char *unmap(LV2_URID_Unmap_Handle h, LV2_URID u) { (void)h; return uris[u - 1]; }
int main(int c, char **v) {
	const int live = getenv("LIVE") != NULL;
	if (!live) setenv("LV2WRAP_OFFLINE", "1", 1);      // new/background.hpp: do background work at once
	if (c < 4) return 2;
	LilvWorld *w = lilv_world_new(); lilv_world_load_all(w);
	const LilvPlugin *p = lilv_plugins_get_by_uri(lilv_world_get_all_plugins(w), lilv_new_uri(w, v[1]));
	if (!p) { fprintf(stderr, "not found\n"); return 1; }
	LV2_URID_Map um = { 0, map }; LV2_URID_Unmap uu = { 0, unmap };
	LV2_Feature a = { LV2_URID__map, &um }, b = { LV2_URID__unmap, &uu }; const LV2_Feature *f[] = { &a, &b, 0 };
	LilvInstance *in = lilv_plugin_instantiate(p, 48000, f);
	if (!in) { fprintf(stderr, "no instance\n"); return 1; }
	uint32_t np = lilv_plugin_get_num_ports(p); float *mn = calloc(np, 4), *mx = calloc(np, 4), *ctl = calloc(np, 4), (*buf)[N] = calloc(np, sizeof *buf);
	uint8_t ev[1024]; char *mute = calloc(np, 1); int *kind = calloc(np, sizeof(int));
	lilv_plugin_get_port_ranges_float(p, mn, mx, ctl);
	LilvNode *A = lilv_new_uri(w, LV2_CORE__AudioPort), *I = lilv_new_uri(w, LV2_CORE__InputPort), *T = lilv_new_uri(w, LV2_ATOM__AtomPort);
	for (uint32_t i = 0; i < np; i++) {
		const LilvPort *q = lilv_plugin_get_port_by_index(p, i); int inp = lilv_port_is_a(p, q, I);
		if (lilv_port_is_a(p, q, A)) { kind[i] = inp ? 1 : 2; lilv_instance_connect_port(in, i, buf[i]); }
		else if (lilv_port_is_a(p, q, T)) { kind[i] = 3; lilv_instance_connect_port(in, i, ev); }
		else { kind[i] = inp ? 0 : 4; lilv_instance_connect_port(in, i, &ctl[i]); }
	}
	lilv_instance_activate(in);
	FILE *fi = fopen(v[2], "rb"), *fo = fopen(v[3], "wb"); if (!fi || !fo) return 1;
	struct timespec next, t0, t1; double sum = 0, most = 0; long runs = 0, over = 0;
	if (live) { struct sched_param sp = { .sched_priority = 40 }; if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp)) fprintf(stderr, "no real-time priority\n"); }
	clock_gettime(CLOCK_MONOTONIC, &next);
	double bpm = 120, beat = 0, t = 0; int arg = 4; LV2_Atom_Forge g; lv2_atom_forge_init(&g, &um); float x[N];
	for (size_t got; (got = fread(x, 4, N, fi)) == N; t += N / 48000.0) {
		for (; arg < c; arg++) {
			if (v[arg][0] == '@') { if (atof(v[arg] + 1) > t) break; continue; }
			char *e = strchr(v[arg], '='); if (!e) return 2;
			int l = e - v[arg]; if (l == 3 && !strncmp(v[arg], "bpm", 3)) { bpm = atof(e + 1); continue; }
			int ok = 0;
			for (uint32_t i = 0; i < np; i++) { const char *s = lilv_node_as_string(lilv_port_get_symbol(p, lilv_plugin_get_port_by_index(p, i)));
				if ((int)strlen(s) == l && !strncmp(s, v[arg], l)) { ok = 1; if (kind[i] == 1) mute[i] = atof(e + 1) == 0; else ctl[i] = atof(e + 1); } }
			if (!ok) { fprintf(stderr, "no port %s\n", v[arg]); return 2; }
		}
		LV2_Atom_Forge_Frame sf, of; lv2_atom_forge_set_buffer(&g, ev, sizeof ev); lv2_atom_forge_sequence_head(&g, &sf, 0); lv2_atom_forge_frame_time(&g, 0);
		lv2_atom_forge_object(&g, &of, 0, map(0, LV2_TIME__Position));
#define K(u, k, val) lv2_atom_forge_key(&g, map(0, u)); lv2_atom_forge_##k(&g, val)
		K(LV2_TIME__speed, float, 1); K(LV2_TIME__beatsPerMinute, float, bpm); K(LV2_TIME__beatsPerBar, float, 4); K(LV2_TIME__beatUnit, int, 4);
		K(LV2_TIME__bar, long, (int64_t)(beat / 4)); K(LV2_TIME__barBeat, float, beat - 4 * (int64_t)(beat / 4));
		lv2_atom_forge_pop(&g, &of); lv2_atom_forge_pop(&g, &sf); beat += N * bpm / 60 / 48000;
		for (uint32_t i = 0; i < np; i++) if (kind[i] == 1) { if (mute[i]) memset(buf[i], 0, sizeof x); else memcpy(buf[i], x, sizeof x); }
		if (live) {
			if ((next.tv_nsec += N * 1000000000LL / 48000) >= 1000000000) { next.tv_nsec -= 1000000000; next.tv_sec++; }
			clock_gettime(CLOCK_MONOTONIC, &t0);
			if (t0.tv_sec - next.tv_sec > 1) { printf("TOO SLOW after %.1f s ", t); break; }        // do not hold up the machine
			clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
		}
		clock_gettime(CLOCK_MONOTONIC, &t0);
		lilv_instance_run(in, N);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		const double us = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
		sum += us; runs++; if (us > most) most = us; if (us > 1000) over++;
		for (int k = 0; k < N; k++) for (uint32_t i = 0; i < np; i++) if (kind[i] == 2) fwrite(&buf[i][k], 4, 1, fo);
	}
	if (live) printf("avg_us=%.0f max_us=%.0f over_1ms=%ld ", sum / runs, most, over);
	for (uint32_t i = 0; i < np; i++) if (kind[i] == 4) printf("%s=%g\n", lilv_node_as_string(lilv_port_get_symbol(p, lilv_plugin_get_port_by_index(p, i))), ctl[i]);
	lilv_instance_deactivate(in); lilv_instance_free(in);
	return fclose(fo);
}
