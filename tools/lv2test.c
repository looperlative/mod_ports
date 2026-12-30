#include <sys/mman.h>
/* lv2test - load one LV2 plugin the way mod-host does and exercise it offline.
 *
 *   lv2test -l                 list "uri<TAB>bundle" for everything in LV2_PATH
 *   lv2test [-s seconds] URI   test one plugin, print one tab-separated line:
 *     verdict  uri  out_peak  mean_us  p99_us  max_us  load%  notes
 *
 * 48 kHz, 64-frame blocks. Phases: signal at default knobs (timed), silence,
 * then signal with every input control at min, max and random values.
 * A crash or hang is for the caller to notice (exit status, timeout).
 */
#define _GNU_SOURCE
#include <lilv/lilv.h>
#include <lv2/atom/atom.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/log/log.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RATE 48000
#ifndef BLOCK
#define BLOCK 64
#endif
#define ATOM_CAP 65536
int in_run; /* read by rtlock.so */
#define MAXP 1024

static char *uris[8192];
static uint32_t nuris;
static LV2_URID map(LV2_URID_Map_Handle h, const char *u) {
	(void)h;
	for (uint32_t i = 0; i < nuris; i++) if (!strcmp(uris[i], u)) return i + 1;
	if (nuris >= 8192) return 0;
	uris[nuris++] = strdup(u);
	return nuris;
}
static const char *unmap(LV2_URID_Unmap_Handle h, LV2_URID u) { (void)h; return u && u <= nuris ? uris[u - 1] : NULL; }

static int lvprintf(LV2_Log_Handle h, LV2_URID t, const char *f, va_list a) { (void)h; (void)t; return vfprintf(stderr, f, a); }
static int lprintf(LV2_Log_Handle h, LV2_URID t, const char *f, ...) { va_list a; va_start(a, f); int r = lvprintf(h, t, f, a); va_end(a); return r; }

/* Worker: jobs are queued and run between blocks, replies delivered next block. */
struct job { uint32_t size; char *data; };
static struct job jobs[256], replies[256];
static int njobs, nreplies;
static const LV2_Worker_Interface *wif;
static LV2_Handle whandle;
static LV2_Worker_Status push(struct job *q, int *n, uint32_t size, const void *d) {
	if (*n >= 256) return LV2_WORKER_ERR_NO_SPACE;
	q[*n].size = size; q[*n].data = malloc(size ? size : 1); memcpy(q[*n].data, d, size); (*n)++;
	return LV2_WORKER_SUCCESS;
}
static LV2_Worker_Status schedule(LV2_Worker_Schedule_Handle h, uint32_t s, const void *d) { (void)h; return push(jobs, &njobs, s, d); }
static LV2_Worker_Status respond(LV2_Worker_Respond_Handle h, uint32_t s, const void *d) { (void)h; return push(replies, &nreplies, s, d); }
static void do_work(void) {
	int n = njobs; struct job local[256]; memcpy(local, jobs, sizeof(local)); njobs = 0;
	for (int i = 0; i < n; i++) { if (wif && wif->work) wif->work(whandle, respond, NULL, local[i].size, local[i].data); free(local[i].data); }
}

static char *mkpath(LV2_State_Make_Path_Handle h, const char *p) { (void)h; char *r; return asprintf(&r, "/tmp/lv2test-%s", p) < 0 ? NULL : r; }
static char *apath(LV2_State_Map_Path_Handle h, const char *p) { (void)h; return strdup(p); }

enum { K_AIN, K_AOUT, K_CIN, K_COUT, K_CVIN, K_CVOUT, K_ATIN, K_ATOUT, K_OTHER };
static int kind[MAXP], integer_[MAXP], toggled[MAXP];
static float mn[MAXP], mx[MAXP], df[MAXP], *ctl, (*bufs)[BLOCK * 2];
#define PORTMEM (4096 * 1024)
static uint8_t *atoms[MAXP];
static uint32_t np;
static LilvInstance *inst;
static LV2_URID u_seq, u_chunk;
static float peak; static int nans, outs;
static double t_us[400000]; static int nt;

static int cmp(const void *a, const void *b) { double d = *(const double *)a - *(const double *)b; return (d > 0) - (d < 0); }

static void run(double secs, float amp, int timed) {
	static double ph; int blocks = (int)(secs * RATE / BLOCK);
	for (int b = 0; b < blocks; b++) {
		float in[BLOCK];
		for (int i = 0; i < BLOCK; i++) {      /* a decaying plucked A2 plus harmonics, retriggered twice a second */
			double t = fmod(ph / RATE, 0.5), e = exp(-4 * t), w = 2 * M_PI * 110 * (ph / RATE);
			in[i] = (float)(amp * e * (0.6 * sin(w) + 0.3 * sin(2 * w) + 0.1 * sin(5 * w))); ph += 1;
		}
		for (uint32_t p = 0; p < np; p++) {
			if (kind[p] == K_AIN) memcpy(bufs[p], in, sizeof in);
			else if (kind[p] == K_CVIN) for (int i = 0; i < BLOCK; i++) bufs[p][i] = df[p];
			else if (kind[p] == K_ATIN) { LV2_Atom_Sequence *s = (void *)atoms[p]; s->atom.type = u_seq; s->atom.size = sizeof(LV2_Atom_Sequence_Body); s->body.unit = 0; s->body.pad = 0; }
			else if (kind[p] == K_ATOUT) { LV2_Atom *a = (void *)atoms[p]; a->type = u_chunk; a->size = ATOM_CAP - sizeof(LV2_Atom); }
		}
		struct timespec a, c; clock_gettime(CLOCK_MONOTONIC, &a);
		in_run = 1; lilv_instance_run(inst, BLOCK); in_run = 0;
		clock_gettime(CLOCK_MONOTONIC, &c);
		if (timed && nt < 400000) t_us[nt++] = (c.tv_sec - a.tv_sec) * 1e6 + (c.tv_nsec - a.tv_nsec) / 1e3;
		int n = nreplies; nreplies = 0;
		for (int i = 0; i < n; i++) { if (wif && wif->work_response) wif->work_response(whandle, replies[i].size, replies[i].data); free(replies[i].data); }
		if (wif && wif->end_run) wif->end_run(whandle);
		do_work();
		for (uint32_t p = 0; p < np; p++) if (kind[p] == K_AOUT)
			for (int i = 0; i < BLOCK; i++) { float v = bufs[p][i]; if (!isfinite(v)) nans++; else if (fabsf(v) > peak) peak = fabsf(v); }
	}
}

int main(int argc, char **argv) {
	char *portmem = mmap(NULL, PORTMEM, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (portmem == MAP_FAILED || (MAXP * (1 + BLOCK * 2)) * sizeof(float) > PORTMEM) return 3;
	ctl = (float *)portmem; bufs = (void *)(ctl + MAXP);
	double secs = 2; int a = 1, list = 0;
	for (; a < argc && argv[a][0] == '-'; a++) { if (!strcmp(argv[a], "-l")) list = 1; else if (!strcmp(argv[a], "-s") && a + 1 < argc) secs = atof(argv[++a]); }
	LilvWorld *w = lilv_world_new(); lilv_world_load_all(w);
	const LilvPlugins *all = lilv_world_get_all_plugins(w);
	if (list) { LILV_FOREACH(plugins, i, all) { const LilvPlugin *p = lilv_plugins_get(all, i); printf("%s\t%s\n", lilv_node_as_uri(lilv_plugin_get_uri(p)), lilv_node_as_uri(lilv_plugin_get_bundle_uri(p))); } return 0; }
	if (a >= argc) return 2;
	const char *uri = argv[a]; char notes[2048] = "";
	const LilvPlugin *pl = lilv_plugins_get_by_uri(all, lilv_new_uri(w, uri));
	if (!pl) { printf("NOTFOUND\t%s\n", uri); return 1; }

	LV2_URID_Map um = { NULL, map }; LV2_URID_Unmap uu = { NULL, unmap }; LV2_Log_Log lg = { NULL, lprintf, lvprintf };
	LV2_Worker_Schedule ws = { NULL, schedule }; LV2_State_Make_Path smp = { NULL, mkpath }; LV2_State_Map_Path map_p = { NULL, apath, apath };
	int32_t bl = BLOCK, seqs = ATOM_CAP; float sr = RATE; LV2_URID ti = map(0, LV2_ATOM__Int), tf = map(0, LV2_ATOM__Float);
	u_seq = map(0, LV2_ATOM__Sequence); u_chunk = map(0, LV2_ATOM__Chunk);
	LV2_Options_Option opts[] = {
		{ LV2_OPTIONS_INSTANCE, 0, map(0, LV2_BUF_SIZE__minBlockLength), 4, ti, &bl }, { LV2_OPTIONS_INSTANCE, 0, map(0, LV2_BUF_SIZE__maxBlockLength), 4, ti, &bl },
		{ LV2_OPTIONS_INSTANCE, 0, map(0, LV2_BUF_SIZE__nominalBlockLength), 4, ti, &bl }, { LV2_OPTIONS_INSTANCE, 0, map(0, LV2_BUF_SIZE__sequenceSize), 4, ti, &seqs },
		{ LV2_OPTIONS_INSTANCE, 0, map(0, LV2_PARAMETERS__sampleRate), 4, tf, &sr }, { 0 } };
	LV2_Feature f[] = { { LV2_URID__map, &um }, { LV2_URID__unmap, &uu }, { LV2_LOG__log, &lg }, { LV2_WORKER__schedule, &ws }, { LV2_OPTIONS__options, opts },
		{ LV2_BUF_SIZE__boundedBlockLength, 0 }, { LV2_BUF_SIZE__fixedBlockLength, 0 }, { LV2_BUF_SIZE__powerOf2BlockLength, 0 }, { LV2_CORE__hardRTCapable, 0 }, { LV2_CORE__isLive, 0 },
		{ LV2_STATE__makePath, &smp }, { LV2_STATE__mapPath, &map_p }, { LV2_STATE__loadDefaultState, 0 }, { LV2_STATE__threadSafeRestore, 0 } };
	const LV2_Feature *fp[32]; int nf = sizeof f / sizeof *f; for (int i = 0; i < nf; i++) fp[i] = &f[i]; fp[nf] = NULL;
	LilvNodes *req = lilv_plugin_get_required_features(pl);
	LILV_FOREACH(nodes, i, req) { const char *u = lilv_node_as_uri(lilv_nodes_get(req, i)); int ok = 0; for (int k = 0; k < nf; k++) ok |= !strcmp(u, f[k].URI); if (!ok) { strncat(notes, "requires ", 100); strncat(notes, u, 200); strncat(notes, "; ", 3); } }

	np = lilv_plugin_get_num_ports(pl); if (np > MAXP) { printf("FAIL\t%s\t0\t0\t0\t0\t0\ttoo many ports\n", uri); return 1; }
	lilv_plugin_get_port_ranges_float(pl, mn, mx, df);
#define N(u) lilv_new_uri(w, u)
	LilvNode *cA = N(LV2_CORE__AudioPort), *cC = N(LV2_CORE__ControlPort), *cV = N(LV2_CORE__CVPort), *cT = N(LV2_ATOM__AtomPort), *cI = N(LV2_CORE__InputPort), *pI = N(LV2_CORE__integer), *pE = N(LV2_CORE__enumeration), *pT = N(LV2_CORE__toggled), *pS = N(LV2_CORE__sampleRate);
	inst = lilv_plugin_instantiate(pl, RATE, fp);
	if (!inst) { printf("FAIL\t%s\t0\t0\t0\t0\t0\tinstantiate failed; %s\n", uri, notes); return 1; }
	whandle = lilv_instance_get_handle(inst); wif = lilv_instance_get_extension_data(inst, LV2_WORKER__interface);
	int nin = 0;
	for (uint32_t p = 0; p < np; p++) {
		const LilvPort *q = lilv_plugin_get_port_by_index(pl, p); int in = lilv_port_is_a(pl, q, cI);
		if (lilv_port_is_a(pl, q, cA)) { kind[p] = in ? K_AIN : K_AOUT; nin += in; outs += !in; }
		else if (lilv_port_is_a(pl, q, cC)) kind[p] = in ? K_CIN : K_COUT;
		else if (lilv_port_is_a(pl, q, cV)) kind[p] = in ? K_CVIN : K_CVOUT;
		else if (lilv_port_is_a(pl, q, cT)) kind[p] = in ? K_ATIN : K_ATOUT;
		else kind[p] = K_OTHER;
		if (isnan(mn[p])) mn[p] = 0;
		if (isnan(mx[p])) mx[p] = 1;
		if (isnan(df[p])) df[p] = mn[p];
		if (lilv_port_has_property(pl, q, pS)) { mn[p] *= RATE; mx[p] *= RATE; }
		integer_[p] = lilv_port_has_property(pl, q, pI) || lilv_port_has_property(pl, q, pE); toggled[p] = lilv_port_has_property(pl, q, pT);
		if (kind[p] == K_CIN && (df[p] < mn[p] || df[p] > mx[p])) { strncat(notes, "default out of range: ", 60); strncat(notes, lilv_node_as_string(lilv_port_get_symbol(pl, q)), 60); strncat(notes, "; ", 3); }
		ctl[p] = df[p];
		void *d = NULL;
		if (kind[p] == K_CIN || kind[p] == K_COUT) d = &ctl[p];
		else if (kind[p] == K_ATIN || kind[p] == K_ATOUT) { if (posix_memalign((void **)&atoms[p], 64, ATOM_CAP)) return 3; memset(atoms[p], 0, ATOM_CAP); d = atoms[p]; }
		else if (kind[p] != K_OTHER) d = bufs[p];
		lilv_instance_connect_port(inst, p, d);
	}
	lilv_instance_activate(inst); do_work();
	double q = getenv("QUICK") ? 0.02 : 1; /* QUICK: only load, touch every knob, unload */
	run(0.5 * q, 0.3f, 0); peak = 0; run(secs, 0.3f, 1);
	float p0 = peak; int n0 = nans;
	run(0.5 * q, 0, 0); int n1 = nans; peak = 0;
	srand(1);
	for (int r = 0; r < 10; r++) {
		for (uint32_t p = 0; p < np; p++) if (kind[p] == K_CIN) {
			float v = r == 0 ? mn[p] : r == 1 ? mx[p] : mn[p] + (mx[p] - mn[p]) * (rand() / (float)RAND_MAX);
			if (toggled[p]) v = v > (mn[p] + mx[p]) / 2 ? mx[p] : mn[p]; else if (integer_[p]) v = roundf(v);
			ctl[p] = v;
		}
		run(0.2 * q, 0.3f, 0);
	}
	int n2 = nans; float pk2 = peak;
	/* back to defaults: does it recover? */
	for (uint32_t p = 0; p < np; p++) if (kind[p] == K_CIN) ctl[p] = df[p];
	run(0.5 * q, 0.3f, 0); nans = 0; run(0.2 * q, 0.3f, 0); int stuck = nans;
	/* mod-host frees the port buffers before deactivate(), so touching them there corrupts its heap */
	fflush(stdout); mprotect(portmem, PORTMEM, PROT_NONE); for (uint32_t p = 0; p < np; p++) { free(atoms[p]); atoms[p] = NULL; }
	lilv_instance_deactivate(inst); lilv_instance_free(inst);
	double sum = 0; for (int i = 0; i < nt; i++) sum += t_us[i];
	qsort(t_us, nt, sizeof *t_us, cmp);
	double mean = nt ? sum / nt : 0, p99 = nt ? t_us[nt * 99 / 100] : 0, m = nt ? t_us[nt - 1] : 0;
	const char *v = "ok";
	if (n0) { v = "NAN"; strncat(notes, "NaN at defaults; ", 40); } else if (n1) { v = "NAN"; strncat(notes, "NaN on silence; ", 40); }
	else if (n2) { v = "NAN"; strncat(notes, "NaN at some knob settings; ", 40); }
	if (stuck) { v = "NAN"; strncat(notes, "stays NaN; ", 40); }
	if (outs && nin && p0 < 1e-5) { if (!strcmp(v, "ok")) v = "SILENT"; }
	if (p0 > 4) { if (!strcmp(v, "ok")) v = "LOUD"; }
	if (pk2 > 30) { char s[64]; snprintf(s, 64, "peak %.0f at extremes; ", pk2); strncat(notes, s, 64); }
	if (!outs) strncat(notes, "no audio out; ", 40);
	else if (!nin) strncat(notes, "no audio in; ", 40);
	printf("%s\t%s\t%.4f\t%.1f\t%.1f\t%.1f\t%.1f\t%s\n", v, uri, p0, mean, p99, m, 100 * mean / (1e6 * BLOCK / RATE), notes);
	return 0;
}
