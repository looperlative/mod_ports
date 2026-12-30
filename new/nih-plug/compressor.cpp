// Spectral Compressor by Robbert van der Helm, carried over from Rust. SPDX-License-Identifier: GPL-3.0-or-later
#include "../background.hpp"
#include <fftw3.h>
using namespace lv2wrap;

// Close to 0.01 dB, and simple enough for the compiler to do four at a time
static inline float fast_db(float x) {
	x = std::max(x, 1.1920929e-7f);
	int32_t i;
	std::memcpy(&i, &x, 4);
	const int32_t e = (i - 0x3f2aaaab) & (int32_t)0xff800000;
	const int32_t mi = i - e;
	float m;
	std::memcpy(&m, &mi, 4);
	const float f = m - 1.f, l = f * (1.f + f * (-.5f + f * (.3333333f + f * (-.25f + f * (.2f + f * (-.1666667f + f * .1428571f))))));
	return 8.6858896f * (l + (float)(e >> 23) * .69314718f);
}
static inline float fast_gain(float db) {
	const float x = std::clamp(db * .16609640f, -40.f, 40.f), r = std::floor(x), f = x - r;
	const int32_t i = ((int32_t)r + 127) << 23;
	float s;
	std::memcpy(&s, &i, 4);
	return s * (1.f + f * (.69314718f + f * (.24022651f + f * (.05550411f + f * (.00961813f + f * .00150311f)))));
}

struct Fx {
	static const Info info;
	static constexpr int MAX = 256, LO = 6, HI = 15, TOP = 1 << HI, BINS = TOP / 2 + 1, BIG = 12, RING = 1 << 17;    // from BIG up in the background
	enum { WINDOW, OVERLAP, MODE, THRESHOLD, CENTER, SLOPE, CURVE, ATTACK, RELEASE,
		DOWN_OFS, DOWN_RATIO, DOWN_ROLL, DOWN_KNEE, UP_OFS, UP_RATIO, UP_ROLL, UP_KNEE, LINK, OUTPUT, MIX, COUNT };
	using F = std::vector<float>;
	struct Side { F threshold = F(BINS), slope = F(BINS), scale = F(BINS), knee = F(1); float width = 0; bool on = false; };    // slope = 1 / ratio
	Side down, up;
	fftwf_plan fwd[HI - LO + 1], inv[HI - LO + 1];
	float *time = fftwf_alloc_real(TOP);
	fftwf_complex *freq = fftwf_alloc_complex(BINS);
	F window = F(TOP), lnf = F(BINS), env[2] = { F(BINS), F(BINS) }, side[2] = { F(BINS), F(BINS) };
	F inring[4] = { F(TOP), F(TOP), F(TOP), F(TOP) }, outring[2] = { F(TOP), F(TOP) }, dry[2] = { F(RING), F(RING) };
	const double rate;
	int target = -1, order = -1, size = 0, at = 0, since = 0, dw = 0;
	float settle = 0, mix = 1, level = 1;
	float have[COUNT] = {}, q[COUNT] = {};
	Chunked<1024, 512, 4, 2> bg { [this](auto *i, auto *o) {
		const float *ip[4] = { i[0], i[1], i[2], i[3] };
		float *op[2] = { o[0], o[1] };
		if (order != target) resize(target);      // takes too long for the audio thread
		engine(ip, op, 1024);
	} };
	Fx(double r) : rate(r) {
		for (int o = LO; o <= HI; o++) {
			fwd[o - LO] = fftwf_plan_dft_r2c_1d(1 << o, time, freq, FFTW_ESTIMATE);
			inv[o - LO] = fftwf_plan_dft_c2r_1d(1 << o, freq, time, FFTW_ESTIMATE);
		}
		for (auto &e : env) std::fill(e.begin(), e.end(), (float)M_SQRT1_2 / 8);
	}
	~Fx() {
		bg.stop();
		for (auto p : fwd) fftwf_destroy_plan(p);
		for (auto p : inv) fftwf_destroy_plan(p);
		fftwf_free(time);
		fftwf_free(freq);
	}
	void resize(int o) {
		order = o;
		size = 1 << o;
		for (int i = 0; i < size; i++) window[i] = .5f - .5f * (float)std::cos(2 * M_PI * i / (size - 1));
		lnf[0] = 0;
		for (int i = 1; i <= size / 2; i++) lnf[i] = std::log((float)(i * rate / size));
		for (auto &r : inring) std::fill_n(r.begin(), size, 0.f);
		for (auto &r : outring) std::fill_n(r.begin(), size, 0.f);
		at = since = 0;
		settle = 0;
		have[WINDOW] = -1;
	}
	void curves() {
		bool changed = false;
		for (int k = 0; k < COUNT; k++) if (k != ATTACK && k != RELEASE && k != LINK && k != OUTPUT && k != MIX && k != OVERLAP) changed |= have[k] != q[k];
		std::copy_n(q, COUNT, have);
		if (!changed) return;
		const float center = std::log(q[CENTER]), slope = q[SLOPE] - (q[MODE] < .5f ? 3 : 0);
		Side *const s[2] = { &down, &up };
		for (int k = 0; k < 2; k++) {
			const float *v = &q[k ? UP_OFS : DOWN_OFS], recip = 1 / v[1], roll = v[2] / 100, width = v[3], sign = k ? -1.f : 1.f;
			s[k]->width = width;
			s[k]->on = v[1] != 1;
			for (int i = 0; i <= size / 2; i++) {
				const float d = lnf[i] - center, t = lnf[i] / 10.001068f * roll;
				s[k]->threshold[i] = q[THRESHOLD] + slope * d + q[CURVE] * d * d + v[0];
				const float r = recip * (1 - t) + t;
				s[k]->slope[i] = r;
				s[k]->scale[i] = width > 0 ? sign * (r - 1) / (2 * width) : 0;
			}
		}
	}
	void analyse(const F &ring, float gain) {
		const int head = size - at;
		for (int i = 0; i < head; i++) time[i] = ring[at + i] * window[i] * gain;
		for (int i = head; i < size; i++) time[i] = ring[i - head] * window[i] * gain;
		fftwf_execute(fwd[order - LO]);
	}
	void hop() {
		const int overlap = 1 << (int)q[OVERLAP], bins = size / 2 + 1, mode = (int)q[MODE];
		curves();
		const float gain = std::sqrt(1 / (overlap / 4.f * 1.5f) / size), hops = (float)rate / size * overlap;
		const int firstbin = (int)std::floor(20.f / ((float)rate / 2 / bins)) + 1;
		if (mode) for (int c = 0; c < 2; c++) {
			analyse(inring[2 + c], gain);
			float *m = side[c].data();
			for (int i = 0; i < bins; i++) m[i] = std::sqrt(freq[i][0] * freq[i][0] + freq[i][1] * freq[i][1]);
		}
		auto keep = [&](float ms) { ms *= settle; return ms <= 0 ? 0.f : std::exp(-1 / (ms / 1000 * hops)); };
		const float a = keep(q[ATTACK]), r = keep(q[RELEASE]);
		settle = std::min(1.f, settle + 1 / (.15f * hops));
		const float other = q[LINK] / 200, own = 1 - other;
		for (int c = 0; c < 2; c++) {
			analyse(inring[c], gain);
			float *e = env[c].data();
			const float *s0 = side[c].data(), *s1 = side[1 - c].data();
			for (int i = 0; i < bins; i++) {
				const float m = mode == 2 ? s0[i] * own + s1[i] * other : std::sqrt(freq[i][0] * freq[i][0] + freq[i][1] * freq[i][1]);
				const float t = e[i] > m ? r : a;
				e[i] = t * e[i] + (1 - t) * m;
			}
			const float *dt = down.threshold.data(), *ds = down.slope.data(), *dk = down.scale.data();
			const float *ut = up.threshold.data(), *us = up.slope.data(), *uk = up.scale.data();
			const float dh = down.width / 2, uh = up.width / 2;
			for (int i = 0; i < bins; i++) {
				const float x = fast_db(e[i]);
				const float move = mode == 1 ? fast_db(s0[i] * own + s1[i] * other) : 0.f;
				const float td = mode == 1 ? std::max(dt[i] + move, -100.f) : dt[i], tu = mode == 1 ? std::max(ut[i] + move, -100.f) : ut[i];
				const float dx = x - td, ux = x - tu, dp = dx + dh, up2 = ux - uh;
				// above the knee, in it, below it
				const float gd = dx > dh ? dx * (ds[i] - 1) : dx > -dh ? dk[i] * dp * dp : 0.f;
				const float gu = ux < -uh ? ux * (us[i] - 1) : ux < uh ? uk[i] * up2 * up2 : 0.f;
				const float g = fast_gain(gd + (i >= firstbin && up.on && x > -100.f ? gu : 0.f));
				freq[i][0] *= g;
				freq[i][1] *= g;
			}
			fftwf_execute(inv[order - LO]);
			F &o = outring[c];
			const int head = size - at;
			for (int i = 0; i < head; i++) o[at + i] += time[i] * window[i] * gain;
			for (int i = head; i < size; i++) o[i - head] += time[i] * window[i] * gain;
		}
	}
	void engine(const float *const *in, float *const *out, int n) {
		for (int i = 0; i < n;) {
			const int step = size >> (int)q[OVERLAP], m = std::max(1, std::min({ n - i, step - since, size - at }));
			for (int c = 0; c < 2; c++) {
				std::memcpy(out[c] + i, &outring[c][at], m * sizeof(float));
				std::fill_n(&outring[c][at], m, 0.f);
			}
			for (int c = 0; c < 4; c++) std::memcpy(&inring[c][at], in[c] + i, m * sizeof(float));
			at = (at + m) & (size - 1);
			since += m;
			i += m;
			if (since >= step) { since = 0; hop(); }
		}
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		const bool idle = bg.idle();
		if ((int)p[WINDOW] + LO != target && idle) {
			std::copy_n(p, COUNT, q);
			target = (int)p[WINDOW] + LO;
			if (target < BIG) resize(target);
			bg.reset();
		}
		const bool big = target >= BIG;
		h.latency = (1 << target) + (big ? bg.latency : 0);
		if (big) bg.run(in, out, n, [&] { std::copy_n(p, COUNT, q); });
		else if (idle) { std::copy_n(p, COUNT, q); engine(in, out, n); }
		else for (int c = 0; c < 2; c++) std::memset(out[c], 0, n * sizeof(float));
		const float lv = std::pow(10.f, p[OUTPUT] / 20);
		for (int i = 0; i < n; i++) {
			mix += .002f * (p[MIX] / 100 - mix);
			level += .002f * (lv - level);
			for (int c = 0; c < 2; c++) {
				dry[c][dw] = in[c][i];
				// everything turned up at once reaches +150 dB; nobody wants to hear that
				out[c][i] = std::clamp(out[c][i] * level, -4.f, 4.f) * mix + dry[c][(dw - h.latency) & (RING - 1)] * (1 - mix);
			}
			dw = (dw + 1) & (RING - 1);
		}
	}
};
const Info Fx::info = {
	"https://github.com/robbert-vdh/nih-plug#spectral-compressor", "Spectral Compressor", "CompressorPlugin", "Robbert van der Helm", "https://github.com/robbert-vdh/nih-plug/tree/master/plugins/spectral_compressor",
	"https://spdx.org/licenses/GPL-3.0-or-later",
	"Hundreds of narrow compressors side by side, one for each slice of the spectrum. Gently, it evens out resonances; at full tilt it turns anything into singing noise. The thresholds follow a line you draw, or the spectrum of a second input, so that one sound takes on the shape of another or makes room for it.",
	4, 2, { "In L", "In R", "Sidechain L", "Sidechain R", "Out L", "Out R" }, false, true, {
		{ "window", "Window", Menu, 5, 0, 9, nullptr, "64|128|256|512|1024|2048|4096|8192|16384|32768", "Finer slices but later and more smeared sound with a larger window" },
		{ "overlap", "Overlap", Menu, 3, 2, 5, nullptr, "4x|8x|16x|32x", "More is smoother and takes more processing power" },
		{ "mode", "Mode", Menu, 0, 0, 2, nullptr, "Pink noise|Match sidechain|Sidechain compression", "Where the thresholds come from" },
		{ "threshold", "Threshold", Knob, -18, -100, 20, "db", nullptr, nullptr },
		{ "center", "Center", Log, 420, 20, 20000, "hz", nullptr, "Slope and Curve turn around this frequency" },
		{ "slope", "Slope", Knob, 0, -36, 36, "db", nullptr, "Tilts the threshold towards the highs" },
		{ "curve", "Curve", Knob, 0, -24, 24, "db", nullptr, "Bends the threshold away from the center" },
		{ "attack", "Attack", Knob, 150, 0, 2000, "ms", nullptr, nullptr },
		{ "release", "Release", Knob, 300, 0, 5000, "ms", nullptr, nullptr },
		{ "down_offset", "Down Offset", Knob, 0, -50, 50, "db", nullptr, "For compression of what is above the threshold" },
		{ "down_ratio", "Down Ratio", Log, 4, 1, 500, nullptr, nullptr, "1 is off" },
		{ "down_rolloff", "Down Hi Rolloff", Knob, 0, 0, 100, "pc", nullptr, "Compress the highs less" },
		{ "down_knee", "Down Knee", Knob, 6, 0, 36, "db", nullptr, nullptr },
		{ "up_offset", "Up Offset", Knob, 0, -50, 50, "db", nullptr, "For raising what is below the threshold" },
		{ "up_ratio", "Up Ratio", Log, 1, 1, 500, nullptr, nullptr, "1 is off" },
		{ "up_rolloff", "Up Hi Rolloff", Knob, 75, 0, 100, "pc", nullptr, "Raise the highs less" },
		{ "up_knee", "Up Knee", Knob, 6, 0, 36, "db", nullptr, nullptr },
		{ "link", "Sidechain Link", Knob, 80, 0, 100, "pc", nullptr, "How much left and right of the sidechain are shared" },
		{ "output", "Output", Knob, 0, -50, 50, "db", nullptr, nullptr },
		{ "mix", "Mix", Knob, 100, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Even Out", { { "threshold", -36 }, { "down_ratio", 3 }, { "output", 3 } } },
		{ "Singing Sustain", { { "threshold", -30 }, { "down_ratio", 20 }, { "up_ratio", 4 }, { "attack", 50 }, { "release", 600 } } },
		{ "Pink Noise Machine", { { "window", 7 }, { "threshold", -30 }, { "down_ratio", 500 }, { "up_ratio", 100 }, { "up_rolloff", 0 }, { "attack", 10 }, { "release", 100 }, { "output", -6 } } },
		{ "Shape of the Sidechain", { { "mode", 1 }, { "threshold", 0 }, { "down_ratio", 100 }, { "up_ratio", 20 }, { "up_rolloff", 0 }, { "attack", 20 }, { "release", 80 } } },
		{ "Make Room", { { "mode", 2 }, { "threshold", -40 }, { "down_ratio", 6 }, { "attack", 10 }, { "release", 150 } } },
	}
};
LV2WRAP(Fx)
