// Granular Mist: the granular processor of Emilie Gillet's "Clouds" as an LV2 plugin. SPDX-License-Identifier: MIT
#include "clouds/dsp/granular_processor.h"
#include "../resample.hpp"
#include "lv2wrap.hpp"
#include <cstdlib>
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 256, B = 48, C = 32;     // 48 samples at 48 kHz are 32 at the 32 kHz of the original
	enum { MODE, FREEZE, POSITION, SIZE, PITCH, DENSITY, TEXTURE, SPREAD, FEEDBACK, REVERB, GAIN, MIX, SEED, MEMORY, COUNT };
	static constexpr size_t LARGE = 118784, SMALL = 65536 - 128;
	struct Free { void operator()(void *p) const { std::free(p); } };
	std::unique_ptr<clouds::GranularProcessor, Free> fx;        // the original counts on zeroed memory
	std::unique_ptr<uint8_t, Free> large, small;
	Resampler<2, 3, 48> d0, d1;
	Resampler<3, 2, 32> u0, u1;
	Blocks<B, 2, 2> blocks;
	float smooth[COUNT], mix = 0;
	bool seed = false, first = true, gate = false;
	template <class T> static T *zeroed(size_t n) { void *p = std::aligned_alloc(64, (n + 63) & ~63ul); if (!p) throw std::bad_alloc(); std::memset(p, 0, n); return (T *)p; }
	static constexpr double CUT = 15200.0 / 96000;
	Fx(double) : fx(zeroed<clouds::GranularProcessor>(sizeof(clouds::GranularProcessor))), large(zeroed<uint8_t>(LARGE)), small(zeroed<uint8_t>(SMALL)),
		d0(B, CUT), d1(B, CUT), u0(C, CUT), u1(C, CUT) {
		fx->Init(large.get(), LARGE, small.get(), SMALL);
		fx->set_playback_mode(clouds::PLAYBACK_MODE_GRANULAR);
		fx->set_quality(0);
		fx->Prepare();
	}
	static short s16(float x) { return (short)std::lrintf(std::clamp(x, -1.f, 1.f) * 32767.f); }
	void run(const float *const *in, float *const *out, const float *p, int n, Host &) {
		if (p[SEED] > .5f && !gate) seed = true;
		gate = p[SEED] > .5f;
		blocks.process(in, out, n, [&](float (*bi)[B], float (*bo)[B]) { block(bi, bo, p); });
		for (int i = 0; i < n; i++) {
			mix += .002f * (p[MIX] / 100.f - mix);
			const float w = std::sin(mix * (float)M_PI_2), d = std::cos(mix * (float)M_PI_2);
			for (int c = 0; c < 2; c++) out[c][i] = out[c][i] * w + in[c][i] * d;
		}
	}
	void block(float (*bi)[B], float (*bo)[B], const float *p) {
		for (int k = 0; k < COUNT; k++) smooth[k] = first ? p[k] : smooth[k] + .1f * (p[k] - smooth[k]);
		first = false;
		fx->set_playback_mode((clouds::PlaybackMode)(int)p[MODE]);
		fx->set_quality((int)p[MEMORY]);
		clouds::Parameters &q = *fx->mutable_parameters();
		q.position = smooth[POSITION] / 100.f;
		q.size = smooth[SIZE] / 100.f;
		q.pitch = p[PITCH];
		q.density = smooth[DENSITY] / 100.f;
		q.texture = smooth[TEXTURE] / 100.f;
		q.stereo_spread = smooth[SPREAD] / 100.f;
		q.feedback = smooth[FEEDBACK] / 100.f;
		q.reverb = smooth[REVERB] / 100.f;
		q.dry_wet = 1.f;                         // mixed at full quality in run()
		q.freeze = p[FREEZE] > .5f;
		q.trigger = seed;
		q.gate = seed;
		seed = false;
		float a[C], b[C];
		clouds::ShortFrame i16[C], o16[C];
		const float g = std::pow(10.f, smooth[GAIN] / 20.f);
		d0.process(bi[0], B, a);
		d1.process(bi[1], B, b);
		for (int i = 0; i < C; i++) { i16[i].l = s16(a[i] * g); i16[i].r = s16(b[i] * g); }
		fx->Prepare();
		fx->Process(i16, o16, C);
		for (int i = 0; i < C; i++) { a[i] = o16[i].l / 32768.f; b[i] = o16[i].r / 32768.f; }
		u0.process(a, C, bo[0]);
		u1.process(b, C, bo[1]);
	}
};
const Info Fx::info = {
	"https://github.com/pichenettes/eurorack#granular-mist", "Granular Mist", "SpectralPlugin", "Emilie Gillet", "https://github.com/pichenettes/eurorack",
	"https://spdx.org/licenses/MIT",
	"Records what you play and gives it back as a cloud of grains, a time stretch, a looping delay or a smeared spectrum. Freeze holds the recording so that you can play over it.\nBased on an open source granular processor by Emilie Gillet, who is not involved in this version.",
	2, 2, {}, false, false, {
		{ "mode", "Mode", Menu, 0, 0, 3, nullptr, "Grains|Time stretch|Looping delay|Spectrum", nullptr },
		{ "freeze", "Freeze", Toggle, 0, 0, 1, nullptr, nullptr, "Stop recording and keep playing what is there" },
		{ "position", "Position", Knob, 20, 0, 100, "pc", nullptr, "How far back in the recording to play from; the delay time in Looping delay" },
		{ "size", "Size", Knob, 60, 0, 100, "pc", nullptr, "Length of the grains" },
		{ "pitch", "Pitch", Knob, 0, -24, 24, "semitone12TET", nullptr, nullptr },
		{ "density", "Density", Knob, 75, 0, 100, "pc", nullptr, "Grains: none at 50 %, regular below it, random above it. Otherwise: diffusion" },
		{ "texture", "Texture", Knob, 60, 0, 100, "pc", nullptr, "Grains: from hard to soft edges, then diffusion. Otherwise: low-pass below 50 %, high-pass above" },
		{ "spread", "Spread", Knob, 50, 0, 100, "pc", nullptr, "Places the grains across the stereo field" },
		{ "feedback", "Feedback", Knob, 20, 0, 100, "pc", nullptr, nullptr },
		{ "reverb", "Reverb", Knob, 25, 0, 100, "pc", nullptr, nullptr },
		{ "gain", "Input Gain", Knob, 6, -12, 24, "db", nullptr, "Level of the recording" },
		{ "mix", "Mix", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "seed", "New Grain", Trigger, 0, 0, 1, nullptr, nullptr, "Starts one grain, or picks a new spot in the other modes" },
		{ "memory", "Memory", Menu, 0, 0, 3, nullptr, "1 s stereo|2 s mono|4 s stereo lo-fi|8 s mono lo-fi", "Changing it clears the recording" },
	}, {
		{ "Drifting Pad", { { "size", 85 }, { "density", 85 }, { "texture", 90 }, { "reverb", 60 }, { "feedback", 45 }, { "spread", 100 }, { "mix", 60 } } },
		{ "Octave Rain", { { "size", 30 }, { "density", 72 }, { "pitch", 12 }, { "texture", 40 }, { "position", 35 }, { "reverb", 40 }, { "spread", 90 } } },
		{ "Half-Speed Shadow", { { "mode", 1 }, { "pitch", -12 }, { "size", 60 }, { "texture", 45 }, { "density", 30 }, { "reverb", 30 } } },
		{ "Pitched Loop", { { "mode", 2 }, { "position", 60 }, { "pitch", 7 }, { "feedback", 55 }, { "texture", 45 }, { "density", 20 } } },
		{ "Frozen Glass", { { "mode", 3 }, { "size", 50 }, { "density", 65 }, { "texture", 50 }, { "reverb", 50 }, { "mix", 70 } } },
	}
};
LV2WRAP(Fx)
