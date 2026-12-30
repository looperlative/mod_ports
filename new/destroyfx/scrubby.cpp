// Scrubby by Destroy FX as an LV2 plugin. SPDX-License-Identifier: GPL-2.0-or-later
#include "scrubby.h"
#include "lv2wrap.hpp"
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 256;
	enum { RANGE, FREEZE, RATE, RATE_MIN, SYNC, BEAT, BEAT_MIN, MOVE, MOVE_MIN, STYLE, SPLIT, PITCHES, OCT_MIN, OCT_MAX, DRY, WET, COUNT };
	Scrubby fx { 0 };
	bool wasPlaying = false;
	Fx(double rate) {
		fx.rate = rate;
		fx.setRange(kSeekRange, .3, 6000);
		fx.setRange(kSeekRate_Hz, .3, 810);
		fx.setRange(kSeekRateRandMin_Hz, .3, 810);
		fx.smooth();
		fx.initialize();
		fx.reset();
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		// semitones to use, from bit 0 = unison; the first entry leaves the pitch free
		static const int scales[] = { 0x001, 0x001, 0x081, 0x091, 0x089, 0x295, 0x4a9, 0xab5, 0x5ad, 0xfff };
		fx.set(kSeekRange, p[RANGE]);
		fx.set(kFreeze, p[FREEZE]);
		fx.set(kSeekRate_Hz, p[RATE]);
		fx.set(kSeekRateRandMin_Hz, p[RATE_MIN]);
		fx.set(kTempoSync, p[SYNC]);
		fx.set(kSeekRate_Sync, p[BEAT]);
		fx.set(kSeekRateRandMin_Sync, p[BEAT_MIN]);
		fx.set(kSeekDur, p[MOVE]);
		fx.set(kSeekDurRandMin, p[MOVE_MIN]);
		fx.set(kSpeedMode, p[STYLE]);
		fx.set(kSplitChannels, p[SPLIT]);
		fx.set(kPitchConstraint, p[PITCHES] > .5f);
		for (int i = 0; i < 12; i++) fx.set(kPitchStep0 + i, scales[(int)p[PITCHES]] >> i & 1);
		fx.set(kOctaveMin, p[OCT_MIN]);
		fx.set(kOctaveMax, p[OCT_MAX]);
		fx.set(kTempoAuto, 1);
		fx.set(kTempo, h.bpm);
		fx.set(kDryLevel, p[DRY] * p[DRY] / 10000);
		fx.set(kWetLevel, p[WET] * p[WET] / 10000);
		fx.time = {};
		fx.time.mTempoBPS = h.bpm / 60;
		fx.time.mPlaybackChanged = h.playing != wasPlaying;
		wasPlaying = h.playing;
		if (h.playing && h.beat >= 0) fx.time.mSamplesToNextBar = (h.num - std::fmod(h.beat, (double)h.num)) * 60 / h.bpm * h.rate;
		fx.compare();
		fx.processparameters();
		fx.processaudio({ in, 2 }, { out, 2 }, n);
	}
};
#define BEATS "1/6|1/5|1/4|1/3|1/2|2/3|3/4|1|2|3|4|5|6|7|8|12|16|24|32|48|64|96|333|Fastest"
const Info Fx::info = {
	"http://destroyfx.org/#scrubby", "Scrubby", "DelayPlugin", "Destroy FX", "http://destroyfx.org",
	"https://spdx.org/licenses/GPL-2.0-or-later",
	"Zips around in the last moments of your playing, like fingers scrubbing a tape or a record: again and again it picks a random spot in the recent past and hurries there, in time with the beat or freely, sliding or in steps of a scale.",
	2, 2, {}, true, false, {
		{ "range", "Range", Log, 333, .3f, 6000, "ms", nullptr, "How far back it may go" },
		{ "freeze", "Freeze", Toggle, 0, 0, 1, nullptr, nullptr, "Stop recording and scrub what is there" },
		{ "rate", "Rate", Log, 9, .3f, 810, "hz", nullptr, "New targets per second" },
		{ "rate_min", "Slowest Rate", Log, 9, .3f, 810, "hz", nullptr, "Below Rate, each target gets a random rate between the two" },
		{ "sync", "Tempo Sync", Toggle, 0, 0, 1, nullptr, nullptr, nullptr },
		{ "beat_rate", "Beat Rate", Menu, 7, 0, 23, nullptr, BEATS, "New targets per beat with Tempo Sync" },
		{ "beat_rate_min", "Slowest Beat Rate", Menu, 7, 0, 23, nullptr, BEATS, "Below Beat Rate, each target gets a random rate between the two" },
		{ "move", "Move", Knob, 100, 3, 100, "pc", nullptr, "Part of the time spent moving; silent for the rest" },
		{ "move_min", "Shortest Move", Knob, 100, 3, 100, "pc", nullptr, "Below Move, each target gets a random part between the two" },
		{ "style", "Style", Menu, 0, 0, 1, nullptr, "Robot|DJ", "Robot jumps from speed to speed, DJ speeds up and slows down" },
		{ "split", "Split Channels", Toggle, 0, 0, 1, nullptr, nullptr, "Left and right go their own ways" },
		{ "pitches", "Pitches", Menu, 0, 0, 9, nullptr, "Free|Octaves|Fifths|Major chord|Minor chord|Major pentatonic|Minor pentatonic|Major scale|Minor scale|All semitones", "Robot only: speeds that transpose to these intervals" },
		{ "oct_min", "Lowest Octave", Int, -5, -5, 0, "oct", nullptr, "-5 is no limit" },
		{ "oct_max", "Highest Octave", Int, 7, 0, 7, "oct", nullptr, "7 is no limit" },
		{ "dry", "Dry", Knob, 0, 0, 100, "pc", nullptr, nullptr },
		{ "wet", "Wet", Knob, 100, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Happy Machine", { { "range", 603 }, { "rate", 11.547f }, { "rate_min", 11.547f }, { "move", 40.8f }, { "move_min", 40.8f }, { "pitches", 2 }, { "oct_max", 1 } } },
		{ "Fake Chorus", { { "range", 3 }, { "rate", 18 }, { "rate_min", 18 }, { "split", 1 } } },
		{ "Broken Turntable", { { "range", 3000 }, { "rate", 6 }, { "rate_min", 6 }, { "style", 1 } } },
		{ "Blib", { { "range", 270 }, { "rate", 420 }, { "rate_min", 7.2f }, { "move", 57 }, { "move_min", 30 } } },
		{ "DJ Staccato", { { "range", 1800 }, { "sync", 1 }, { "beat_rate", 8 }, { "beat_rate_min", 8 }, { "move", 22.2f }, { "move_min", 22.2f }, { "style", 1 } } },
	}
};
LV2WRAP(Fx)
