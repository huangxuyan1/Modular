#pragma once

#include <optional>
#include <string>

// Numbers as the window's sliders and faders write and read them, as plain C++ with
// no toolkit type: the words a value is shown and sent as, and the value in a word
// that was typed.
namespace daw_gui {

// The decimals that give a value `figures` significant figures, `most` at the
// most. A negative count rounds to tens, hundreds and so on.
int decimalsFor(double value, int figures, int most);
// A value with `decimals` decimals, without trailing zeros and never "-0".
std::string decimalText(double value, int decimals);
// A value in its shortest exact form, written out in full: "0.015625".
std::string exactText(double value);
// A value the project holds, as it is read wherever a drag's steps do not round
// it: to six significant figures, as many as a float always keeps, and no finer
// than a millionth, a whole number in full: "8192", "-6.04", "0.015625".
std::string projectWord(double value);

// The text without the spaces around it.
std::string trimmed(const std::string& text);
// The text with its letters A to Z in lower case.
std::string lowerCase(std::string text);
// What was typed without `unit` at its end, in letters of either case, nor the spaces
// before it: "-6" for "-6 dB" or "-6db". Without the unit, with no unit to drop, or
// with nothing but the unit, it is as typed.
std::string withoutUnit(const std::string& typed, const std::string& unit);
// The number a word is, when the whole word is one. "-inf", a volume's silence, is
// one; no other infinity is.
std::optional<double> numberIn(const std::string& word);

} // namespace daw_gui
