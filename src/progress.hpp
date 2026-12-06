// Port of yt_dlp/utils/progress.py (ProgressCalculator / SmoothValue).
// Python semantics preserved: per-thread size deltas, 3s sampling window,
// 0.05s sampling rate, 1s grace period before ETA, total clamping.
#pragma once
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

namespace ytdlp {

class SmoothValue {
public:
    SmoothValue(std::optional<double> initial, double smoothing)
        : value_(initial), smooth_(initial), initial_(initial), smoothing_(smoothing) {}
    std::optional<double> value() const { return value_; }
    std::optional<double> smooth() const { return smooth_; }
    std::optional<double> initial() const { return initial_; }
    void set(double v) {
        value_ = v;
        if (!smooth_.has_value()) smooth_ = value_;
        else smooth_ = (1.0 - smoothing_) * v + smoothing_ * (*smooth_);
    }
    void reset() { value_ = smooth_ = initial_; }
private:
    std::optional<double> value_, smooth_, initial_;
    double smoothing_;
};

class ProgressCalculator {
public:
    static constexpr double SAMPLING_WINDOW = 3.0;
    static constexpr double SAMPLING_RATE = 0.05;
    static constexpr double GRACE_PERIOD = 1.0;

    explicit ProgressCalculator(int64_t initial = 0);
    std::optional<int64_t> total() const;
    void set_total(std::optional<int64_t> value);
    int64_t downloaded() const { return downloaded_; }
    double elapsed() const { return elapsed_; }
    SmoothValue& speed() { return speed_; }
    const SmoothValue& speed() const { return speed_; }
    SmoothValue& eta() { return eta_; }
    const SmoothValue& eta() const { return eta_; }
    void thread_reset();
    // size=None in Python is std::nullopt; size==0 is a no-op in Python.
    void update(std::optional<int64_t> size);
private:
    void update_locked(int64_t size);
    int64_t initial_;
    int64_t downloaded_;
    double elapsed_ = 0;
    SmoothValue speed_;
    SmoothValue eta_;
    std::optional<int64_t> total_;
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_update_;
    mutable std::mutex lock_;
    std::unordered_map<std::thread::id, int64_t> thread_sizes_;
    std::vector<double> times_;       // seconds since epoch of steady_clock
    std::vector<int64_t> downloaded_hist_;
    static double now_seconds();
};

} // namespace ytdlp
