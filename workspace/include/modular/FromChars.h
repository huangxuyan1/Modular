#pragma once

#include <charconv>
#include <type_traits>

// std::from_chars, for every text a project or command reads as a number. Apple's
// standard library has no floating-point from_chars for the macOS versions the macOS
// build runs on (docs/macos.md), so there a float or a double is read by
// fromCharsFloating instead, which takes the same text and gives the same value.
namespace modular {

// from_chars for a float or double in the general format, built on the C library's
// correctly rounded strtod in the "C" locale: an optional '-', then digits with an
// optional point and exponent, or inf, infinity, nan or nan(chars), in any case. No
// leading space, '+' or hexadecimal. A value out of range is left unchanged and
// reported as std::errc::result_out_of_range. Built everywhere, so the tests compare it
// with std::from_chars where the library has one.
std::from_chars_result fromCharsFloating(const char* first, const char* last,
                                         double& value);
std::from_chars_result fromCharsFloating(const char* first, const char* last,
                                         float& value);

template <class T>
std::from_chars_result fromChars(const char* first, const char* last, T& value) {
#if defined(__APPLE__) && defined(_LIBCPP_VERSION)
  if constexpr (std::is_floating_point_v<T>) {
    return fromCharsFloating(first, last, value);
  } else {
    return std::from_chars(first, last, value);
  }
#else
  return std::from_chars(first, last, value);
#endif
}

} // namespace modular
