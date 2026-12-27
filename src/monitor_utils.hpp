// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lull::detail {

/// Advances @p sv past leading horizontal whitespace and carriage returns.
inline void skip_ws(std::string_view& sv) {
  std::size_t i = 0;
  while (i < sv.size() && (sv[i] == ' ' || sv[i] == '\t' || sv[i] == '\r')) {
    ++i;
  }
  sv.remove_prefix(i);
}

/// Returns @p sv with leading horizontal whitespace and trailing whitespace/newlines stripped.
inline std::string_view trim_sv(std::string_view sv) {
  std::size_t start = 0;
  while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t')) {
    ++start;
  }
  std::size_t end = sv.size();
  while (end > start && (sv[end - 1] == ' ' || sv[end - 1] == '\t' ||
                         sv[end - 1] == '\r' || sv[end - 1] == '\n')) {
    --end;
  }
  return sv.substr(start, end - start);
}

/// Reads the next whitespace-delimited token from @p sv into @p out.
/// @return false if no token remains.
inline bool read_token(std::string_view& sv, std::string_view& out) {
  skip_ws(sv);
  if (sv.empty()) return false;
  std::size_t i = 0;
  while (i < sv.size() && sv[i] != ' ' && sv[i] != '\t' && sv[i] != '\r' &&
         sv[i] != '\n') {
    ++i;
  }
  out = sv.substr(0, i);
  sv.remove_prefix(i);
  return !out.empty();
}

/// Parses the next unsigned base-10 integer from @p sv without heap allocation.
/// @return false on end-of-input or non-numeric input; @p sv is unchanged on failure.
inline bool read_u64(std::string_view& sv, uint64_t& out) {
  skip_ws(sv);
  if (sv.empty()) return false;
  auto res = std::from_chars(sv.data(), sv.data() + sv.size(), out);
  if (res.ec != std::errc{}) return false;
  sv.remove_prefix(static_cast<std::size_t>(res.ptr - sv.data()));
  return true;
}

/// Skips @p count whitespace-separated unsigned integers in @p sv.
/// @return false if fewer than @p count valid integers remain.
inline bool skip_u64(std::string_view& sv, int count) {
  uint64_t ignored = 0;
  for (int i = 0; i < count; ++i) {
    if (!read_u64(sv, ignored)) return false;
  }
  return true;
}

/// Persistent read-only FD reader for Linux /proc files.
/// Reuses one descriptor with pread(fd, ..., 0) so each poll is a single syscall
/// with zero heap allocations in steady state. Automatically grows its buffer if
/// a host has many virtual interfaces or block devices (> 8 KB).
class ProcFileReader {
 public:
  ProcFileReader() : buf_(kInitialBufSize, '\0') {}
  ~ProcFileReader() { close_fd(); }

  ProcFileReader(const ProcFileReader&) = delete;
  ProcFileReader& operator=(const ProcFileReader&) = delete;

  /// Reads the full contents of @p path starting at offset 0.
  /// @return View into the internal buffer, or std::nullopt on open/read error.
  std::optional<std::string_view> read(const std::string& path) {
    if (fd_ < 0 || path_ != path) {
      close_fd();
      fd_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
      if (fd_ < 0) return std::nullopt;
      path_ = path;
    }

    while (true) {
      // pread at offset 0 rewinds procfs pseudo-files and triggers fresh kernel
      // counter generation without reopening the descriptor.
      ssize_t n = ::pread(fd_, buf_.data(), buf_.size() - 1, 0);
      if (n <= 0) {
        close_fd();
        return std::nullopt;
      }
      const auto bytes_read = static_cast<std::size_t>(n);
      if (bytes_read == buf_.size() - 1 && buf_.size() < kMaxBufSize) {
        buf_.resize(std::min(buf_.size() * 2, kMaxBufSize));
        continue;
      }
      buf_[bytes_read] = '\0';
      return std::string_view(buf_.data(), bytes_read);
    }
  }

 private:
  static constexpr std::size_t kInitialBufSize = 8192;
  static constexpr std::size_t kMaxBufSize = 262144;

  void close_fd() {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }

  int fd_ = -1;
  std::string path_;
  std::string buf_;
};

/// Aggregation strategy used by RateSmoother over its sliding sample window.
enum class SmoothMode {
  Mean,
  Median,
};

/// Fixed-capacity sliding-window byte-rate smoother with zero heap allocations.
/// Converts cumulative monotonic byte counters into a smoothed bytes/sec rate.
template <std::size_t kMaxWindow = 8>
class RateSmoother {
 public:
  /// @param window Number of samples retained, clamped to [1, kMaxWindow].
  /// @param mode Mean for continuous streams (network) or Median for bursty
  ///        streams (disk I/O) to reject 1-2s flush spikes completely.
  explicit RateSmoother(std::size_t window, SmoothMode mode = SmoothMode::Mean)
      : window_(std::clamp<std::size_t>(window, 1, kMaxWindow)), mode_(mode) {}

  /// Records a cumulative byte count observed after @p elapsed_seconds.
  /// @return Smoothed bytes/sec, or std::nullopt on the initial baseline sample
  ///         or when @p elapsed_seconds <= 0.
  std::optional<double> record(uint64_t current_bytes, double elapsed_seconds) {
    if (elapsed_seconds <= 0.0) return std::nullopt;

    if (!last_bytes_.has_value()) {
      last_bytes_ = current_bytes;
      return std::nullopt;
    }

    // Guard against counter wrap or interface/device reset producing underflow.
    uint64_t delta =
        (current_bytes >= *last_bytes_) ? (current_bytes - *last_bytes_) : 0;
    last_bytes_ = current_bytes;

    ring_[index_] = static_cast<double>(delta) / elapsed_seconds;
    index_ = (index_ + 1) % window_;
    if (count_ < window_) ++count_;

    if (mode_ == SmoothMode::Median) {
      std::array<double, kMaxWindow> sorted{};
      for (std::size_t i = 0; i < count_; ++i) {
        sorted[i] = ring_[i];
      }
      std::sort(sorted.begin(), sorted.begin() + count_);
      if (count_ % 2 == 1) {
        return sorted[count_ / 2];
      }
      return 0.5 * (sorted[count_ / 2 - 1] + sorted[count_ / 2]);
    }

    double sum = 0.0;
    for (std::size_t i = 0; i < count_; ++i) {
      sum += ring_[i];
    }
    return sum / static_cast<double>(count_);
  }

  /// Clears baseline and history; call when the watched interface or direction changes.
  void reset() {
    last_bytes_.reset();
    count_ = 0;
    index_ = 0;
  }

 private:
  std::size_t window_;
  SmoothMode mode_;
  std::optional<uint64_t> last_bytes_;
  std::array<double, kMaxWindow> ring_{};
  std::size_t count_ = 0;
  std::size_t index_ = 0;
};

}  // namespace lull::detail
