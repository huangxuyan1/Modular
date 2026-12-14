#include "modular/FromChars.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>

#if defined(_WIN32)
#include <locale.h>
#elif defined(__APPLE__)
#include <xlocale.h>
#else
#include <locale.h>
#endif

namespace modular {
namespace {

bool digit(char c) { return c >= '0' && c <= '9'; }

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// Whether [at, last) begins with `word`, in any case.
bool startsWith(const char* at, const char* last, const char* word) {
  for (; *word; ++word, ++at)
    if (at == last || lower(*at) != *word) return false;
  return true;
}

// The end of the longest number from_chars would read at `first`, or `first` itself
// when none begins there.
const char* numberEnd(const char* first, const char* last) {
  const char* at = first;
  if (at != last && *at == '-') ++at;
  if (startsWith(at, last, "infinity")) return at + 8;
  if (startsWith(at, last, "inf")) return at + 3;
  if (startsWith(at, last, "nan")) {
    at += 3;
    // nan(chars): letters, digits and underscores, closed by ')'; otherwise only nan.
    if (at != last && *at == '(') {
      const char* inside = at + 1;
      while (inside != last && (digit(*inside) || *inside == '_' ||
                                (lower(*inside) >= 'a' && lower(*inside) <= 'z')))
        ++inside;
      if (inside != last && *inside == ')') return inside + 1;
    }
    return at;
  }
  bool digits = false;
  while (at != last && digit(*at)) ++at, digits = true;
  if (at != last && *at == '.') {
    ++at;
    while (at != last && digit(*at)) ++at, digits = true;
  }
  if (!digits) return first;
  // An exponent counts only with a digit in it.
  if (at != last && (*at == 'e' || *at == 'E')) {
    const char* exponent = at + 1;
    if (exponent != last && (*exponent == '+' || *exponent == '-')) ++exponent;
    if (exponent != last && digit(*exponent)) {
      while (exponent != last && digit(*exponent)) ++exponent;
      at = exponent;
    }
  }
  return at;
}

#if defined(_WIN32)
using CLocale = _locale_t;
CLocale makeCLocale() { return _create_locale(LC_NUMERIC, "C"); }
double toDouble(const char* text, char** end, CLocale c) {
  return _strtod_l(text, end, c);
}
float toFloat(const char* text, char** end, CLocale c) {
  return _strtof_l(text, end, c);
}
#else
using CLocale = locale_t;
CLocale makeCLocale() { return newlocale(LC_NUMERIC_MASK, "C", CLocale{}); }
double toDouble(const char* text, char** end, CLocale c) {
  return strtod_l(text, end, c);
}
float toFloat(const char* text, char** end, CLocale c) {
  return strtof_l(text, end, c);
}
#endif

// The "C" locale, made once, so a locale the program sets never changes the point.
CLocale cLocale() {
  static const CLocale locale = makeCLocale();
  return locale;
}

template <class T, class Convert>
std::from_chars_result read(const char* first, const char* last, T& value,
                            Convert convert) {
  const char* const end = numberEnd(first, last);
  if (end == first) return {first, std::errc::invalid_argument};
  const std::string text(first, end);
  char* parsed = nullptr;
  errno = 0;
  const T result = convert(text.c_str(), &parsed, cLocale());
  if (parsed != text.c_str() + text.size()) return {first, std::errc::invalid_argument};
  // Too big becomes infinity and too small zero, both left out as from_chars leaves
  // them; a result between zero and the smallest normal number is kept.
  if (errno == ERANGE && (std::isinf(result) || result == 0))
    return {end, std::errc::result_out_of_range};
  value = result;
  return {end, std::errc{}};
}

} // namespace

std::from_chars_result fromCharsFloating(const char* first, const char* last,
                                         double& value) {
  return read(first, last, value, toDouble);
}

std::from_chars_result fromCharsFloating(const char* first, const char* last,
                                         float& value) {
  return read(first, last, value, toFloat);
}

} // namespace modular
