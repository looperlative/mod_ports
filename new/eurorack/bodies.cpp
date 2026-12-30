// Resonant Bodies: the resonator of Emilie Gillet's "Rings" as an LV2 plugin. SPDX-License-Identifier: MIT
#include "rings/dsp/part.h"
#include "rings/dsp/strummer.h"
#include "../resample.hpp"
#include "lv2wrap.hpp"
#include <cstdlib>
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 256, B = (int)rings::kMaxBlockSize;
	enum { MODEL, NOTE, STRUCTURE, CHORD, BRIGHTNESS, DAMPING, POSITION, VOICES, EXCITER, STRUM, GAIN, LEVEL, MIX, COUNT };
	struct All { rings::Part part; rings::Strummer strummer; uint16_t reverb[32768]; };
	struct Free { void operator()(All *p) const { std::free(p); } };
	std::unique_ptr<All, Free> a;                    // the original counts on zeroed memory
	Blocks<B, 1, 2> blocks;
	float smooth[COUNT], mix = 0, level = 1, energy = 0;
	bool first = true, strum = false, gate = false;
	static All *zeroed() { void *p = std::calloc(1, sizeof(All)); if (!p) throw std::bad_alloc(); return (All *)p; }
	Fx(double) : a(zeroed()) {
		a->strummer.Init(0.01f, rings::kSampleRate / rings::kMaxBlockSize);
		a->part.Init(a->reverb);
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &) {
		if (p[STRUM] > .5f && !gate) strum = true;
		gate = p[STRUM] > .5f;
		blocks.process(in, out, n, [&](float (*bi)[B], float (*bo)[B]) { block(bi[0], bo, p); });
		const float lv = std::pow(10.f, p[LEVEL] / 20.f);
		for (int i = 0; i < n; i++) {
			mix += .002f * (p[MIX] / 100.f - mix);
			level += .002f * (lv - level);
			const float w = std::sin(mix * (float)M_PI_2) * level, d = std::cos(mix * (float)M_PI_2) * in[0][i];
			for (int c = 0; c < 2; c++) out[c][i] = out[c][i] * w + d;
		}
	}
	void block(const float *bi, float (*bo)[B], const float *p) {
		for (int k = 0; k < COUNT; k++) smooth[k] = first ? p[k] : smooth[k] + .05f * (p[k] - smooth[k]);
		first = false;
		if (a->part.polyphony() != (int)p[VOICES]) a->part.set_polyphony((int)p[VOICES]);
		a->part.set_model((rings::ResonatorModel)(int)p[MODEL]);
		const rings::Patch q = { std::min(smooth[STRUCTURE] / 100.f, .9995f), smooth[BRIGHTNESS] / 100.f, smooth[DAMPING] / 100.f, smooth[POSITION] / 100.f };
		rings::PerformanceState s = {};
		s.internal_note = s.internal_strum = true;
		s.tonic = smooth[NOTE];
		s.chord = (int)p[CHORD];
		// noise gate as in the original
		const float g = std::pow(10.f, smooth[GAIN] / 20.f), floor = 0.00003f;
		float x[B];
		for (int i = 0; i < B; i++) {
			const float v = bi[i] * g, e = v * v - energy;
			energy += e * (e > 0 ? 0.1f : 0.0001f);
			x[i] = v * std::min(1.f, energy / floor);
		}
		a->strummer.Process(x, B, &s);
		s.strum |= strum;
		strum = false;
		// "Pluck": the notes in the input only decide when the string is plucked
		s.internal_exciter = p[EXCITER] > .5f;
		if (s.internal_exciter) std::memset(x, 0, sizeof x);
		a->part.Process(s, q, x, bo[0], bo[1], B);
		for (int c = 0; c < 2; c++) for (int i = 0; i < B; i++) bo[c][i] = std::clamp(bo[c][i], -1.f, 1.f);
	}
};
const Info Fx::info = {
	"https://github.com/pichenettes/eurorack#resonant-bodies", "Resonant Bodies", "FilterPlugin", "Emilie Gillet", "https://github.com/pichenettes/eurorack",
	"https://spdx.org/licenses/MIT",
	"Your playing strikes a resonating object: a plate or bar, a set of sympathetic strings, or a single string, tuned to a note of your choice. It can also pluck the string itself each time it hears a new note.\nBased on an open source resonator by Emilie Gillet, who is not involved in this version.",
	1, 2, {}, false, false, {
		{ "model", "Body", Menu, 1, 0, 5, nullptr, "Plate or bar|Sympathetic strings|Single string|FM voice|Strings in a chord|String and reverb", nullptr },
		{ "note", "Note", Knob, 45, 12, 72, "midiNote", nullptr, "Tuning; 45 is the A string of a guitar" },
		{ "structure", "Structure", Knob, 45, 0, 100, "pc", nullptr, "Plate: how the overtones are spaced. Strings: tuning of the other strings. Single string: stiffness. FM: ratio" },
		{ "chord", "Chord", Menu, 0, 0, 10, nullptr, "Octaves|Fifths|Sus 4|Minor|Minor 7|Minor 9|Minor 11|6/9|Major 9|Major 7|Major", "For Strings in a chord with one or two voices. With three or four each voice has two strings, from an octave down up to an octave above" },
		{ "brightness", "Brightness", Knob, 60, 0, 100, "pc", nullptr, nullptr },
		{ "damping", "Decay", Knob, 65, 0, 100, "pc", nullptr, nullptr },
		{ "position", "Position", Knob, 30, 0, 100, "pc", nullptr, "Where the body is struck" },
		{ "voices", "Voices", Int, 1, 1, 4, nullptr, nullptr, "Each new note goes to the next one while the others ring on" },
		{ "exciter", "Exciter", Menu, 0, 0, 1, nullptr, "Input sound|Pluck on each note", nullptr },
		{ "strum", "Strum", Trigger, 0, 0, 1, nullptr, nullptr, "Plucks by hand, or moves on to the next voice" },
		{ "gain", "Input Gain", Knob, 0, -24, 24, "db", nullptr, nullptr },
		{ "level", "Level", Knob, 0, -24, 12, "db", nullptr, "Of the resonator" },
		{ "mix", "Mix", Knob, 60, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Sitar Drone", { { "model", 1 }, { "note", 40 }, { "structure", 30 }, { "brightness", 75 }, { "damping", 80 }, { "mix", 50 } } },
		{ "Struck Bowl", { { "model", 0 }, { "note", 52 }, { "structure", 62 }, { "brightness", 55 }, { "damping", 85 }, { "position", 50 }, { "voices", 2 }, { "mix", 70 } } },
		{ "Minor Harp", { { "model", 4 }, { "chord", 5 }, { "exciter", 1 }, { "damping", 75 }, { "mix", 45 } } },
		{ "String in a Hall", { { "model", 5 }, { "damping", 80 }, { "structure", 25 }, { "position", 40 } } },
	}
};
LV2WRAP(Fx)
