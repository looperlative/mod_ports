// Geometer by Destroy FX as an LV2 plugin. SPDX-License-Identifier: GPL-2.0-or-later
#include "geometer.h"
#include "../background.hpp"
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 256, CH = 2, CHUNK = 2048, BIG = 10, RING = 1 << 17;    // from 4096 samples up the work is done in the background
	enum { WINDOW, SHAPE, POINTS, POINTS_AMT, INTERP, INTERP_AMT, OP1, OP1_AMT, OP2, OP2_AMT, OP3, OP3_AMT, MIX, LEVEL, COUNT };
	PLUGIN plugin { 0 };
	PLUGINCORE a { plugin }, b { plugin };
	PLUGINCORE *core[CH] = { &a, &b };
	std::vector<float> ring = std::vector<float>(RING * CH, 0.f);
	float mix = 0, level = 1, env = 0, open = 0;
	int w = 0, window = -1, delay = 0;
	bool big = false;
	Chunked<CHUNK, CHUNK, CH, CH> bg { [this](auto *i, auto *o) { for (int c = 0; c < CH; c++) core[c]->process({ i[c], CHUNK }, { o[c], CHUNK }); } };
	Fx(double rate) {
		plugin.rate = rate;
		float p[COUNT];
		for (int i = 0; i < COUNT; i++) p[i] = info.params[i].def;
		set(p);
		for (auto *c : core) c->reset();
		window = (int)p[WINDOW];
	}
	// only while the background thread is idle
	void set(const float *p) {
		plugin.set(P_BUFSIZE, p[WINDOW]);
		plugin.set(P_SHAPE, p[SHAPE]);
		plugin.set(P_POINTSTYLE, p[POINTS]);
		plugin.set(P_POINTPARAMS + (int)p[POINTS], p[POINTS_AMT] / 100.);
		plugin.set(P_INTERPSTYLE, p[INTERP]);
		plugin.set(P_INTERPARAMS + (int)p[INTERP], p[INTERP_AMT] / 100.);
		for (int k = 0; k < 3; k++) {
			const int op = ((int)p[OP1 + 2 * k] + OP_NONE) % NUM_OPS;        // "none" comes first in the menu
			const dfx::ParameterID id = k == 0 ? P_POINTOP1 : k == 1 ? P_POINTOP2 : P_POINTOP3;
			plugin.set(id, op);
			plugin.set(id + 1 + op, p[OP1_AMT + 2 * k] / 100.);
		}
		plugin.compare();
		for (auto *c : core) c->processparameters();
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		if ((int)p[WINDOW] != window && bg.idle()) {        // starts from silence, as in the original
			window = (int)p[WINDOW];
			big = window >= BIG;
			bg.reset();
			set(p);
		}
		delay = PLUGIN::buffersizes[window] + (big ? bg.latency : 0);
		h.latency = delay;
		if (big) {
			bg.run(in, out, n, [&] { set(p); });
		} else if (bg.idle()) {
			set(p);
			for (int c = 0; c < CH; c++) core[c]->process({ in[c], (size_t)n }, { out[c], (size_t)n });
		} else for (int c = 0; c < CH; c++) std::memset(out[c], 0, n * sizeof(float));
		const float lv = std::pow(10.f, p[LEVEL] / 20.f);
		for (int i = 0; i < n; i++) {
			for (int c = 0; c < CH; c++) ring[c * RING + w] = in[c][i];
			const float *d = &ring[(w - delay) & (RING - 1)];
			w = (w + 1) & (RING - 1);
			mix += .002f * (p[MIX] / 100.f - mix);
			level += .002f * (lv - level);
			// "sing" also sings about silence, so its output closes when nothing goes in
			const float x = std::max(std::fabs(d[0]), std::fabs(d[RING]));
			env += (x > env ? .02f : .00005f) * (x - env);
			open += .003f * ((env > .0005f) - open);
			for (int c = 0; c < CH; c++) out[c][i] = out[c][i] * level * mix * open + d[c * RING] * (1 - mix);
		}
	}
};
#define OPS "Off|Double|Half|Quarter|Drop short|Mute long|Slow|Fast"
const Info Fx::info = {
	"http://destroyfx.org/#geometer", "Geometer", "SpectralPlugin", "Destroy FX", "http://destroyfx.org",
	"https://spdx.org/licenses/GPL-2.0-or-later",
	"Reduces the sound to a few points and draws a new waveform through them, like a child joining the dots. Points picks the dots, the three operations move or drop them, and Draw decides how they are joined.",
	2, 2, {}, false, true, {
		{ "window", "Window", Menu, 9, 0, 13, nullptr, "4|8|16|32|64|128|256|512|1024|2048|4096|8192|16384|32768", "Samples worked on at a time; the sound comes out that much later, and a little more from 4096 up" },
		{ "shape", "Window Shape", Menu, 0, 0, 3, nullptr, "Linear|Arrow|Wedge|Best", nullptr },
		{ "points", "Points", Menu, 0, 0, 5, nullptr, "Peaks and crossings|Regular|Random|By loudness|By slope|At a level", "Where to put the points" },
		{ "points_amount", "Points Amount", Knob, 0, 0, 100, "pc", nullptr, "Mostly: more gives fewer points" },
		{ "draw", "Draw", Menu, 0, 0, 7, nullptr, "Lines|Wrong lines|Curves|Reversed|Pulses|Overlap|Sing|Shuffle", "How the points are joined" },
		{ "draw_amount", "Draw Amount", Knob, 0, 0, 100, "pc", nullptr, nullptr },
		{ "op1", "Operation 1", Menu, 0, 0, 7, nullptr, OPS, nullptr },
		{ "op1_amount", "Amount 1", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "op2", "Operation 2", Menu, 0, 0, 7, nullptr, OPS, nullptr },
		{ "op2_amount", "Amount 2", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "op3", "Operation 3", Menu, 0, 0, 7, nullptr, OPS, nullptr },
		{ "op3_amount", "Amount 3", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "mix", "Mix", Knob, 100, 0, 100, "pc", nullptr, nullptr },
		{ "level", "Level", Knob, 0, -24, 12, "db", nullptr, nullptr },
	}, {
		{ "Atonal Singing", { { "window", 9 }, { "points", 1 }, { "points_amount", 10.112f }, { "draw", 3 } } },
		{ "Robo Sing A", { { "window", 9 }, { "shape", 3 }, { "points", 4 }, { "points_amount", 12.504f }, { "draw", 6 }, { "draw_amount", 100 }, { "op1", 7 }, { "op1_amount", 91.573f } } },
		{ "Sploop Drums", { { "window", 9 }, { "points", 4 }, { "points_amount", 57.075f }, { "draw", 6 }, { "draw_amount", 29.213f }, { "op1", 3 }, { "op2", 1 }, { "op2_amount", 50 } } },
		{ "Loudest Sing", { { "window", 9 }, { "points", 5 }, { "points_amount", 28.09f }, { "op2", 4 }, { "op2_amount", 14.045f }, { "draw", 6 }, { "draw_amount", 82.584f } } },
		{ "Slower", { { "window", 13 }, { "shape", 3 }, { "points", 1 }, { "points_amount", 30.899f }, { "draw", 5 }, { "draw_amount", 100 } } },
		{ "Space Chamber", { { "window", 13 }, { "shape", 3 }, { "points", 1 }, { "points_amount", 2.247f }, { "op2", 7 }, { "op2_amount", 72.472f }, { "draw", 2 }, { "draw_amount", 50 } } },
		{ "Robo Sing B", { { "window", 10 }, { "points", 2 }, { "points_amount", 2.247f }, { "op1", 4 }, { "op1_amount", 19.663f }, { "op2", 7 }, { "op2_amount", 100 }, { "op3", 7 }, { "op3_amount", 100 } } },
		{ "Scrubby Chorus", { { "window", 13 }, { "shape", 1 }, { "points", 2 }, { "points_amount", 97.753f }, { "op1", 4 }, { "op1_amount", 51.685f }, { "op2", 7 }, { "op2_amount", 6.18f }, { "draw", 5 }, { "draw_amount", 73.034f } } },
		{ "Time Shuffle Echo", { { "window", 13 }, { "shape", 3 }, { "points", 4 }, { "points_amount", 81 }, { "op1", 4 }, { "op1_amount", 18.3f }, { "draw", 7 }, { "draw_amount", 84 } } },
		{ "Stranger", { { "window", 13 }, { "op1", 3 }, { "op2", 3 }, { "op3", 3 }, { "draw", 5 }, { "draw_amount", 38.764f } } },
	}
};
LV2WRAP(Fx)
