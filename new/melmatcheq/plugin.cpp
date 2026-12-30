// MelMatchEQ by Hermann Meyer without its window: the matching it did there is done here. SPDX-License-Identifier: GPL-2.0-or-later
#include "lv2wrap.hpp"
#include <unistd.h>
#include <atomic>
#include <cmath>
#define FAUSTFLOAT float
#define N_(String) (String)
#define max(x, y) (((x) > (y)) ? (x) : (y))
#define min(x, y) (((x) < (y)) ? (x) : (y))
#define always_inline inline __attribute__((always_inline))
#define __rt_func
#define __rt_data
template <class T> inline T mydsp_faustpower2_f(T x) { return x * x; }
template <class T> inline T mydsp_faustpower3_f(T x) { return x * x * x; }
template <class T> inline T mydsp_faustpower4_f(T x) { return x * x * x * x; }
#include "plugin/gx_melmatcheq.h"
#include "dsp/gx_pluginlv2.h"
#include "dsp/MelEQ.cc"
#undef max
#undef min
using namespace lv2wrap;

struct Fx {
	static const Info info;
	static constexpr int MAX = 512, BANDS = 26;
	enum { LEARN_TARGET, LEARN_OWN, AMOUNT, LEVEL, CLEAR, COUNT };
	struct State { float target[BANDS], gain[BANDS], pre; int learned; };
	PluginLV2 *eq = matcheq::plugin();
	float on = 1, gain[BANDS] = {}, meter[BANDS], pre = 0, amount = 1, unused = 0, level = 1;
	float target[BANDS] = {}, peak[BANDS];
	bool learned = false, target_on = false, own_on = false, cleared = false;
	// handed over between run() and the host's thread for saving
	std::atomic<bool> pending { false }, lock { false };
	State in {}, kept {};

	Fx(double rate) {
		std::fill_n(meter, BANDS, -70.f);
		eq->set_samplerate((uint32_t)rate, eq);
		if (eq->activate_plugin) eq->activate_plugin(true, eq);
		auto port = [this](int i, float *p) { eq->connect_ports(i, p, eq); };
		port(BYPASS, &on);
		for (int b = 0; b < BANDS; b++) { port(G1 + b, &gain[b]); port(V1 + b, &meter[b]); }
		port(MATCH1, &unused);
		port(MATCH2, &unused);
		port(CLEAR_PORT, &unused);
		port(PROFILE, &unused);
		port(GAIN, &pre);
		port(MORPH, &amount);
	}
	~Fx() { if (eq->activate_plugin) eq->activate_plugin(false, eq); eq->delete_instance(eq); }
	static constexpr int CLEAR_PORT = ::CLEAR;

	bool take() { bool f = false; return lock.compare_exchange_strong(f, true, std::memory_order_acquire); }
	void save(State &s) const { auto *t = const_cast<Fx *>(this); while (!t->take()) usleep(200); s = pending ? in : kept; t->lock = false; }
	void load(const State &s) { while (!take()) usleep(200); in = s; pending = true; lock = false; }

	void flat() { std::fill_n(gain, BANDS, 0.f); pre = 0; }
	void start() { flat(); std::fill_n(peak, BANDS, -70.f); }
	bool heard() const { return *std::max_element(peak, peak + BANDS) > -60.f; }
	void run(const float *const *ins, float *const *outs, const float *p, int n, Host &) {
		bool changed = false;
		if (pending && take()) {
			std::copy_n(in.target, BANDS, target);
			for (int b = 0; b < BANDS; b++) {
				if (!std::isfinite(target[b])) target[b] = -70;
				gain[b] = std::isfinite(in.gain[b]) ? std::clamp(in.gain[b], -70.f, 10.f) : 0;
			}
			pre = std::isfinite(in.pre) ? std::clamp(in.pre, -40.f, 40.f) : 0;
			learned = in.learned;
			kept = in;
			pending = false;
			lock = false;
		}
		const bool t = p[LEARN_TARGET] > .5f, o = p[LEARN_OWN] > .5f && !t;
		// what ends is wound up before anything new starts, as both can happen at once
		if (own_on && !o) {
			if (learned && heard()) {
				// as in the original's window: the difference, moved so that no band goes above +10 dB
				float top = 0;
				for (int b = 0; b < BANDS; b++) { gain[b] = target[b] - peak[b]; top = std::max(top, gain[b]); }
				const float down = std::max(0.f, top - 10);
				for (int b = 0; b < BANDS; b++) gain[b] = std::clamp(gain[b] - down, -70.f, 10.f);
				pre = std::min(40.f, down);
			}
			changed = true;
		}
		if (target_on && !t && heard()) { std::copy_n(peak, BANDS, target); learned = changed = true; }
		if ((o && !own_on) || (t && !target_on)) start();
		own_on = o;
		target_on = t;
		const bool c = p[CLEAR] > .5f;
		if (c && !cleared) { flat(); changed = true; }
		cleared = c;
		amount = p[AMOUNT] / 100;
		eq->mono_audio(n, const_cast<float *>(ins[0]), outs[0], eq);
		if (t || o) for (int b = 0; b < BANDS; b++) if (std::isfinite(meter[b])) peak[b] = std::max(peak[b], meter[b]);
		const float lv = std::pow(10.f, p[LEVEL] / 20);
		for (int i = 0; i < n; i++) { level += .002f * (lv - level); outs[0][i] *= level; }
		if (changed) dirty = true;
		if (dirty && !pending && take()) {
			std::copy_n(target, BANDS, kept.target);
			std::copy_n(gain, BANDS, kept.gain);
			kept.pre = pre;
			kept.learned = learned;
			dirty = false;
			lock = false;
		}
	}
	bool dirty = false;
};
const Info Fx::info = {
	"https://github.com/brummer10/MelMatchEQ#match", "MelMatchEQ", "EQPlugin", "Hermann Meyer", "https://github.com/brummer10/MelMatchEQ",
	"https://spdx.org/licenses/GPL-2.0-or-later",
	"Makes one sound take on the tone of another. 1: play the sound you want, such as a recording or another guitar, with Learn Target on. 2: play your own sound with Learn Mine on. When you switch that off, a 26-band equalizer closes the gap. What it learned is saved with the pedalboard.",
	1, 1, { "In", "Out" }, false, false, {
		{ "learn_target", "Learn Target", Toggle, 0, 0, 1, nullptr, nullptr, "On while the sound to imitate is playing" },
		{ "learn_mine", "Learn Mine", Toggle, 0, 0, 1, nullptr, nullptr, "On while you play the sound to change; switch it off to match" },
		{ "amount", "Amount", Knob, 100, 0, 100, "pc", nullptr, nullptr },
		{ "level", "Level", Knob, 0, -24, 24, "db", nullptr, nullptr },
		{ "clear", "Clear", Trigger, 0, 0, 1, nullptr, nullptr, "Back to a flat response; the target stays" },
	}, {}
};
LV2WRAP(Fx)
