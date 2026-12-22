#pragma once

#include <stdexcept>
#include <string>
#include <vector>

namespace caldera::test {

class TestFailure : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct TestCase {
  std::string name;
  void (*fn)();
};

std::vector<TestCase>& registry();

struct Registrar {
  Registrar(std::string name, void (*fn)());
};

void record_check_failure(const char* file, int line, const char* expression);
void report_failure(const char* file, int line, const char* expression, bool fatal);

int run_all(int argc, char** argv);

}  // namespace caldera::test

#define CALDERA_TEST(name)                                            \
  static void name();                                                 \
  static ::caldera::test::Registrar name##_registrar(#name, &name);    \
  static void name()

#define CHECK(cond)                                                   \
  do {                                                                \
    if (!(cond)) {                                                    \
      ::caldera::test::report_failure(__FILE__, __LINE__, #cond,      \
                                      false);                         \
    }                                                                 \
  } while (false)

#define REQUIRE(cond)                                                 \
  do {                                                                \
    if (!(cond)) {                                                    \
      ::caldera::test::report_failure(__FILE__, __LINE__, #cond,      \
                                      true);                          \
    }                                                                 \
  } while (false)

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define REQUIRE_EQ(a, b) REQUIRE((a) == (b))
