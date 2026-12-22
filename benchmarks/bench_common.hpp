#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace caldera::bench {

struct Args {
  std::vector<std::uint32_t> workers{1, 2, 4, 8};
  int reps = 5;
  int warmup = 1;
  bool pin = false;
  std::uint64_t size = 0;
  std::string out;
};

inline std::vector<std::uint32_t> parse_workers(std::string_view text) {
  std::vector<std::uint32_t> result;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto comma = text.find(',', start);
    const auto token =
        text.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
    if (!token.empty()) {
      result.push_back(static_cast<std::uint32_t>(std::stoul(std::string(token))));
    }
    if (comma == std::string_view::npos) {
      break;
    }
    start = comma + 1;
  }
  return result;
}

inline Args parse_args(int argc, char** argv) {
  Args args;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    auto value = [&]() -> std::string_view {
      if (i + 1 >= argc) {
        std::cerr << "missing value for " << arg << "\n";
        std::exit(2);
      }
      return argv[++i];
    };

    if (arg == "--workers") {
      args.workers = parse_workers(value());
    } else if (arg == "--reps") {
      args.reps = std::stoi(std::string(value()));
    } else if (arg == "--warmup") {
      args.warmup = std::stoi(std::string(value()));
    } else if (arg == "--pin") {
      args.pin = true;
    } else if (arg == "--size") {
      args.size = std::stoull(std::string(value()));
    } else if (arg == "--out") {
      args.out = std::string(value());
    } else {
      std::cerr << "unknown option: " << arg << "\n";
      std::exit(2);
    }
  }
  return args;
}

// Warm up, repeat, return the median wall time in milliseconds.
template <typename Fn>
double median_ms(Fn&& fn, int warmup, int reps) {
  for (int i = 0; i < warmup; ++i) {
    fn();
  }
  const int samples = std::max(reps, 1);
  std::vector<double> times;
  times.reserve(static_cast<std::size_t>(samples));
  for (int i = 0; i < samples; ++i) {
    const auto start = std::chrono::steady_clock::now();
    fn();
    const auto end = std::chrono::steady_clock::now();
    times.push_back(std::chrono::duration<double, std::milli>(end - start).count());
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

// Emits CSV rows to stdout and mirrors them into --out.
class Recorder {
public:
  Recorder(std::string benchmark, std::string out_path)
      : benchmark_(std::move(benchmark)), out_path_(std::move(out_path)) {
    buffer_ << "benchmark,workers,param,metric,value,unit\n";
  }

  void emit(std::uint32_t workers, std::string_view param, std::string_view metric, double value,
            std::string_view unit) {
    std::ostringstream row;
    row << benchmark_ << ',' << workers << ',' << param << ',' << metric << ',' << value << ','
        << unit << '\n';
    std::cout << row.str();
    buffer_ << row.str();
  }

  ~Recorder() {
    if (out_path_.empty()) {
      return;
    }
    std::ofstream out(out_path_);
    out << buffer_.str();
  }

private:
  std::string benchmark_;
  std::string out_path_;
  std::ostringstream buffer_;
};

}  // namespace caldera::bench
