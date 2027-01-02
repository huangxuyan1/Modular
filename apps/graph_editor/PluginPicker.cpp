#include "PluginPicker.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <vector>

#include "PluginHosting.h"
#include "PrimitivePalette.h"

namespace modular::editor {
namespace {

// The scan helper, which the build puts beside the editor.
std::filesystem::path helperBeside() {
  std::wstring path(32768, L'\0');
  const auto size =
      GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  path.resize(size);
  return std::filesystem::path(path).parent_path() / L"plugin_scan.exe";
}

std::wstring lower(std::wstring text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
  return text;
}

// A dialog laid out in memory, in dialog units: no resource file to keep beside it.
class DialogTemplate {
public:
  DialogTemplate(const wchar_t* title, short width, short height) {
    put32(DS_MODALFRAME | DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU);
    put32(0);
    put16(0); // the item count, word kItemCount, kept up to date by item()
    put16(0);
    put16(0);
    put16(static_cast<WORD>(width));
    put16(static_cast<WORD>(height));
    put16(0); // no menu
    put16(0); // the standard dialog class
    text(title);
    put16(9);
    text(L"Segoe UI");
  }
  enum Kind : WORD { kButton = 0x80, kEdit = 0x81, kStatic = 0x82, kListBox = 0x83 };
  void item(Kind kind, DWORD style, short x, short y, short width, short height, int id,
            const wchar_t* title = L"") {
    if (words_.size() % 2) put16(0); // each item starts on a DWORD
    put32(WS_CHILD | WS_VISIBLE | style);
    put32(0);
    for (const short value : {x, y, width, height}) put16(static_cast<WORD>(value));
    put16(static_cast<WORD>(id));
    put16(0xFFFF);
    put16(kind);
    text(title);
    put16(0); // no creation data
    words_[kItemCount] = ++count_;
  }
  const DLGTEMPLATE* get() const {
    return reinterpret_cast<const DLGTEMPLATE*>(words_.data());
  }

private:
  static constexpr std::size_t kItemCount = 4; // after the style and extended style
  void put16(WORD word) { words_.push_back(word); }
  void put32(DWORD value) {
    put16(LOWORD(value));
    put16(HIWORD(value));
  }
  void text(const wchar_t* characters) {
    for (; *characters; ++characters) put16(*characters);
    put16(0);
  }
  std::vector<WORD> words_;
  WORD count_ = 0;
};

// What an open picker shows: the list's plugins by name, those the filter finds, and the
// one chosen.
struct Picker {
  PluginCatalog& catalog;
  std::vector<nodes::PluginListEntry> plugins;
  std::vector<std::size_t> shown; // indices into plugins, in the list box's order
  std::uint64_t generation = 0;
  std::optional<nodes::PluginClass> chosen;
};

std::wstring entryText(const nodes::PluginListEntry& entry) {
  const auto& reference = entry.plugin.reference;
  std::wstring text = widen(reference.name);
  if (!reference.vendor.empty() || !reference.version.empty()) {
    text += L" (" + widen(reference.vendor);
    if (!reference.vendor.empty() && !reference.version.empty()) text += L" ";
    text += widen(reference.version) + L")";
  }
  return text + L", " + widen(kindName(entry.plugin.kind));
}

// Each word typed is in the plugin's name or vendor, case aside.
bool matches(const nodes::PluginListEntry& entry, const std::wstring& filter) {
  const auto& reference = entry.plugin.reference;
  const auto haystack = lower(widen(reference.name) + L" " + widen(reference.vendor));
  std::size_t at = 0;
  const auto words = lower(filter);
  while (at < words.size()) {
    const auto begin = words.find_first_not_of(L' ', at);
    if (begin == std::wstring::npos) break;
    const auto end = std::min(words.find(L' ', begin), words.size());
    if (haystack.find(words.substr(begin, end - begin)) == std::wstring::npos)
      return false;
    at = end;
  }
  return true;
}

// Shows the list's plugins the filter finds, by name, and what the last scan skipped.
void showPlugins(HWND dialog, Picker& picker) {
  picker.generation = picker.catalog.generation();
  picker.plugins.clear();
  if (const auto* list = picker.catalog.list())
    picker.plugins.assign(list->entries().begin(), list->entries().end());
  std::stable_sort(picker.plugins.begin(), picker.plugins.end(),
                   [](const auto& a, const auto& b) {
                     return lower(widen(a.plugin.reference.name)) <
                            lower(widen(b.plugin.reference.name));
                   });
  wchar_t filter[256]{};
  GetDlgItemTextW(dialog, kPickerFilter, filter, 256);
  picker.shown.clear();
  const HWND box = GetDlgItem(dialog, kPickerList);
  SendMessageW(box, LB_RESETCONTENT, 0, 0);
  for (std::size_t i = 0; i < picker.plugins.size(); ++i) {
    if (!matches(picker.plugins[i], filter)) continue;
    picker.shown.push_back(i);
    SendMessageW(box, LB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(entryText(picker.plugins[i]).c_str()));
  }
  if (!picker.shown.empty()) SendMessageW(box, LB_SETCURSEL, 0, 0);
  std::wstring note = picker.catalog.summary();
  if (const auto* list = picker.catalog.list())
    for (const auto& skipped : list->skipped()) note += L"\r\n" + widen(skipped.reason);
  SetDlgItemTextW(dialog, kPickerNote, note.c_str());
  EnableWindow(GetDlgItem(dialog, kPickerRescan),
               picker.catalog.list() != nullptr && !picker.catalog.scanning());
  EnableWindow(GetDlgItem(dialog, IDOK), !picker.shown.empty());
}

void choose(HWND dialog, Picker& picker) {
  const auto index = SendDlgItemMessageW(dialog, kPickerList, LB_GETCURSEL, 0, 0);
  if (index == LB_ERR || static_cast<std::size_t>(index) >= picker.shown.size()) return;
  picker.chosen = picker.plugins[picker.shown[static_cast<std::size_t>(index)]].plugin;
  EndDialog(dialog, IDOK);
}

INT_PTR CALLBACK pickerProc(HWND dialog, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, l);
    showPlugins(dialog, *reinterpret_cast<Picker*>(l));
    // A scan under way, or a rescan asked for here, shows its list when it ends.
    SetTimer(dialog, 1, 100, nullptr);
    return TRUE;
  }
  auto* picker = reinterpret_cast<Picker*>(GetWindowLongPtrW(dialog, DWLP_USER));
  if (!picker) return FALSE; // a message before WM_INITDIALOG
  switch (message) {
  case WM_TIMER:
    picker->catalog.poll();
    if (picker->catalog.generation() != picker->generation) showPlugins(dialog, *picker);
    return TRUE;
  case WM_COMMAND:
    switch (LOWORD(w)) {
    case kPickerFilter:
      if (HIWORD(w) == EN_CHANGE) showPlugins(dialog, *picker);
      return TRUE;
    case kPickerList:
      if (HIWORD(w) == LBN_DBLCLK) choose(dialog, *picker);
      return TRUE;
    case kPickerRescan:
      picker->catalog.rescan();
      showPlugins(dialog, *picker);
      return TRUE;
    case IDOK: choose(dialog, *picker); return TRUE;
    case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
    }
    break;
  case WM_DESTROY: KillTimer(dialog, 1); break;
  }
  return FALSE;
}

} // namespace

PluginCatalog::PluginCatalog() {
  try {
    list_.emplace(nodes::pluginPlaces(), helperBeside());
  } catch (const std::exception& error) {
    trouble_ = error.what();
  }
}

PluginCatalog::~PluginCatalog() {
  if (scan_.valid()) scan_.wait();
}

void PluginCatalog::start(bool everything) {
  if (!list_ || scanning()) return;
  scan_ = std::async(std::launch::async, [copy = *list_, everything]() mutable {
    Scanned scanned;
    try {
      if (everything) copy.rescan();
      else copy.scan();
    } catch (const std::exception& error) {
      // A helper that will not start leaves the list as it was; a file that cannot be
      // written leaves it as scanned. Either is the list now.
      scanned.trouble = error.what();
    }
    scanned.list = std::move(copy);
    return scanned;
  });
  trouble_.clear();
  ++generation_;
}

bool PluginCatalog::scanning() const {
  return scan_.valid() &&
         scan_.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

bool PluginCatalog::poll() {
  if (!scan_.valid() || scanning()) return false;
  auto scanned = scan_.get();
  list_ = std::move(scanned.list);
  trouble_ = std::move(scanned.trouble);
  ++generation_;
  return true;
}

const nodes::PluginList* PluginCatalog::list() const {
  return list_ ? &*list_ : nullptr;
}

std::wstring PluginCatalog::summary() const {
  if (!list_) return L"There is no plugin list: " + widen(trouble_);
  const auto listed = list_->entries().size();
  const auto skipped = list_->skipped().size();
  std::wstring text = std::to_wstring(listed) + (listed == 1 ? L" plugin" : L" plugins") +
                      L" listed";
  if (skipped) text += L", " + std::to_wstring(skipped) + L" skipped";
  text += L".";
  if (scanning()) text += L" Looking for new plugins...";
  if (!trouble_.empty()) text += L" " + widen(trouble_);
  return text;
}

std::optional<nodes::PluginClass> pickPlugin(HWND owner, PluginCatalog& catalog) {
  DialogTemplate layout(kPickerTitle, 280, 206);
  layout.item(DialogTemplate::kStatic, 0, 7, 7, 266, 9, -1, L"Find by name or vendor:");
  layout.item(DialogTemplate::kEdit, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 7, 18, 266,
              13, kPickerFilter);
  layout.item(DialogTemplate::kListBox,
              WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 7,
              36, 266, 104, kPickerList);
  layout.item(DialogTemplate::kEdit, WS_VSCROLL | ES_MULTILINE | ES_READONLY, 7, 144, 266,
              36, kPickerNote);
  layout.item(DialogTemplate::kButton, WS_TABSTOP, 7, 186, 60, 14, kPickerRescan,
              L"Rescan");
  layout.item(DialogTemplate::kButton, WS_TABSTOP | BS_DEFPUSHBUTTON, 159, 186, 55, 14,
              IDOK, L"Place");
  layout.item(DialogTemplate::kButton, WS_TABSTOP, 218, 186, 55, 14, IDCANCEL, L"Cancel");
  Picker picker{catalog};
  const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), layout.get(),
                                              owner, pickerProc,
                                              reinterpret_cast<LPARAM>(&picker));
  if (result == -1) throw std::runtime_error("plugin picker: the window would not open");
  return result == IDOK ? picker.chosen : std::nullopt;
}

} // namespace modular::editor
