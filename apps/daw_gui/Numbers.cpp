#include "Numbers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <system_error>

namespace daw_gui {

int decimalsFor(double value, int figures, int most) {
  if (value == 0 || !std::isfinite(value)) return 0;
  const int magnitude = static_cast<int>(std::floor(std::log10(std::abs(value))));
  return std::min(figures - 1 - magnitude, most);
}

std::string decimalText(double value, int decimals) {
  char text[64];
  std::snprintf(text, sizeof text, "%.*f", std::max(decimals, 0), value + 0.0);
  std::string word = text;
  if (word.find('.') != std::string::npos) {
    while (word.back() == '0') word.pop_back();
    if (word.back() == '.') word.pop_back();
  }
  if (word == "-0") word = "0";
  return word;
}

std::string exactText(double value) {
  char text[400];
  const auto result =
      std::to_chars(text, text + sizeof text, value + 0.0, std::chars_format::fixed);
  if (result.ec != std::errc{}) return decimalText(value, 3);
  return std::string(text, result.ptr);
}

std::string projectWord(double value) {
  return decimalText(value, decimalsFor(value, 6, 6));
}

std::string trimmed(const std::string& text) {
  const std::size_t first = text.find_first_not_of(' ');
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

std::string lowerCase(std::string text) {
  for (char& letter : text)
    if (letter >= 'A' && letter <= 'Z') letter += 'a' - 'A';
  return text;
}

std::string withoutUnit(const std::string& typed, const std::string& unit) {
  if (unit.empty() || !lowerCase(typed).ends_with(lowerCase(unit))) return typed;
  const std::string number = trimmed(typed.substr(0, typed.size() - unit.size()));
  return number.empty() ? typed : number;
}

std::optional<double> numberIn(const std::string& word) {
  if (word == "-inf") return -std::numeric_limits<double>::infinity();
  double value = 0;
  const char* end = word.data() + word.size();
  const auto result = std::from_chars(word.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value))
    return std::nullopt;
  return value;
}

} // namespace daw_gui
