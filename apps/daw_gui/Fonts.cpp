#include "Fonts.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shlobj.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <utility>

#include "imgui.h"

namespace daw_gui {

// A font file mapped into memory to be read, or nothing when it cannot be opened. No
// one may write to it while it is mapped, so its bytes never change under the atlas;
// it may still be renamed. A file another program holds open for writing is not
// opened.
class FontFiles::Mapped {
public:
#ifdef _WIN32
  explicit Mapped(const std::filesystem::path& path) : name_(path.filename().string()) {
    const HANDLE file =
        CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    // The toolkit counts a font's bytes in an int. The view keeps the mapping, and the
    // mapping the file, open once their handles are closed.
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= INT_MAX) {
      if (const HANDLE mapping =
              CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)) {
        bytes_ =
            static_cast<unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
        if (bytes_) size_ = static_cast<int>(size.QuadPart);
        CloseHandle(mapping);
      }
    }
    CloseHandle(file);
  }
  ~Mapped() {
    if (bytes_) UnmapViewOfFile(bytes_);
  }
#else
  // The same with POSIX calls: the mapping keeps the file once it is closed.
  explicit Mapped(const std::filesystem::path& path) : name_(path.filename().string()) {
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return;
    struct stat status {};
    if (fstat(file, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0 &&
        status.st_size <= INT_MAX) {
      void* view = mmap(nullptr, static_cast<std::size_t>(status.st_size), PROT_READ,
                        MAP_PRIVATE, file, 0);
      if (view != MAP_FAILED) {
        bytes_ = static_cast<unsigned char*>(view);
        size_ = static_cast<int>(status.st_size);
      }
    }
    close(file);
  }
  ~Mapped() {
    if (bytes_) munmap(bytes_, static_cast<std::size_t>(size_));
  }
#endif
  Mapped(const Mapped&) = delete;
  Mapped& operator=(const Mapped&) = delete;

  const std::string& name() const { return name_; }
  // The bytes, which may only be read.
  unsigned char* bytes() const { return bytes_; }
  int size() const { return size_; }

  // Whether the file holds a face at the place: a font collection counts its faces in
  // its header, and any other font file is one face.
  bool holds(unsigned place) const {
    if (!bytes_) return false;
    if (size_ < 12 || std::memcmp(bytes_, "ttcf", 4) != 0) return place == 0;
    const std::uint32_t faces = std::uint32_t{bytes_[8]} << 24 |
                                std::uint32_t{bytes_[9]} << 16 |
                                std::uint32_t{bytes_[10]} << 8 | bytes_[11];
    return place < faces;
  }

private:
  std::string name_;
  unsigned char* bytes_ = nullptr;
  int size_ = 0;
};

FontFiles::FontFiles() = default;
FontFiles::FontFiles(FontFiles&&) noexcept = default;
FontFiles& FontFiles::operator=(FontFiles&&) noexcept = default;
FontFiles::~FontFiles() = default;

std::vector<std::string> FontFiles::names() const {
  std::vector<std::string> names;
  for (const auto& file : files_) names.push_back(file->name());
  return names;
}

namespace {

// A face of a font file, by its file's name and its place in the file.
struct Face {
  const char* file;
  unsigned place;
};

#ifdef _WIN32
// The toolkit sizes each face by its ascent and descent, so of a collection's faces
// these are the ones whose characters come out Segoe UI's size: Yu Gothic UI has
// Segoe UI's ascent and descent, and Microsoft YaHei's em comes within a hundredth of
// Segoe UI's. Yu Gothic's own faces would come out a fifth bigger, and Microsoft YaHei
// UI a twentieth. Yu Gothic UI is taken from the first of its files found: Regular,
// Semilight, Light or Semibold.
constexpr Face kInterface[] = {{"segoeui.ttf", 0}};                    // Segoe UI
constexpr Face kChinese[] = {{"msyh.ttc", 0}};                         // Microsoft YaHei
constexpr Face kJapanese[] = {{"YuGothM.ttc", 1}, {"YuGothR.ttc", 1}, // Yu Gothic UI
                               {"YuGothL.ttc", 1}, {"YuGothB.ttc", 2}};
constexpr Face kKorean[] = {{"malgun.ttf", 0}};                        // Malgun Gothic
#elif defined(__APPLE__)
// macOS, in /System/Library/Fonts: San Francisco, the system's interface font, or
// Helvetica; Hiragino Sans GB for Chinese, Hiragino Kaku Gothic for Japanese and
// Apple SD Gothic Neo for Korean.
constexpr Face kInterface[] = {{"SFNS.ttf", 0}, {"Helvetica.ttc", 0}};
constexpr Face kChinese[] = {{"Hiragino Sans GB.ttc", 0}, {"STHeiti Light.ttc", 0}};
constexpr Face kJapanese[] = {{"\xe3\x83\x92\xe3\x83\xa9\xe3\x82\xae\xe3\x83\x8e"
                               "\xe8\xa7\x92\xe3\x82\xb4\xe3\x82\xb7\xe3\x83\x83"
                               "\xe3\x82\xaf W3.ttc", 0}}; // ヒラギノ角ゴシック W3.ttc
constexpr Face kKorean[] = {{"AppleSDGothicNeo.ttc", 0}};
#else
// Elsewhere, in /usr/share/fonts as Debian and its kin lay it out: DejaVu Sans, and
// Noto Sans CJK's faces for Chinese, Japanese and Korean.
constexpr Face kInterface[] = {{"truetype/dejavu/DejaVuSans.ttf", 0}};
constexpr Face kChinese[] = {{"opentype/noto/NotoSansCJK-Regular.ttc", 2},
                             {"truetype/wqy/wqy-microhei.ttc", 0}};
constexpr Face kJapanese[] = {{"opentype/noto/NotoSansCJK-Regular.ttc", 0}};
constexpr Face kKorean[] = {{"opentype/noto/NotoSansCJK-Regular.ttc", 1}};
#endif

// Kana, which Microsoft YaHei has as well, are drawn in Yu Gothic UI where it is
// found: hiragana, katakana, katakana's phonetic extensions and half-width katakana.
constexpr ImWchar kKana[] = {0x3040, 0x30FF, 0x31F0, 0x31FF, 0xFF65, 0xFF9F, 0};

// A face found in the fonts folder, its file mapped; or none.
struct Found {
  const Face* face = nullptr;
  std::unique_ptr<FontFiles::Mapped> file;
  explicit operator bool() const { return face != nullptr; }
};

// The first of the faces whose file is in the folder and holds it.
Found findFace(const std::filesystem::path& folder, std::span<const Face> faces) {
  if (folder.empty()) return {};
  for (const Face& face : faces) {
    auto file = std::make_unique<FontFiles::Mapped>(folder / face.file);
    if (file->holds(face.place)) return {&face, std::move(file)};
  }
  return {};
}

// Adds the face found to the atlas, read where its file is mapped: as the font, `size`
// pixels high, or merged into the font before it at that font's size, without the
// characters `excluded` names. A face the atlas refuses, which a debug build's
// assertion stops first, is no longer found. Returns whether the atlas took it.
bool addFace(ImFontAtlas& atlas, Found& found, float size, bool merged,
         const ImWchar* excluded = nullptr) {
  if (!found) return false;
  ImFontConfig config;
  config.FontData = found.file->bytes();
  config.FontDataSize = found.file->size();
  config.FontDataOwnedByAtlas = false;
  config.FontNo = found.face->place;
  config.MergeMode = merged;
  config.SizePixels = merged ? 0.0f : size;
  config.GlyphExcludeRanges = excluded;
  std::snprintf(config.Name, sizeof config.Name, "%s", found.file->name().c_str());
  if (atlas.AddFont(&config)) return true;
  found = {};
  return false;
}

} // namespace

FontFiles addWindowFont(ImFontAtlas& atlas, const std::filesystem::path& folder,
                        float size) {
  Found interface = findFace(folder, kInterface);
  Found chinese = findFace(folder, kChinese);
  Found japanese = findFace(folder, kJapanese);
  Found korean = findFace(folder, kKorean);
  if (!addFace(atlas, interface, size, false)) atlas.AddFontDefault();
  addFace(atlas, chinese, size, true, japanese ? kKana : nullptr);
  addFace(atlas, japanese, size, true);
  addFace(atlas, korean, size, true);

  FontFiles files;
  for (Found* found : {&interface, &chinese, &japanese, &korean})
    if (*found) files.files_.push_back(std::move(found->file));
  return files;
}

std::filesystem::path systemFontFolder() {
#ifdef _WIN32
  PWSTR folder = nullptr;
  std::filesystem::path found;
  if (SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &folder) == S_OK) found = folder;
  CoTaskMemFree(folder);
  return found;
#elif defined(__APPLE__)
  return "/System/Library/Fonts";
#else
  return "/usr/share/fonts";
#endif
}

} // namespace daw_gui
