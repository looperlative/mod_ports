// Fixed-ratio sample rate changes and fixed-size blocks, for effects that run at their own rate and block size.
// SPDX-License-Identifier: ISC
#pragma once
#include <cmath>
#include <cstring>
#include <vector>

// Resamples by L/M with K taps per phase. n given to process() must be a multiple of M.
template <int L, int M, int K> class Resampler {
	float h_[L][K];                 // reversed, so that the inner loop runs forward
	std::vector<float> buf_;
 public:
	static constexpr double delay = (L * K - 2) / 2;     // in samples at L times the input rate
	Resampler(int maxIn, double cutoff /* in cycles per sample at that rate */) : buf_(K - 1 + maxIn, 0.f) {
		const int N = L * K - 1;
		std::vector<double> h(L * K, 0.0);
		double sum = 0;
		auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= (x / 2 / k) * (x / 2 / k); s += t; } return s; };
		for (int i = 0; i < N; i++) {
			const double x = i - (N - 1) / 2.0, r = 2.0 * i / (N - 1) - 1;
			h[i] = (x == 0 ? 2 * cutoff : std::sin(2 * M_PI * cutoff * x) / (M_PI * x)) * i0(6.5 * std::sqrt(1 - r * r)) / i0(6.5);
			sum += h[i];
		}
		for (int p = 0; p < L; p++) for (int k = 0; k < K; k++) h_[p][K - 1 - k] = (float)(h[p + k * L] * L / sum);
	}
	void process(const float *in, int n, float *out) {
		std::memcpy(&buf_[K - 1], in, n * sizeof(float));
		const int outs = n * L / M;
		for (int o = 0; o < outs; o++) {
			const int t = o * M;
			const float *x = &buf_[t / L], *h = h_[t % L];
			float s = 0;
			for (int k = 0; k < K; k++) s += x[k] * h[k];
			out[o] = s;
		}
		std::memmove(&buf_[0], &buf_[n], (K - 1) * sizeof(float));
	}
};

// Collects samples into blocks of B and calls f(in, out) for each; everything comes out B samples later.
template <int B, int IN, int OUT> class Blocks {
	float in_[IN][B] = {}, out_[OUT][B] = {};
	int at_ = 0;
 public:
	template <class F> void process(const float *const *in, float *const *out, int n, F &&f) {
		for (int i = 0; i < n; i++) {
			for (int c = 0; c < IN; c++) in_[c][at_] = in[c][i];
			for (int c = 0; c < OUT; c++) out[c][i] = out_[c][at_];
			if (++at_ == B) { at_ = 0; f(in_, out_); }
		}
	}
};
