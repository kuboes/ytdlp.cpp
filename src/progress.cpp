// Port of yt_dlp/utils/progress.py
#include "progress.hpp"
#include <algorithm>

namespace ytdlp {

double ProgressCalculator::now_seconds() {
    return std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

ProgressCalculator::ProgressCalculator(int64_t initial)
    : initial_(initial ? initial : 0), downloaded_(initial ? initial : 0),
      speed_(0.0, 0.7), eta_(std::nullopt, 0.9), total_(0) {
    double t = now_seconds();
    start_time_ = std::chrono::steady_clock::now();
    last_update_ = start_time_;
    times_.push_back(t);
    downloaded_hist_.push_back(downloaded_);
}

std::optional<int64_t> ProgressCalculator::total() const {
    std::lock_guard<std::mutex> g(lock_);
    return total_;
}

void ProgressCalculator::set_total(std::optional<int64_t> value) {
    std::lock_guard<std::mutex> g(lock_);
    if (value.has_value() && *value < downloaded_) value = downloaded_;
    total_ = value;
}

void ProgressCalculator::thread_reset() {
    std::lock_guard<std::mutex> g(lock_);
    thread_sizes_[std::this_thread::get_id()] = 0;
}

void ProgressCalculator::update(std::optional<int64_t> size) {
    if (!size.has_value() || *size == 0) return;
    std::lock_guard<std::mutex> g(lock_);
    auto tid = std::this_thread::get_id();
    int64_t last_size = 0;
    auto it = thread_sizes_.find(tid);
    if (it != thread_sizes_.end()) last_size = it->second;
    thread_sizes_[tid] = *size;
    update_locked(*size - last_size);
}

void ProgressCalculator::update_locked(int64_t size) {
    double current_time = now_seconds();
    downloaded_ += size;
    elapsed_ = current_time -
        std::chrono::duration<double>(start_time_.time_since_epoch()).count();
    if (total_.has_value() && downloaded_ > *total_) total_ = downloaded_;

    double last_update_s =
        std::chrono::duration<double>(last_update_.time_since_epoch()).count();
    if (last_update_s + SAMPLING_RATE > current_time) return;
    last_update_ = std::chrono::steady_clock::now();

    times_.push_back(current_time);
    downloaded_hist_.push_back(downloaded_);

    double cutoff = current_time - SAMPLING_WINDOW;
    size_t offset = std::lower_bound(times_.begin(), times_.end(), cutoff) - times_.begin();
    times_.erase(times_.begin(), times_.begin() + static_cast<long>(offset));
    downloaded_hist_.erase(downloaded_hist_.begin(),
                           downloaded_hist_.begin() + static_cast<long>(offset));
    if (times_.size() < 2) { speed_.reset(); eta_.reset(); return; }

    double download_time = current_time - times_[0];
    if (download_time == 0) return;

    speed_.set((downloaded_ - downloaded_hist_[0]) / download_time);
    if (total_.has_value() && *total_ && speed_.value().has_value() && *speed_.value() != 0
        && elapsed_ > GRACE_PERIOD) {
        eta_.set(static_cast<double>(*total_ - downloaded_) / *speed_.value());
    } else {
        eta_.reset();
    }
}

} // namespace ytdlp
