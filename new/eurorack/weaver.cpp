// Wave Weaver: the cross-modulator of Emilie Gillet's "Warps" as an LV2 plugin. SPDX-License-Identifier: MIT
#include "warps/dsp/modulator.h"
#include "../resample.hpp"
#include "lv2wrap.hpp"
#include <cstdlib>
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 256, B = 24, C = 48;     // the original runs at 96 kHz, in blocks that divide by 12
	enum { MODE, ALGORITHM, TIMBRE, CARRIER, NOTE, DRIVE, CARRIER_DRIVE, SHIFT, FEEDBACK, DRONE, LEVEL, MIX, COUNT };
	struct Free { void operator()(warps::Modulator *p) const { std::free(p); } };
	std::unique_ptr<warps::Modulator, Free> fx;         // the original counts on zeroed memory
	static constexpr double CUT = 22000.0 / 96000;
	Resampler<2, 1, 24> u0, u1;
	Resampler<1, 2, 48> d0;
	Blocks<B, 2, 1> blocks;
	// What the resampling and the blocks delay, plus the original's own converters; the dry sound gets the same
	static constexpr int DELAY = B + 23 + 3;
	float smooth[COUNT], mix = 0, level = 1, dry[64] = {}, env = 0, open = 0;
	int at = 0;
	bool first = true;
	static warps::Modulator *zeroed() { void *p = std::calloc(1, sizeof(warps::Modulator)); if (!p) throw std::bad_alloc(); return (warps::Modulator *)p; }
	Fx(double) : fx(zeroed()), u0(B, CUT), u1(B, CUT), d0(C, CUT) { fx->Init(96000.f); }
	static short s16(float x) { return (short)std::lrintf(std::clamp(x, -1.f, 1.f) * 32767.f); }
	void run(const float *const *in, float *const *out, const float *p, int n, Host &) {
		blocks.process(in, out, n, [&](float (*bi)[B], float (*bo)[B]) { block(bi, bo[0], p); });
		const float lv = std::pow(10.f, p[LEVEL] / 20.f);
		for (int i = 0; i < n; i++) {
			mix += .002f * (p[MIX] / 100.f - mix);
			level += .002f * (lv - level);
			dry[at] = in[0][i];
			const float d = dry[(at - DELAY) & 63];
			at = (at + 1) & 63;
			// the oscillator of some algorithms sounds without any input, so it is only let through while there is some
			const float a = std::fabs(d);
			env += (a > env ? .02f : .00008f) * (a - env);
			open += .003f * ((p[DRONE] > .5f || env > .001f) - open);
			out[0][i] = out[0][i] * level * mix * open + d * (1 - mix);
		}
	}
	void block(float (*bi)[B], float *bo, const float *p) {
		for (int k = 0; k < COUNT; k++) smooth[k] = first ? p[k] : smooth[k] + .05f * (p[k] - smooth[k]);
		first = false;
		warps::Parameters &q = *fx->mutable_parameters();
		const bool shifter = p[MODE] > .5f;
		auto sq = [](float v) { v /= 100.f; return v * v; };
		fx->set_easter_egg(shifter);
		q.carrier_shape = (int)p[CARRIER];
		q.modulation_parameter = smooth[TIMBRE] / 100.f;
		q.note = smooth[NOTE];
		float alg = smooth[ALGORITHM] / 8.f;
		if (alg <= .125f) alg = std::clamp(alg * 1.08f - .01f, 0.f, 1.f);    // as in the original, against wavefolder bleed
		q.modulation_algorithm = alg;
		q.frequency_shift_pot = .5f + smooth[SHIFT] / 200.f;
		q.frequency_shift_cv = 0;
		q.phase_shift = q.frequency_shift_pot;
		q.channel_drive[0] = shifter ? sq(smooth[FEEDBACK]) : sq(smooth[CARRIER_DRIVE]);
		q.channel_drive[1] = shifter ? 1.f : sq(smooth[DRIVE]);
		float m[C], c[C];
		warps::ShortFrame i16[C], o16[C];
		u0.process(bi[0], B, m);
		u1.process(bi[1], B, c);
		for (int i = 0; i < C; i++) { i16[i].l = s16(c[i]); i16[i].r = s16(m[i]); }
		fx->Process(i16, o16, C);
		for (int i = 0; i < C; i++) m[i] = o16[i].l / 32768.f;
		d0.process(m, C, bo);
	}
};
const Info Fx::info = {
	"https://github.com/pichenettes/eurorack#wave-weaver", "Wave Weaver", "ModulatorPlugin", "Emilie Gillet", "https://github.com/pichenettes/eurorack",
	"https://spdx.org/licenses/MIT",
	"Blends two sounds into one: your playing and either a second input or a built-in oscillator. The Algorithm knob glides from a crossfade through a wavefolder, two ring modulators, bitwise XOR and a comparator to a 20-band vocoder. A second mode shifts all frequencies up or down.\nBased on an open source meta-modulator by Emilie Gillet, who is not involved in this version.",
	2, 1, { "In", "Carrier", "Out" }, false, false, {
		{ "mode", "Mode", Menu, 0, 0, 1, nullptr, "Cross-modulate|Frequency shifter", nullptr },
		{ "algorithm", "Algorithm", Knob, 2, 0, 8, nullptr, nullptr, "0 crossfade, 1 fold, 2 analog ring modulator, 3 digital ring modulator, 4 XOR, 5 comparator, 6 to 8 vocoder with ever longer release" },
		{ "timbre", "Timbre", Knob, 50, 0, 100, "pc", nullptr, "Depth or colour of the algorithm; formant shift of the vocoder; balance of up and down in the frequency shifter" },
		{ "carrier", "Carrier", Menu, 1, 0, 3, nullptr, "Carrier input|Sine (vocoder: saw)|Triangle (vocoder: pulse)|Saw (vocoder: noise)", "With an oscillator the carrier input modulates its phase or pitch" },
		{ "note", "Note", Knob, 57, 12, 108, "midiNote", nullptr, "Pitch of the oscillator" },
		{ "drive", "Drive", Knob, 80, 0, 100, "pc", nullptr, nullptr },
		{ "carrier_drive", "Carrier Drive", Knob, 80, 0, 100, "pc", nullptr, "For the carrier input" },
		{ "shift", "Shift", Knob, 10, -100, 100, "pc", nullptr, "Frequency shifter only; small amounts move by fractions of a hertz. With the carrier input it turns the phase instead" },
		{ "feedback", "Feedback", Knob, 0, 0, 100, "pc", nullptr, "Frequency shifter only" },
		{ "drone", "Drone", Toggle, 0, 0, 1, nullptr, nullptr, "Let the oscillator sound on when you stop playing" },
		{ "level", "Level", Knob, 0, -24, 12, "db", nullptr, nullptr },
		{ "mix", "Mix", Knob, 100, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Bell Ring", { { "algorithm", 2 }, { "note", 69 }, { "timbre", 40 }, { "mix", 60 } } },
		{ "Folded Fuzz", { { "algorithm", 1 }, { "timbre", 70 }, { "note", 33 }, { "drive", 95 } } },
		{ "Talking Saw", { { "algorithm", 6.5f }, { "carrier", 1 }, { "note", 45 }, { "timbre", 50 }, { "level", 6 } } },
		{ "Barber Pole", { { "mode", 1 }, { "shift", 6 }, { "feedback", 60 }, { "mix", 50 } } },
	}
};
LV2WRAP(Fx)
