#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "modular/FromChars.h"

// The floating-point reader macOS uses in place of std::from_chars (FromChars.h), checked
// against std::from_chars wherever the standard library has one, and against known
// values everywhere.
namespace {

template <class T> struct Read {
  std::from_chars_result result;
  T value;
};

template <class T> Read<T> fallback(const std::string& text, T start) {
  T value = start;
  const auto result =
      modular::fromCharsFloating(text.data(), text.data() + text.size(), value);
  return {result, value};
}

template <class T> bool sameBits(T a, T b) {
  if (std::isnan(a) && std::isnan(b)) return std::signbit(a) == std::signbit(b);
  return std::memcmp(&a, &b, sizeof a) == 0;
}

#if !(defined(__APPLE__) && defined(_LIBCPP_VERSION))
template <class T> void matchesStandard(const std::string& text) {
  CAPTURE(text);
  const T start = static_cast<T>(-12.5);
  T expected = start;
  const auto standard = std::from_chars(text.data(), text.data() + text.size(), expected);
  const auto read = fallback(text, start);
  CHECK(read.result.ec == standard.ec);
  CHECK(read.result.ptr - text.data() == standard.ptr - text.data());
  CHECK(sameBits(read.value, expected));
}
#endif

const std::vector<std::string> kTexts = {
    "0", "-0", "1", "120", "120.5", "0.1", ".5", "5.", "-.25", "1e3", "1E-3",
    "2.5e+2", "1e", "1e+", "1e-x", "3.0e400", "-3.0e400", "1e-400", "4.9e-324",
    "2.2250738585072014e-308", "1.7976931348623157e308", "inf", "-INF", "Infinity",
    "infin", "nan", "NaN(abc_1)", "nan(", "nan()x", "", "-", ".", "+1", " 1", "0x10",
    "1,5", "12abc", "007", "9999999999999999999999", "0.30000000000000004",
    "123456789012345678901234567890e-10", "1.5 2"};

} // namespace

TEST_CASE("the floating-point reader takes what from_chars takes, to the same bits") {
  SUBCASE("known values") {
    CHECK(fallback<double>("120.5", 0).value == 120.5);
    CHECK(fallback<double>("-0.25e1", 0).value == -2.5);
    CHECK(fallback<float>("0.1", 0).value == 0.1f);
    const auto partial = fallback<double>("1e+x", 0);
    CHECK(partial.result.ec == std::errc{});
    CHECK(partial.value == 1.0);
    CHECK(fallback<double>("+1", 7).result.ec == std::errc::invalid_argument);
    CHECK(fallback<double>("+1", 7).value == 7);
    const auto huge = fallback<double>("1e999", 7);
    CHECK(huge.result.ec == std::errc::result_out_of_range);
    CHECK(huge.value == 7);
    CHECK(std::isinf(fallback<double>("-inf", 0).value));
    CHECK(std::isnan(fallback<double>("nan", 0).value));
  }
#if !(defined(__APPLE__) && defined(_LIBCPP_VERSION))
  SUBCASE("texts compared with std::from_chars") {
    for (const auto& text : kTexts) {
      matchesStandard<double>(text);
      matchesStandard<float>(text);
    }
  }
  SUBCASE("random doubles and floats, written shortest and at max_digits10") {
    std::mt19937_64 random(20261214);
    for (int i = 0; i < 20000; ++i) {
      std::uint64_t bits = random();
      double value = 0;
      std::memcpy(&value, &bits, sizeof value);
      if (!std::isfinite(value)) continue;
      char text[64];
      auto written = std::to_chars(text, text + sizeof text, value);
      matchesStandard<double>(std::string(text, written.ptr));
      written = std::to_chars(text, text + sizeof text, value,
                              std::chars_format::scientific,
                              std::numeric_limits<double>::max_digits10);
      matchesStandard<double>(std::string(text, written.ptr));
      const auto single = static_cast<float>(value);
      if (!std::isfinite(single)) continue;
      written = std::to_chars(text, text + sizeof text, single);
      matchesStandard<float>(std::string(text, written.ptr));
    }
  }
#endif
}
