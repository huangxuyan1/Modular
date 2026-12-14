#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct ImFontAtlas;

namespace daw_gui {

// The font files the window's font is drawn from. Each is mapped into memory rather
// than read, so the system reads in only the parts of it a glyph drawn needs. The
// toolkit's atlas reads them for as long as it lives: destroy the toolkit's context
// before these.
class FontFiles {
public:
  // A font file mapped into memory, with its name. Defined in Fonts.cpp, where the
  // faces are looked for in the files.
  class Mapped;

  FontFiles();
  FontFiles(FontFiles&&) noexcept;
  FontFiles& operator=(FontFiles&&) noexcept;
  ~FontFiles();

  // The files' names, in the order the font looks in them for a glyph. Without
  // the interface font, the toolkit's built-in font, which no file holds, comes
  // first.
  std::vector<std::string> names() const;

private:
  friend FontFiles addWindowFont(ImFontAtlas&, const std::filesystem::path&, float);

  std::vector<std::unique_ptr<Mapped>> files_;
};

// Adds the window's one font to the atlas, `size` pixels high, from the font files in
// `folder`: the system's interface font, or without it the toolkit's built-in font;
// and behind it, for the characters it lacks, a Chinese, a Japanese and a Korean font.
// On Windows they are Segoe UI, Microsoft YaHei, Yu Gothic UI and Malgun Gothic;
// Fonts.cpp names those of macOS and of other systems. A font whose file is not in the
// folder is left out. The atlas loads each glyph when it is first drawn.
FontFiles addWindowFont(ImFontAtlas& atlas, const std::filesystem::path& folder,
                        float size);

// The system's fonts folder, or an empty path when Windows does not name one.
// /System/Library/Fonts on macOS and /usr/share/fonts elsewhere.
std::filesystem::path systemFontFolder();

} // namespace daw_gui
