#include "test_framework.hpp"

#include <cstdio>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace caldera::test {
namespace {

int g_failures = 0;

}  // namespace

std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

Registrar::Registrar(std::string name, void (*fn)()) {
  registry().push_back(TestCase{std::move(name), fn});
}

void record_check_failure(const char* file, int line, const char* expression) {
  ++g_failures;
  std::fprintf(stderr, "  CHECK failed at %s:%d: %s\n", file, line, expression);
}

void report_failure(const char* file, int line, const char* expression, bool fatal) {
  if (!fatal) {
    record_check_failure(file, line, expression);
    return;
  }
  ++g_failures;
  std::fprintf(stderr, "  REQUIRE failed at %s:%d: %s\n", file, line, expression);
  throw TestFailure(expression);
}

int run_all(int argc, char** argv) {
  const std::string filter = argc > 1 ? argv[1] : "";
  int failed_tests = 0;
  int ran = 0;

  for (const auto& test : registry()) {
    if (!filter.empty() && test.name.find(filter) == std::string::npos) {
      continue;
    }
    ++ran;
    const int before = g_failures;
    std::printf("[ RUN      ] %s\n", test.name.c_str());
    try {
      test.fn();
    } catch (const TestFailure&) {
      // Already reported.
    } catch (const std::exception& error) {
      ++g_failures;
      std::fprintf(stderr, "  unexpected exception: %s\n", error.what());
    } catch (...) {
      ++g_failures;
      std::fprintf(stderr, "  unexpected unknown exception\n");
    }
    if (g_failures != before) {
      ++failed_tests;
      std::printf("[  FAILED  ] %s\n", test.name.c_str());
    } else {
      std::printf("[  PASSED  ] %s\n", test.name.c_str());
    }
  }

  std::printf("\n%d test(s) run, %d failed\n", ran, failed_tests);
  return failed_tests == 0 ? 0 : 1;
}

}  // namespace caldera::test

int main(int argc, char** argv) { return caldera::test::run_all(argc, argv); }
