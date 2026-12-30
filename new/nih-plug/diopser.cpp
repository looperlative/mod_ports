// Diopser by Robbert van der Helm, carried over from Rust. SPDX-License-Identifier: GPL-3.0-or-later
#include "lv2wrap.hpp"
using namespace lv2wrap;

typedef float v2 __attribute__((vector_size(8)));       // left and right

struct Fx {
	static const Info info;
	static constexpr int MAX = 32, FILTERS = 512;       // the filters follow the knobs every 32 samples
	enum { STAGES, FREQ, RES, SPREAD, STYLE, MIX, COUNT };
	struct Filter { float b0 = 1, b1 = 0, b2 = 0, pad = 0; v2 s1 {}, s2 {}; };    // for an all-pass a1 = b1, a2 = b0
	Filter filters[FILTERS];
	const float rate;
	float now[3] = {}, step[3] = {}, goal[3] = {}, mix = 1;     // log frequency, log resonance, octaves
	int left[3] = {}, stages = 0, style = -1;
	bool first = true;
	Fx(double r) : rate((float)r) {}
	void update(bool reset) {
		const float f = std::exp(now[0]), q = std::exp(now[1]), oct = now[2];
		const float linear = oct >= 0 ? f - f * std::exp2(-oct) : f * std::exp2(oct) - f, top = rate / 2.05f;
		for (int i = 0; i < stages; i++) {
			const float where = (float)i / stages * 2 - 1;
			const float w = std::clamp(style ? f + linear * where : f * std::exp2(oct * where), 5.f, top) * 2 * (float)M_PI / rate;
			const float alpha = std::sin(w) / (2 * q), a0 = 1 / (1 + alpha);
			Filter &x = filters[i];
			x.b0 = (1 - alpha) * a0;
			x.b1 = -2 * std::cos(w) * a0;
			x.b2 = 1;
			if (reset) x.s1 = x.s2 = v2 {};
		}
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &) {
		const float want[3] = { std::log(p[FREQ]), std::log(p[RES]), p[SPREAD] };
		bool moving = false;
		for (int k = 0; k < 3; k++) {
			if (first) now[k] = goal[k] = want[k];
			if (want[k] != goal[k]) { goal[k] = want[k]; left[k] = (int)(rate * .1f); step[k] = (goal[k] - now[k]) / left[k]; }
			if (!left[k]) continue;
			const int m = std::min(n, left[k]);
			left[k] -= m;
			now[k] = left[k] ? now[k] + step[k] * m : goal[k];
			moving = true;
		}
		const bool reset = first || (int)p[STAGES] != stages || (int)p[STYLE] != style;
		stages = (int)p[STAGES];
		style = (int)p[STYLE];
		if (reset || moving) update(reset);
		v2 x[MAX];
		for (int i = 0; i < n; i++) x[i] = (v2) { in[0][i], in[1][i] };
		for (int k = 0; k < stages; k++) {
			Filter &f = filters[k];
			const float b0 = f.b0, b1 = f.b1;
			v2 s1 = f.s1, s2 = f.s2;
			for (int i = 0; i < n; i++) {
				const v2 s = x[i], y = b0 * s + s1;
				s1 = b1 * (s - y) + s2;
				s2 = s - b0 * y;
				x[i] = y;
			}
			f.s1 = s1;
			f.s2 = s2;
		}
		for (int i = 0; i < n; i++) {
			mix = first ? p[MIX] / 100 : mix + .002f * (p[MIX] / 100 - mix);
			first = false;
			for (int c = 0; c < 2; c++) out[c][i] = in[c][i] + (x[i][c] - in[c][i]) * mix;
		}
	}
};
const Info Fx::info = {
	"https://github.com/robbert-vdh/nih-plug#diopser", "Diopser", "FilterPlugin", "Robbert van der Helm", "https://github.com/robbert-vdh/nih-plug/tree/master/plugins/diopser",
	"https://spdx.org/licenses/GPL-3.0-or-later",
	"Turns the phase of the sound around one frequency, again and again, with up to 512 all-pass filters in a row. No frequency gets louder or softer, but attacks smear into chirps, zaps and laser drops. A few filters soften a pick attack; many turn it into a sound effect.",
	2, 2, {}, false, false, {
		{ "stages", "Filters", Int, 24, 0, 512, nullptr, nullptr, "Up to 40 for subtle effects, more for zaps" },
		{ "freq", "Frequency", Log, 200, 5, 20000, "hz", nullptr, "Where the phase turns" },
		{ "res", "Resonance", Log, .5f, .01f, 30, nullptr, nullptr, "Higher: a narrower range and a longer tail" },
		{ "spread", "Spread", Knob, 0, -5, 5, "oct", nullptr, "Spreads the filters over this many octaves up and down" },
		{ "style", "Spread Style", Menu, 0, 0, 1, nullptr, "Octaves|Linear", nullptr },
		{ "mix", "Mix", Knob, 100, 0, 100, "pc", nullptr, "Below 100 % it becomes a many-stage phaser at rest" },
	}, {
		{ "Soft Pick", { { "stages", 8 }, { "freq", 1200 }, { "res", .4f } } },
		{ "Laser Drop", { { "stages", 200 }, { "freq", 500 }, { "res", .5f }, { "spread", 1.5f } } },
		{ "Spring Drip", { { "stages", 160 }, { "freq", 3500 }, { "res", .7f }, { "mix", 60 } } },
		{ "Low Zap", { { "stages", 80 }, { "freq", 110 }, { "res", 1.2f } } },
	}
};
LV2WRAP(Fx)
