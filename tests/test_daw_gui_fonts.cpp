#include "doctest.h"

#include <chrono>
#include <filesystem>
#include <ios>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "Fonts.h"
#include "imgui.h"
#include "imgui_impl_null.h"
#include "imgui_internal.h"

// The window's font, made by the program's own addWindowFont from a fonts folder, on
// Dear ImGui's null backend: which file each character's glyph comes from. The system's
// font files are read where they are, or copied into a folder of the test's own. A test
// whose fonts are not installed says so and passes, as on a Windows without them.
namespace {

namespace fs = std::filesystem;
using Names = std::vector<std::string>;

constexpr float kSize = 16.0f;

// The characters of UTF-8 text, decoded as the toolkit decodes them.
std::vector<ImWchar> charactersOf(const std::string& text) {
  std::vector<ImWchar> found;
  const char* at = text.c_str();
  const char* const end = at + text.size();
  while (at < end) {
    unsigned int c = 0;
    at += ImTextCharFromUtf8(&c, at, end);
    found.push_back(static_cast<ImWchar>(c));
  }
  return found;
}

const std::string kChinese = "钢琴右手晚风小调（钢琴版）练习曲";
const std::string kKana = "ひらがなカタカナ";
const std::string kHangul = "한국어";

// Whether the system's fonts folder holds every one of the files.
bool installed(const Names& files) {
  const fs::path folder = daw_gui::systemFontFolder();
  for (const auto& file : files) {
    std::error_code error;
    if (folder.empty() || !fs::is_regular_file(folder / file, error)) {
      MESSAGE("skipped: no " << file << " in the system's fonts folder");
      return false;
    }
  }
  return true;
}

// A fonts folder of the test's own, removed afterwards.
struct FontFolder {
  fs::path path = fs::temp_directory_path() /
      ("modular-daw-gui-fonts-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  FontFolder() {
    if (!fs::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~FontFolder() {
    std::error_code error;
    fs::remove_all(path, error);
  }
  FontFolder(const FontFolder&) = delete;
  FontFolder& operator=(const FontFolder&) = delete;

  // Puts a copy of the system's font file `file` here, named `as`.
  void copy(const std::string& file, const std::string& as) const {
    fs::copy_file(daw_gui::systemFontFolder() / file, path / as);
  }
  void copy(const std::string& file) const { copy(file, file); }
};

// A toolkit context on the null backend whose one font is the window's, made from
// `folder`, inside a frame as the window draws: a glyph loads when it is asked for.
class Context {
public:
  explicit Context(const fs::path& folder) {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    files_ = daw_gui::addWindowFont(*ImGui::GetIO().Fonts, folder, kSize);
    ImGui_ImplNull_Init();
    ImGui_ImplNull_NewFrame();
    ImGui::NewFrame();
  }
  ~Context() {
    ImGui::Render();
    ImGui_ImplNullRender_RenderDrawData(ImGui::GetDrawData());
    ImGui_ImplNull_Shutdown();
    ImGui::DestroyContext();
  }
  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;

  Names names() const { return files_.names(); }

  // The name of the font file the glyph for `c` comes from, or nothing when the font
  // has none and would draw its fallback.
  std::optional<std::string> source(ImWchar c) const {
    ImFont* font = ImGui::GetIO().Fonts->Fonts[0];
    const ImFontGlyph* glyph = font->GetFontBaked(kSize)->FindGlyphNoFallback(c);
    if (!glyph) return std::nullopt;
    return std::string(font->Sources[glyph->SourceIdx]->Name);
  }

  // Whether every character of the text comes from the file, or, given none, falls back.
  bool from(const std::string& text, const std::optional<std::string>& file) const {
    for (const ImWchar c : charactersOf(text))
      if (source(c) != file) return false;
    return true;
  }

private:
  daw_gui::FontFiles files_;
};

} // namespace

TEST_CASE("the window's font draws Chinese, Japanese and Korean from the system's "
          "fonts") {
  if (!installed({"segoeui.ttf", "msyh.ttc", "YuGothM.ttc", "malgun.ttf"})) return;
  Context context(daw_gui::systemFontFolder());
  CHECK(context.names() == Names{"segoeui.ttf", "msyh.ttc", "YuGothM.ttc", "malgun.ttf"});
  CHECK(ImGui::GetIO().Fonts->Fonts.Size == 1);
  // Latin text is Segoe UI's, as before: every printable ASCII character.
  for (ImWchar c = 0x20; c < 0x7f; ++c)
    CHECK_MESSAGE(context.source(c) == "segoeui.ttf",
                  "U+" << std::hex << static_cast<int>(c));
  // Chinese, full-width brackets included, as Chinese file names write them, is
  // Microsoft YaHei's; kana are Yu Gothic UI's and Hangul Malgun Gothic's. None falls
  // back.
  CHECK(context.from(kChinese, "msyh.ttc"));
  CHECK(context.from(kKana, "YuGothM.ttc"));
  CHECK(context.from(kHangul, "malgun.ttf"));
}

TEST_CASE("a font whose file is missing is left out") {
  if (!installed({"segoeui.ttf"})) return;
  FontFolder folder;

  SUBCASE("no font file: the built-in font alone") {
    Context context(folder.path);
    CHECK(context.names().empty());
    CHECK(ImGui::GetIO().Fonts->Fonts.Size == 1);
    CHECK(context.source('A').has_value());
    CHECK(context.from(kChinese + kKana + kHangul, std::nullopt));
  }
  SUBCASE("Segoe UI alone: Latin text as now, and no fallback") {
    folder.copy("segoeui.ttf");
    Context context(folder.path);
    CHECK(context.names() == Names{"segoeui.ttf"});
    CHECK(context.from("Bass 1:1 daw>", "segoeui.ttf"));
    CHECK(context.from(kChinese + kKana + kHangul, std::nullopt));
  }
}

TEST_CASE("without Segoe UI the fallbacks follow the built-in font") {
  if (!installed({"msyh.ttc", "malgun.ttf"})) return;
  FontFolder folder;
  folder.copy("msyh.ttc");
  folder.copy("malgun.ttf");
  Context context(folder.path);
  CHECK(context.names() == Names{"msyh.ttc", "malgun.ttf"});
  // Latin text is the built-in font's, which no file holds.
  const auto latin = context.source('A');
  REQUIRE(latin.has_value());
  CHECK(*latin != "msyh.ttc");
  CHECK(*latin != "malgun.ttf");
  CHECK(context.from(kChinese, "msyh.ttc"));
  // With no Yu Gothic, Microsoft YaHei draws the kana it has.
  CHECK(context.from(kKana, "msyh.ttc"));
  CHECK(context.from(kHangul, "malgun.ttf"));
}

TEST_CASE("Yu Gothic UI comes from whichever of its files holds it") {
  if (!installed({"segoeui.ttf", "YuGothR.ttc"})) return;
  FontFolder folder;
  folder.copy("segoeui.ttf");
  // A file of one face named as the collection the font looks for first: Yu Gothic UI
  // is its second face, which this file does not hold.
  folder.copy("segoeui.ttf", "YuGothM.ttc");
  folder.copy("YuGothR.ttc");
  Context context(folder.path);
  CHECK(context.names() == Names{"segoeui.ttf", "YuGothR.ttc"});
  CHECK(context.from(kKana, "YuGothR.ttc"));
  CHECK(context.from("A", "segoeui.ttf"));
}
