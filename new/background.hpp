// Work that is too long for one audio block, done on a thread of its own. SPDX-License-Identifier: ISC
//
//   Background bg([&] { ... });     submit() from the audio thread starts the function once;
//   until idle() is true again the data belongs to the thread. Neither call ever waits.
#pragma once
#include "lv2wrap.hpp"
#include <atomic>
#include <cstdlib>
#include <functional>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <thread>
#include <time.h>
#include <unistd.h>

class Background {
	std::function<void()> work_;
	sem_t wake_;
	std::atomic<bool> busy_ { false }, quit_ { false };
	const bool offline_ = std::getenv("LV2WRAP_OFFLINE");   // tests that do not run in real time do the work at once
	std::thread thread_;
	void loop() {
		lv2wrap::Flush flush;
		// ahead of everything but the audio threads, if the host is allowed to do that
		sched_param sp {};
		sp.sched_priority = 1;
		if (pthread_setschedparam(pthread_self(), SCHED_RR, &sp)) setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -10);
		for (;;) {
			while (sem_wait(&wake_)) {}
			if (quit_) return;
			timespec a, b;
			clock_gettime(CLOCK_MONOTONIC, &a);
			work_();
			clock_gettime(CLOCK_MONOTONIC, &b);
			busy_.store(false, std::memory_order_release);
			// With more work than there is time, never keep a whole core from the rest of the system.
			// Otherwise the next job is not due yet and this costs nothing.
			const long long rest = ((b.tv_sec - a.tv_sec) * 1000000000LL + (b.tv_nsec - a.tv_nsec)) / 10;
			a = { time_t(rest / 1000000000), long(rest % 1000000000) };
			nanosleep(&a, nullptr);
		}
	}
 public:
	explicit Background(std::function<void()> work) : work_(std::move(work)) {
		sem_init(&wake_, 0, 0);
		sigset_t all, old;                      // signals are for the host's own threads
		sigfillset(&all);
		pthread_sigmask(SIG_SETMASK, &all, &old);
		thread_ = std::thread([this] { loop(); });
		pthread_sigmask(SIG_SETMASK, &old, nullptr);
	}
	~Background() { stop(); sem_destroy(&wake_); }
	// Finish the job at hand and end the thread. This sleeps: spinning until idle() would keep the thread from
	// ever finishing if the caller has a higher priority on the same core.
	void stop() {
		if (!thread_.joinable()) return;
		quit_ = true;
		sem_post(&wake_);
		thread_.join();
	}
	Background(const Background &) = delete;
	bool idle() const { return !busy_.load(std::memory_order_acquire); }
	void submit() {
		if (offline_) { work_(); return; }
		busy_.store(true, std::memory_order_release);
		sem_post(&wake_);
	}
};

// Audio in chunks of CHUNK samples, worked on in the background. The thread gets TIME samples to finish;
// everything comes out CHUNK + TIME samples later. A chunk that is not ready then is left out, so the timing holds.
template <int CHUNK, int TIME, int IN, int OUT> class Chunked {
	static_assert(TIME <= CHUNK);
	float in_[IN][CHUNK] = {}, out_[OUT][CHUNK] = {}, jobin_[IN][CHUNK] = {}, jobout_[OUT][CHUNK] = {};
	int at_ = 0;
	bool late_ = true;          // nothing to pick up
	Background bg_;
 public:
	static constexpr int latency = CHUNK + TIME;
	using Buf = float[CHUNK];
	explicit Chunked(std::function<void(Buf *, Buf *)> work) : bg_([this, work] { work(jobin_, jobout_); }) {}
	bool idle() const { return bg_.idle(); }
	void stop() { bg_.stop(); }       // for destructors, before freeing what the work uses
	void reset() { std::memset(out_, 0, sizeof out_); at_ = 0; late_ = true; }      // while idle
	// prepare() is called before each chunk is handed over, when the thread is idle
	template <class F> void run(const float *const *in, float *const *out, int n, F &&prepare) {
		for (int i = 0; i < n; i++) {
			if (at_ == TIME % CHUNK) {
				if (!late_ && bg_.idle()) std::memcpy(out_, jobout_, sizeof out_); else std::memset(out_, 0, sizeof out_);
				late_ = true;
			}
			for (int c = 0; c < IN; c++) in_[c][at_] = in[c][i];
			const int r = at_ >= TIME ? at_ - TIME : at_ - TIME + CHUNK;
			for (int c = 0; c < OUT; c++) out[c][i] = out_[c][r];
			if (++at_ < CHUNK) continue;
			at_ = 0;
			if (!bg_.idle()) continue;
			std::memcpy(jobin_, in_, sizeof jobin_);
			prepare();
			bg_.submit();
			late_ = false;
		}
	}
};
