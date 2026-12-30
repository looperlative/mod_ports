// Darvaza (igorski.nl) as an LV2 plugin. SPDX-License-Identifier: MIT
#include "plugin_process.h"
#include "calc.h"
#include "lv2wrap.hpp"
#include <array>
#include <mutex>
using namespace lv2wrap;
float Igorski::VST::SAMPLE_RATE = 48000.f;

struct Fx {
	static const Info info;
	static constexpr int MAX = 512;
	enum { SPEED_L, SPEED_R, LINK, SHAPE, RANDOM, SLOW, HARMONY, REVERSE, RESAMPLE, CRUSH, REVERB, DRY, COUNT };
	std::unique_ptr<Igorski::PluginProcess> fx;
	std::array<float, COUNT> last;
	Fx(double rate) {
		static std::mutex m;    // the waveform tables are shared by all instances
		std::lock_guard<std::mutex> g(m);
		Igorski::VST::SAMPLE_RATE = (float)rate;
		fx = std::make_unique<Igorski::PluginProcess>(2);
		last.fill(-1.f);
		// the first call allocates the half minute of recording
		std::vector<float> z(MAX), o(MAX);
		float *in[2] = { z.data(), z.data() }, *out[2] = { o.data(), o.data() };
		fx->process<float>(in, out, 2, 2, MAX, MAX * sizeof(float));
		fx->resetReadWritePointers();
		fx->resetGates();
	}
	static float step(float v) { return (v < 3 ? v : v + 1) / 18.f; }   // upstream has "1 measure" twice
	void gates(const float *p) { fx->setGateSpeed(step(p[SPEED_L]), step(p[SPEED_R]), p[LINK] > .5f); }
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		if (h.started) { fx->resetReadWritePointers(); fx->resetGates(); }
		const bool tempo = fx->setTempo(h.bpm, h.num, h.den);
		if (!std::equal(last.begin(), last.end(), p)) {
			std::copy_n(p, (int)COUNT, last.begin());
			fx->createGateTables(p[SHAPE] * .25f + .01f);
			gates(p);
			fx->randomizeGateSpeed(p[RANDOM] <= 0 ? 0.f : step(p[RANDOM] - 1) + 1e-4f);
			fx->bitCrusher->setAmount(p[CRUSH] / 100.f);
			fx->setResampleRate(p[RESAMPLE] / 100.f);
			fx->setPlaybackRate(p[SLOW] / 100.f);
			fx->enableReverse(p[REVERSE] > .5f);
			fx->setHarmony(p[HARMONY] <= 0 ? 0.f : (p[HARMONY] - 1) / 5.f + 1e-4f);
			fx->enableReverb(p[REVERB] > .5f);
			fx->setDryMix(p[DRY] / 100.f);
		} else if (tempo) gates(p);
		fx->process<float>(const_cast<float **>(in), const_cast<float **>(out), 2, 2, n, n * sizeof(float));
	}
};
#define STEPS "4 measures|2 measures|1 measure|1/2|1/3|1/4|1/5|1/6|1/7|1/8|1/9|1/10|1/11|1/12|1/13|1/14|1/15|1/16"
const Info Fx::info = {
	"https://github.com/igorski/darvaza#darvaza", "Darvaza", "ModulatorPlugin", "igorski.nl", "https://github.com/igorski/darvaza",
	"https://spdx.org/licenses/MIT",
	"A gate in time with the tempo that opens onto a damaged copy of the sound: slowed down, dropped into a chord, reversed, resampled, crushed or frozen in a reverb.\nDry fills the gaps while the gate is shut. The author's own names for the controls are Door (shape), Sorrow (slow down), Weep (harmonize), Recast (reverse), Regret (resample), Torture (crush), Dwell (reverb) and Entry (dry).",
	2, 2, {}, true, false, {
		{ "speed_l", "Gate Speed L", Menu, 5, 0, 17, nullptr, STEPS, "Length of one gate, as a share of a measure" },
		{ "speed_r", "Gate Speed R", Menu, 17, 0, 17, nullptr, STEPS, "Used when Link is off" },
		{ "link", "Link", Toggle, 1, 0, 1, nullptr, nullptr, "Both sides use the left speed" },
		{ "shape", "Gate Shape", Menu, 0, 0, 3, nullptr, "Sine|Triangle|Sawtooth|Square", nullptr },
		{ "random", "Alternate Speed", Menu, 0, 0, 18, nullptr, "Off|" STEPS, "Speed that the gate switches to every other half measure" },
		{ "slow", "Slow Down", Knob, 0, 0, 100, "pc", nullptr, "Up to half speed" },
		{ "harmony", "Harmonize", Menu, 0, 0, 6, nullptr, "Off|Major|Mixolydian|Augmented|Neutral|Minor|Diminished", nullptr },
		{ "reverse", "Reverse", Toggle, 0, 0, 1, nullptr, nullptr, "Works together with Slow Down, Harmonize or Resample" },
		{ "resample", "Resample", Knob, 0, 0, 100, "pc", nullptr, nullptr },
		{ "crush", "Crush", Knob, 0, 0, 100, "pc", nullptr, nullptr },
		{ "reverb", "Reverb", Toggle, 0, 0, 1, nullptr, nullptr, "Freezes and thaws on every beat" },
		{ "dry", "Dry", Knob, 0, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Falling Chord", { { "harmony", 5 }, { "speed_l", 4 }, { "dry", 60 } } },
		{ "Backwards Door", { { "reverse", 1 }, { "slow", 100 }, { "speed_l", 3 }, { "shape", 1 }, { "dry", 100 } } },
		{ "Gas Crater", { { "reverb", 1 }, { "crush", 70 }, { "slow", 60 }, { "random", 13 }, { "shape", 2 }, { "dry", 30 } } },
	}
};
LV2WRAP(Fx)
