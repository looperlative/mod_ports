// Maim as an LV2 plugin without a window. SPDX-License-Identifier: GPL-3.0-only
// After Maim's own classes, by Arden Butterfield. The codecs are Maim's: LAME and BladeEnc with their insides
// made adjustable, and Opus with a bad connection. All of it runs outside the audio thread.
#include "background.hpp"
#include <memory>
#include <mutex>
#include "blade.h"
#include "lame.h"
#include "opus.h"
#undef min
#undef max
using namespace lv2wrap;

enum { ENCODER, BITRATE, DRIVE, MAKEUP, BUTTERFLY, CROSSED, STEP, INVERT, PITCH, AMPLITUDE, WINDOW, FEEDBACK, TURBO, BIAS, ERROR,
	BANDS, SHIFT, LOSS, WIDTH, JITTER, STICK, HICUT, LOCUT, MIX, COUNT };
static constexpr int FRAME = 1152, ORDERED = 20;
static constexpr int RATES[] = { 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };

template <size_t N> static int closest(int x, const int (&of)[N]) {
	int best = of[0];
	for (int v : of) if (std::abs(v - x) < std::abs(best - x)) best = v;
	return best;
}

struct Codec {
	virtual ~Codec() = default;
	virtual void run(float *const in[2], float *const out[2], const float *p) = 0;
};

// The three MP3 libraries fill tables they share when they are first used: one at a time, please.
static std::mutex tables;

struct Mp3 : Codec {
	hip_t decoder;
	unsigned char data[FRAME * 5 / 4 + 7200];
	short pcm[2][20000];
	virtual int encode(float *l, float *r) = 0;
	virtual void bend(const float *p, const int *order) = 0;
	Mp3() {
		decoder = hip_decode_init();
		hip_set_errorf(decoder, nullptr);       // it has much to say about bent files
		hip_set_debugf(decoder, nullptr);
		hip_set_msgf(decoder, nullptr);
	}
	~Mp3() override { hip_decode_exit(decoder); }
	void start() {
		float zero[2][FRAME] = {};
		for (int i = 0; i < 8; i++) {
			const int n = encode(zero[0], zero[1]);
			if (hip_decode(decoder, data, std::max(n, 0), pcm[0], pcm[1])) break;
		}
	}
	void run(float *const in[2], float *const out[2], const float *p) override {
		int order[32];
		for (int i = 0; i < 32; i++) order[i] = i;
		const int shift = (int)std::lrint(p[SHIFT]);
		for (int i = 0; i < ORDERED; i++) {
			int b = i;
			switch ((int)p[BANDS]) {
				case 1: b = ORDERED - 1 - i; break;
				case 2: b = i ^ 1; break;
				case 3: b = i ^ 3; break;
				case 4: b = i / 2; break;
				case 5: b = std::min(i * 2, 31); break;
				case 6: b = i & 1 ? ORDERED - i : i; break;
				case 7: b = i * 7 % ORDERED; break;
				case 8: b = i % 4; break;
				case 9: b = 0; break;
			}
			order[i] = ((b - shift) % 32 + 32) % 32;
		}
		bend(p, order);
		const int n = encode(in[0], in[1]);
		const int got = n > 0 ? hip_decode(decoder, data, n, pcm[0], pcm[1]) : 0;
		for (int c = 0; c < 2; c++) for (int i = 0; i < FRAME; i++) out[c][i] = got >= FRAME ? pcm[c][got - FRAME + i] / 32767.f : 0.f;
	}
};

struct Lame : Mp3 {
	static constexpr int latency = 1728;
	lame_t e;
	bool good;
	Lame(int rate, int kbit) {
		static constexpr int can[] = { 32000, 44100, 48000 };
		e = lame_init();
		lame_clear_bends(e);
		lame_set_errorf(e, nullptr);
		lame_set_debugf(e, nullptr);
		lame_set_msgf(e, nullptr);
		lame_set_in_samplerate(e, closest(rate, can));
		lame_set_out_samplerate(e, closest(rate, can));
		lame_set_brate(e, kbit);
		lame_set_VBR(e, vbr_off);               // a steady rate and no reservoir keep the latency down
		lame_set_disable_reservoir(e, 1);
		good = lame_init_params(e) == 0;
		start();
	}
	~Lame() override { lame_close(e); }
	int encode(float *l, float *r) override { return good ? lame_encode_buffer_ieee_float(e, l, r, FRAME, data, sizeof data) : 0; }
	void bend(const float *p, const int *order) override {
		const float s = p[AMPLITUDE], t = 1 - p[TURBO];
		lame_set_error_bends(e, p[ERROR]);
		lame_set_butterfly_bends(e, p[BUTTERFLY], p[CROSSED], p[CROSSED], p[BUTTERFLY]);
		lame_set_mdct_step_bends(e, p[INVERT] > .5f, (int)std::lrint(p[STEP]));
		lame_set_mdct_feedback_bends(e, p[FEEDBACK]);
		lame_set_mdct_post_shift_bends(e, (int)std::lrint(p[PITCH]), s > 0 ? s / 100 : s / 20);
		lame_set_mdct_window_increment_bends(e, (int)std::lrint(p[WINDOW]));
		lame_set_mdct_band_reassignment_bends(e, const_cast<int *>(order));
		lame_set_bitrate_squish_bends(e, t * t * t);
		lame_set_threshold_bias_bends(e, p[BIAS]);
	}
};

struct Blade : Mp3 {
	static constexpr int latency = 1057;
	encoder_flags_and_data *e;
	Blade(int rate, int kbit) {
		static constexpr int can[] = { 32000, 44100, 48000 };
		e = blade_init(closest(rate, can), std::max(kbit, 32));
		blade_clear_bends(e);
		start();
	}
	~Blade() override { blade_deinit(e); }
	int encode(float *l, float *r) override { return blade_encode_chunk(e, l, r, (char *)data); }
	void bend(const float *p, const int *order) override {
		const float s = p[AMPLITUDE], t = 1 - p[TURBO];
		blade_set_error_bends(e, p[ERROR]);
		blade_set_butterfly_bends(e, p[BUTTERFLY], p[CROSSED], p[CROSSED], p[BUTTERFLY]);
		blade_set_mdct_post_shift_bends(e, (int)std::lrint(p[PITCH]), s > 0 ? s / 100 : s / 20);
		blade_set_mdct_band_reassignment_bends(e, const_cast<int *>(order));
		blade_set_bitrate_squish_bends(e, t * t * t);
		blade_set_threshold_bias_bends(e, p[BIAS]);
		blade_set_mdct_feedback_bends(e, p[FEEDBACK]);
	}
};

struct Random {
	uint32_t s = 0x2545f491;
	uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
	float unit() { return (next() >> 8) / 16777216.f; }
	int around(int x, float by) { const int d = (int)(by * x); return x - d + (int)(next() % (2 * d + 1)); }
};

struct Opus : Codec {
	static constexpr int PACKET = 960, LEAD = 768, latency = LEAD + 312;        // LEAD: 1152 in never leaves 960 out waiting
	OpusEncoder *e = nullptr;
	OpusDecoder *d = nullptr;
	Random random;
	float in_[PACKET * 2] = {}, dec[PACKET * 2] = {}, fifo[2][FRAME * 3] = {};
	int have = 0, ready = LEAD, length = 0, count = 0, on = 1, off = 0, onnow = 1, offnow = 0;
	float loss = -1, width = -1, jitter = -1;
	bool must = false;
	unsigned char packet[10000];
	Opus() {
		int err;
		e = opus_encoder_create(48000, 2, OPUS_APPLICATION_VOIP, &err);
		d = opus_decoder_create(48000, 2, &err);
	}
	~Opus() override { if (e) opus_encoder_destroy(e); if (d) opus_decoder_destroy(d); }
	void lengths() {
		onnow = jitter > 0 ? random.around(on, jitter) : on;
		offnow = jitter > 0 ? random.around(off, jitter) : off;
	}
	bool arrives(int n) {
		const bool yes = count < onnow || must;
		must = false;
		count += n;
		if (count > onnow + offnow) { count -= onnow + offnow; lengths(); must = true; }
		return yes;
	}
	void coded(const float *p) {
		int parts = 1 << std::clamp((int)std::lround(random.unit() * p[TURBO] * 3), 0, 2);
		const int n = PACKET / parts;
		const float error = p[ERROR] * p[ERROR] * p[ERROR];
		for (int k = 0; k < parts; k++) {
			const float *x = in_ + k * n * 2;
			float *y = dec + k * n * 2;
			float peak = 0, loud = 0;
			for (int i = 0; i < n * 2; i++) peak = std::max(peak, std::fabs(x[i]));
			int use = 0;
			if (arrives(n)) {
				length = std::max(0, opus_encode_float(e, x, n, packet, sizeof packet));
				if (error > 0) for (int i = 0; i < length; i++) if (random.unit() < error) packet[i] ^= 1 << (random.next() >> 29);
				use = length;
			} else if (p[STICK] > .5f && length > 0 && opus_packet_get_nb_samples(packet, length, 48000) == n) use = length;
			const int got = d ? opus_decode_float(d, packet, use, y, n, 0) : 0;
			for (int i = std::max(got, 0) * 2; i < n * 2; i++) y[i] = 0;
			for (int i = 0; i < n * 2; i++) loud = std::max(loud, std::fabs(y[i]));
			const float most = std::min(1.f, peak * 1.5f);
			if (loud > most && loud > .0001f) for (int i = 0; i < n * 2; i++) y[i] *= most / loud;
		}
	}
	void run(float *const in[2], float *const out[2], const float *p) override {
		if (!e || !d) { for (int c = 0; c < 2; c++) std::memset(out[c], 0, FRAME * sizeof(float)); return; }
		if (p[LOSS] != loss || p[WIDTH] != width || p[JITTER] != jitter) {
			loss = p[LOSS], width = p[WIDTH], jitter = p[JITTER];
			const float len = (loss * loss * loss * 2 + .05f) * 48000;
			on = (int)(len * width);
			off = (int)(len * (1 - width));
			lengths();
		}
		opus_encoder_ctl(e, OPUS_SET_BITRATE(RATES[(int)p[BITRATE]] * 500));
		for (int i = 0; i < FRAME; i++) {
			in_[have * 2] = in[0][i];
			in_[have * 2 + 1] = in[1][i];
			if (++have < PACKET) continue;
			have = 0;
			coded(p);
			for (int j = 0; j < PACKET; j++) for (int c = 0; c < 2; c++) fifo[c][ready + j] = dec[j * 2 + c];
			ready += PACKET;
		}
		ready -= FRAME;
		for (int c = 0; c < 2; c++) {
			std::memcpy(out[c], fifo[c], FRAME * sizeof(float));
			std::memmove(fifo[c], fifo[c] + FRAME, ready * sizeof(float));
		}
	}
};

struct Fx {
	static const Info info;
	static constexpr int MAX = 4096;
	static constexpr int RING = 8192, WARM = 4;     // a new encoder first listens along for this many frames
	const int rate;
	float q[COUNT];
	std::unique_ptr<Codec> now, next;
	int kind = -1, kbit = -1, nextkind = -1, nextkbit = -1, warm = 0;
	std::atomic<int> lat { Lame::latency };
	Chunked<FRAME, 512, 2, 2> bg;
	std::vector<float> dry[2];
	int at = 0;
	float mix = 1, drive = 1, makeup = 1, hi = 0, lo = 0;
	struct Biquad {
		float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {}, z2[2] = {};
		void set(float hz, float rate, bool low) {
			hz = std::clamp(hz, 1.f, rate / 2 - 1);
			const double n = low ? 1 / std::tan(M_PI * hz / rate) : std::tan(M_PI * hz / rate), nn = n * n, g = 1 / (1 + M_SQRT2 * n + nn);
			b0 = b2 = g;
			b1 = low ? 2 * g : -2 * g;
			a1 = low ? 2 * g * (1 - nn) : 2 * g * (nn - 1);
			a2 = g * (1 - M_SQRT2 * n + nn);
		}
		float run(int c, float x) {
			const float y = b0 * x + z1[c];
			z1[c] = b1 * x - a1 * y + z2[c];
			z2[c] = b2 * x - a2 * y;
			return y;
		}
	} low, high;
	explicit Fx(double r) : rate((int)std::lrint(r)), bg([this](auto *in, auto *out) { work(in, out); }) {
		for (auto &d : dry) d.assign(RING, 0.f);
	}
	std::unique_ptr<Codec> make(int k, int b) const {
		std::lock_guard<std::mutex> one(tables);
		if (k == 0) return std::make_unique<Blade>(rate, RATES[b]);
		if (k == 1) return std::make_unique<Lame>(rate, RATES[b]);
		return std::make_unique<Opus>();
	}
	static int delay(int k) { return k == 0 ? Blade::latency : k == 1 ? Lame::latency : Opus::latency; }
	void work(float (*in)[FRAME], float (*out)[FRAME]) {
		float *const i[2] = { in[0], in[1] }, *const o[2] = { out[0], out[1] };
		const int k = (int)q[ENCODER], b = k == 2 ? 0 : (int)q[BITRATE];      // Opus changes its rate on the fly
		if (!now) { now = make(k, b); kind = k; kbit = b; lat = delay(k); }
		now->run(i, o, q);
		if (next) {
			float fresh[2][FRAME];
			float *const f[2] = { fresh[0], fresh[1] };
			next->run(i, f, q);
			if (++warm > WARM) {
				for (int c = 0; c < 2; c++) for (int s = 0; s < FRAME; s++) out[c][s] += (fresh[c][s] - out[c][s]) * s / FRAME;
				now = std::move(next);
				kind = nextkind, kbit = nextkbit;
				lat = delay(kind);
			}
		} else if (k != kind || b != kbit) { next = make(k, b); nextkind = k; nextkbit = b; warm = 0; }
	}
	void run(const float *const *in, float *const *out, const float *p, int n, Host &h) {
		if (p[HICUT] != hi) low.set(hi = p[HICUT], rate, true);
		if (p[LOCUT] != lo) high.set(lo = p[LOCUT], rate, false);
		h.latency = lat + bg.latency;
		const float dg = std::pow(10.f, p[DRIVE] / 20), mg = std::pow(10.f, p[MAKEUP] / 20);
		float wet[2][MAX];
		for (int i = 0; i < n; i++) {
			drive += .002f * (dg - drive);
			for (int c = 0; c < 2; c++) {
				const float x = std::isfinite(in[c][i]) ? in[c][i] : 0.f;
				dry[c][(at + i) & (RING - 1)] = x;
				wet[c][i] = std::clamp(x * drive, -64.f, 64.f);
			}
		}
		const float *const wi[2] = { wet[0], wet[1] };
		bg.run(wi, out, n, [&] { std::copy_n(p, COUNT, q); });
		for (int i = 0; i < n; i++) {
			makeup += .002f * (mg - makeup);
			mix += .002f * (p[MIX] / 100 - mix);
			for (int c = 0; c < 2; c++)
				out[c][i] = high.run(c, low.run(c, out[c][i])) * makeup * mix + dry[c][(at + i - h.latency) & (RING - 1)] * (1 - mix);
		}
		at = (at + n) & (RING - 1);
	}
};
const Info Fx::info = {
	"https://github.com/ArdenButterfield/Maim#maim", "Maim", "DistortionPlugin", "Arden Butterfield", "https://github.com/ArdenButterfield/Maim",
	"https://spdx.org/licenses/GPL-3.0-only",
	"Turns your sound into an MP3 and back while you play, with an encoder that has been opened up and tampered with: gurgles, whistles, ghosts and smears that no other distortion makes. Two MP3 encoders with a sound of their own, and Opus over a bad connection. Encoding takes time, so the sound comes out some 60 to 70 milliseconds late.",
	2, 2, { "In L", "In R", "Out L", "Out R" }, false, true, {
		{ "encoder", "Encoder", Menu, 1, 0, 2, nullptr, "BladeEnc|LAME|Opus", "BladeEnc is cruder than LAME. Opus is what voice calls use" },
		{ "bitrate", "Bitrate", Menu, 10, 0, 16, nullptr, "8|16|24|32|40|48|56|64|80|96|112|128|160|192|224|256|320", "In kbit/s. The MP3 encoders treat everything below 32 as 32, Opus uses half of the number" },
		{ "drive", "Drive", Knob, 0, -36, 36, "db", nullptr, "Level into the encoder" },
		{ "makeup", "Makeup Gain", Knob, 0, -36, 36, "db", nullptr, nullptr },
		{ "butterfly", "Butterfly", Knob, 1, 0, 1, nullptr, nullptr, "MP3: how much neighbouring bands are joined the way they should be" },
		{ "crossed", "Crossed", Knob, 0, 0, 1, nullptr, nullptr, "MP3: how much neighbouring bands are joined the wrong way round" },
		{ "step", "Band Step", Int, 18, 8, 18, nullptr, nullptr, "LAME: less packs the bands closer together" },
		{ "invert", "Invert Bands", Toggle, 0, 0, 1, nullptr, nullptr, "LAME: highs for lows" },
		{ "pitch", "Pitch Shift", Int, 0, -100, 100, nullptr, nullptr, "MP3: moves the whole spectrum" },
		{ "amplitude", "Amplitude Shift", Knob, 0, -1, 1, nullptr, nullptr, "MP3: adds to or takes from every part of the spectrum" },
		{ "window", "Window Step", Int, 64, -64, 64, nullptr, nullptr, "LAME: below 64 it stalls, below 0 it runs backwards" },
		{ "feedback", "Feedback", Knob, 0, 0, 1, nullptr, nullptr, "MP3: every frame smears into the next" },
		{ "turbo", "Turbo", Knob, 0, 0, 1, nullptr, nullptr, "MP3: leaves the encoder fewer bits. Opus: chops packets up" },
		{ "bias", "Threshold Bias", Knob, 0, -1, 1, nullptr, nullptr, "MP3: misleads the encoder about what can be heard" },
		{ "error", "Error", Knob, 0, 0, 1, nullptr, nullptr, "MP3: swaps parts of the spectrum. Opus: flips bits" },
		{ "bands", "Band Order", Menu, 0, 0, 9, nullptr, "Normal|Reversed|Swap 2|Swap 4|Spread|Skip|Weave|Shuffled|Lowest 4|Lowest", "MP3: which band goes where" },
		{ "band_shift", "Band Shift", Int, 0, -19, 19, nullptr, nullptr, "MP3: moves the bands around the circle" },
		{ "loss", "Loss Rate", Knob, 1, 0, 1, nullptr, nullptr, "Opus: how long the connection takes from one gap to the next" },
		{ "width", "Loss Width", Knob, 1, 0, 1, nullptr, nullptr, "Opus: how much of that gets through. 1 is a good connection" },
		{ "jitter", "Loss Jitter", Knob, 0, 0, 1, nullptr, nullptr, "Opus: makes the gaps irregular" },
		{ "stick", "Stick", Toggle, 0, 0, 1, nullptr, nullptr, "Opus: repeats the last packet instead of losing one" },
		{ "hicut", "High Cut", Log, 18000, 20, 20000, "hz", nullptr, nullptr },
		{ "locut", "Low Cut", Log, 10, 10, 20000, "hz", nullptr, nullptr },
		{ "mix", "Mix", Knob, 100, 0, 100, "pc", nullptr, nullptr },
	}, {
		{ "Bad Download", { { "encoder", 0 }, { "bitrate", 3 }, { "turbo", .3f } } },
		{ "Underwater", { { "feedback", .8f }, { "hicut", 5000 } } },
		{ "Tin Robot", { { "step", 12 }, { "bias", -.3f } } },
		{ "Upside Down", { { "invert", 1 }, { "step", 8 }, { "makeup", 6 }, { "mix", 60 } } },
		{ "Stalled", { { "window", 8 } } },
		{ "Shuffled Bands", { { "bands", 7 }, { "mix", 70 } } },
		{ "Ghost Shift", { { "pitch", 24 }, { "feedback", .4f }, { "mix", 60 } } },
		{ "Bad Connection", { { "encoder", 2 }, { "bitrate", 2 }, { "loss", .4f }, { "width", .6f }, { "jitter", .5f } } },
		{ "Frozen Call", { { "encoder", 2 }, { "bitrate", 4 }, { "loss", .55f }, { "width", .5f }, { "jitter", .3f }, { "stick", 1 } } },
	}
};
LV2WRAP(Fx)
