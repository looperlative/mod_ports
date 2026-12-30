// Stands in for the Destroy FX Library's dfxplugin.h, which ties an effect to the plugin formats of its
// time. Parameters, channels and tempo come from the LV2 wrapper instead. SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "dfxmath.h"
#include "dfxpluginproperties.h"
#include "idfxsmoothedvalue.h"

#define TARGET_API_BASE_INSTANCE_TYPE int
#define DFX_EFFECT_ENTRY(c)
#define DFX_CORE_ENTRY(c)

namespace dfx {
template <class T> void deallocate(T &c) { T().swap(c); }
}

class DfxPlugin {
 public:
	struct TimeInfo { std::optional<double> mTempoBPS, mSamplesToNextBar; bool mPlaybackChanged = false; };
	using ID = dfx::ParameterID;

	DfxPlugin(int, size_t params, size_t) : now_(params), old_(params), changed_(params, true) {}
	virtual ~DfxPlugin() = default;
	virtual void initialize() {}
	virtual void cleanup() {}
	virtual void reset() noexcept {}
	virtual void processparameters() noexcept {}
	virtual void processaudio(std::span<float const *const>, std::span<float *const>, size_t) noexcept {}

	// for the adapters
	double rate = 48000;
	size_t latency = 0;
	TimeInfo time;
	void set(ID i, double v) { now_[i] = v; }
	void setRange(ID i, double lo, double hi) { if (ranges_.size() <= i) ranges_.resize(i + 1); ranges_[i] = { lo, hi }; }    // logarithmic
	void smooth() { for (auto *v : smoothed_) v->setSampleRate(rate); }
	void compare() { for (size_t i = 0; i < now_.size(); i++) { changed_[i] = first_ || now_[i] != old_[i]; old_[i] = now_[i]; } first_ = false; }

	double getparameter_f(ID i) const noexcept { return now_[i]; }
	long getparameter_i(ID i) const noexcept { return std::lround(now_[i]); }
	bool getparameter_b(ID i) const noexcept { return now_[i] > .5; }
	size_t getparameter_index(ID i) const noexcept { return (size_t)std::max(0L, getparameter_i(i)); }
	double getparameter_scalar(ID i) const noexcept { return now_[i] * .01; }          // only used for percentages
	double getparameter_gen(ID i) const noexcept { return std::log(now_[i] / ranges_[i].first) / std::log(ranges_[i].second / ranges_[i].first); }
	double expandparametervalue(ID i, double g) const noexcept { return ranges_[i].first * std::pow(ranges_[i].second / ranges_[i].first, g); }
	bool getparameterchanged(ID i) const noexcept { return changed_[i]; }
	std::optional<double> getparameterifchanged_f(ID i) const noexcept { return changed_[i] ? std::optional(now_[i]) : std::nullopt; }
	double getparametermin_f(ID i) const noexcept { return ranges_[i].first; }
	double getparametermax_f(ID i) const noexcept { return ranges_[i].second; }
	double getsamplerate() const noexcept { return rate; }
	double getsamplerate_f() const noexcept { return rate; }
	size_t getnumoutputs() const noexcept { return 2; }
	void setlatency_samples(size_t n) noexcept { latency = n; }
	void settailsize_samples(size_t) noexcept {}

 protected:
	const TimeInfo &gettimeinfo() const noexcept { return time; }
	bool hostCanDoTempo() const noexcept { return true; }
	void registerSmoothedAudioValue(dfx::ISmoothedValue &v) { smoothed_.push_back(&v); }
	void incrementSmoothedAudioValues() noexcept { for (auto *v : smoothed_) v->inc(); }


 private:
	std::vector<dfx::ISmoothedValue *> smoothed_;
	std::vector<double> now_, old_;
	std::vector<char> changed_;
	std::vector<std::pair<double, double>> ranges_;
	bool first_ = true;
};

class DfxPluginCore {
	DfxPlugin &p_;
 public:
	explicit DfxPluginCore(DfxPlugin &p) : p_(p) {}
	virtual ~DfxPluginCore() = default;
	virtual void reset() noexcept {}
	virtual void processparameters() noexcept {}
	virtual void process(std::span<float const>, std::span<float>) noexcept {}
	DfxPlugin &getplugin() noexcept { return p_; }
	long getparameter_i(dfx::ParameterID i) const noexcept { return p_.getparameter_i(i); }
	double getparameter_f(dfx::ParameterID i) const noexcept { return p_.getparameter_f(i); }
	bool getparameterchanged(dfx::ParameterID i) const noexcept { return p_.getparameterchanged(i); }
	size_t GetChannelNum() const noexcept { return 1; }      // channel 0 would also draw the window's waveform display
};
