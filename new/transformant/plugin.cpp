// Transformant (igorski.nl) as an LV2 plugin. SPDX-License-Identifier: MIT
#include "pluginprocess.h"
#include "calc.h"
#include "lv2wrap.hpp"
#include <array>
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 512;
	enum { THRESHOLD, VOWEL_L, RATE_L, DEPTH_L, LINK, VOWEL_R, RATE_R, DEPTH_R, DIST, DRIVE, ORDER, MIX, COUNT };
	Igorski::PluginProcess fx;
	std::array<float, COUNT> last;
	Fx(double rate) : fx(2, (float)rate, MAX) { last.fill(-1.f); }
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		if (!std::equal(last.begin(), last.end(), p)) { std::copy_n(p, (int)COUNT, last.begin()); sync(p); }
		if (h.started) { fx.formantFilterL.lfo.reset(); fx.formantFilterR.lfo.reset(); }
		fx.process<float>(const_cast<float **>(in), const_cast<float **>(out), 2, 2, n, n * sizeof(float));
	}
	// the LFO rate is a share of its range; exactly 0 stops it
	static float rate(float hz) { return hz <= 0.f ? 0.f : std::max(1e-6f, (hz - Igorski::VST::MIN_LFO_RATE()) / (Igorski::VST::MAX_LFO_RATE() - Igorski::VST::MIN_LFO_RATE())); }
	void sync(const float *p) {
		auto &l = fx.formantFilterL, &r = fx.formantFilterR;
		fx.setDryWetMix(p[MIX] / 100.f);
		fx.distortionPostMix = p[ORDER] > 0.5f;
		fx.distortionTypeCrusher = p[DIST] > 0.5f;
		fx.bitCrusher.setAmount(p[DRIVE] / 100.f);
		fx.waveShaper.setAmount(p[DRIVE] / 100.f);
		l.setThreshold(p[THRESHOLD] / 100.f);
		r.setThreshold(p[THRESHOLD] / 100.f);
		l.setVowel(p[VOWEL_L]);
		l.setLFO(rate(p[RATE_L]), p[DEPTH_L] / 100.f);
		const bool link = p[LINK] > 0.5f;
		r.setVowel(p[link ? VOWEL_L : VOWEL_R]);
		r.setLFO(rate(p[link ? RATE_L : RATE_R]), p[link ? DEPTH_L : DEPTH_R] / 100.f);
		if (link) r.lfo.setAccumulator(l.lfo.getAccumulator());
	}
};
const Info Fx::info = {
	"https://github.com/igorski/transformant#transformant", "Transformant", "FilterPlugin", "igorski.nl", "https://github.com/igorski/transformant",
	"https://spdx.org/licenses/MIT",
	"Makes the sound talk: a formant filter that shapes it into vowels, by hand or swept by an LFO, separately for left and right, with a waveshaper or bit crusher before or after it.\nWith Threshold above 0 the vowels only come in on the louder notes.",
	2, 2, {}, true, false, {
		{ "threshold", "Threshold", Knob, 25, 0, 100, "pc", nullptr, "Level above which the vowels come in. At 0 they are always there." },
		{ "vowel_l", "Vowel", Knob, 0, 0, 1, nullptr, nullptr, "Vowel of the left side, or of both when linked" },
		{ "rate_l", "LFO Rate", Knob, 0, 0, 10, "hz", nullptr, "0 turns the LFO off" },
		{ "depth_l", "LFO Depth", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "link", "Link Right", Toggle, 1, 0, 1, nullptr, nullptr, "The right side follows the left; off, it has its own three controls" },
		{ "vowel_r", "Vowel R", Knob, 0, 0, 1, nullptr, nullptr, nullptr },
		{ "rate_r", "LFO Rate R", Knob, 0, 0, 10, "hz", nullptr, nullptr },
		{ "depth_r", "LFO Depth R", Knob, 50, 0, 100, "pc", nullptr, nullptr },
		{ "distortion", "Distortion", Menu, 0, 0, 1, nullptr, "Waveshaper|Bit crusher", nullptr },
		{ "drive", "Drive", Knob, 0, 0, 100, "pc", nullptr, nullptr },
		{ "order", "Position", Menu, 0, 0, 1, nullptr, "Before the vowels|After the vowels", nullptr },
		{ "mix", "Mix", Knob, 75, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Slow Talker", { { "rate_l", .4f }, { "vowel_l", .5f }, { "depth_l", 100 }, { "threshold", 0 }, { "mix", 85 } } },
		{ "Robot Choir", { { "rate_l", 1.5f }, { "vowel_l", .7f }, { "link", 0 }, { "vowel_r", .35f }, { "rate_r", .9f }, { "distortion", 1 }, { "drive", 60 }, { "threshold", 0 } } },
		{ "Growl on Accents", { { "threshold", 45 }, { "vowel_l", .2f }, { "drive", 70 }, { "order", 1 }, { "mix", 100 } } },
	}
};
LV2WRAP(Fx)
