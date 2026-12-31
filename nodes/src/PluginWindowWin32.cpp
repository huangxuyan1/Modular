#include "modular/nodes/PluginWindow.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// The plugin windows in plain Win32 (PluginWindow.h): one top-level window per plugin
// and kind, holding either the plugin's own view or a GenericWindow, whose list draws
// its rows itself, only those in view, so a plugin with 1,800 params costs no more
// windows than one with two.

extern "C" IMAGE_DOS_HEADER __ImageBase; // the module this code is linked into

namespace modular::nodes {

namespace {

using Kind = PluginWindow::Kind;

constexpr wchar_t kFrameClass[] = L"ModularPluginWindow";
constexpr wchar_t kListClass[] = L"ModularPluginParams";
constexpr UINT_PTR kRefreshTimer = 1;
constexpr UINT kRefreshMilliseconds = 100;
constexpr int kWheelRows = 3;
constexpr int kOpenRows = 16; // how many rows a generic window opens tall enough for

HINSTANCE module() { return reinterpret_cast<HINSTANCE>(&__ImageBase); }

// IDC_ARROW, spelled for the wide functions whether or not UNICODE is defined.
const auto kArrow = MAKEINTRESOURCEW(32512);

std::wstring wide(std::string_view text) {
  if (text.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                       static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                      size);
  return out;
}

// Lower case in no language's rules, so a filter matches the same everywhere.
std::wstring folded(std::wstring text) {
  if (text.empty()) return text;
  std::wstring out(text.size(), L'\0');
  const int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, text.c_str(),
                                 static_cast<int>(text.size()), out.data(),
                                 static_cast<int>(out.size()), nullptr, nullptr, 0);
  return size > 0 ? out : text;
}

std::vector<std::wstring> words(const std::wstring& text) {
  std::vector<std::wstring> found;
  std::wstring word;
  for (const wchar_t c : text) {
    if (std::iswspace(c)) {
      if (!word.empty()) found.push_back(std::move(word));
      word.clear();
    } else {
      word += c;
    }
  }
  if (!word.empty()) found.push_back(std::move(word));
  return found;
}

// The kinds of window each node has open: one of each per plugin.
std::mutex openMutex;
std::set<std::pair<const PluginNode*, Kind>>& openWindows() {
  static std::set<std::pair<const PluginNode*, Kind>> open;
  return open;
}

// The window rectangle a frame needs for a client area of this size.
RECT frameAround(HWND frame, int width, int height, UINT dpi) {
  RECT outer{0, 0, width, height};
  const auto style = static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_STYLE));
  const auto extended = static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_EXSTYLE));
  AdjustWindowRectExForDpi(&outer, style, FALSE, extended, dpi);
  return outer;
}

// Each window's messages reach the object CreateWindowExW was handed. Nothing may
// unwind through Windows' own frames: a throw, the plugin's or an edit handler's, ends
// the gesture under way, and the message counts as handled.
template <class Owner, LRESULT (Owner::*Handle)(HWND, UINT, WPARAM, LPARAM)>
LRESULT CALLBACK dispatch(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NCCREATE) {
    const auto* made = reinterpret_cast<const CREATESTRUCTW*>(l);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(made->lpCreateParams));
  }
  auto* owner = reinterpret_cast<Owner*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (message == WM_NCDESTROY) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
  if (!owner) return DefWindowProcW(hwnd, message, w, l);
  try {
    return (owner->*Handle)(hwnd, message, w, l);
  } catch (...) {
    owner->failed();
    return 0;
  }
}

void registerClasses(WNDPROC frameMessage, WNDPROC listMessage) {
  static std::once_flag once;
  std::call_once(once, [&] {
    WNDCLASSW frame{};
    frame.lpfnWndProc = frameMessage;
    frame.hInstance = module();
    frame.hCursor = LoadCursorW(nullptr, kArrow);
    frame.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    frame.lpszClassName = kFrameClass;
    WNDCLASSW list{};
    list.style = CS_HREDRAW | CS_VREDRAW;
    list.lpfnWndProc = listMessage;
    list.hInstance = module();
    list.hCursor = LoadCursorW(nullptr, kArrow);
    list.lpszClassName = kListClass;
    if (!RegisterClassW(&frame) || !RegisterClassW(&list))
      throw std::runtime_error("plugin window: cannot register its window classes");
  });
}

// A window's paint, drawn into a bitmap the size of its client area and copied in at
// the end, its handles released however the drawing ends.
class BufferedPaint {
public:
  explicit BufferedPaint(HWND window) : window_(window) {
    target_ = BeginPaint(window_, &paint_);
    GetClientRect(window_, &client_);
    dc_ = CreateCompatibleDC(target_);
    bitmap_ = CreateCompatibleBitmap(target_, std::max<LONG>(client_.right, 1),
                                     std::max<LONG>(client_.bottom, 1));
    oldBitmap_ = SelectObject(dc_, bitmap_);
    oldFont_ = GetCurrentObject(dc_, OBJ_FONT);
  }
  ~BufferedPaint() {
    BitBlt(target_, 0, 0, client_.right, client_.bottom, dc_, 0, 0, SRCCOPY);
    SelectObject(dc_, oldFont_);
    SelectObject(dc_, oldBitmap_);
    DeleteObject(bitmap_);
    DeleteDC(dc_);
    EndPaint(window_, &paint_);
  }
  BufferedPaint(const BufferedPaint&) = delete;
  BufferedPaint& operator=(const BufferedPaint&) = delete;

  HDC dc() const { return dc_; }
  const RECT& client() const { return client_; }

private:
  HWND window_;
  PAINTSTRUCT paint_{};
  HDC target_ = nullptr, dc_ = nullptr;
  RECT client_{};
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr, oldFont_ = nullptr;
};

// The generic window's controls inside a frame: the notice, the filter box and the
// list of sliders. It outlives its controls, which go with the frame, so an edit
// handler that closes the window early leaves nothing dangling.
class GenericWindow {
public:
  GenericWindow(PluginNode& node, HWND frame, std::string notice, UINT dpi)
      : node_(node), frame_(frame), notice_(std::move(notice)), dpi_(dpi) {
    if (!notice_.empty())
      noticeLabel_ = child(0, L"STATIC", wide(notice_), SS_LEFT | SS_NOPREFIX, 0);
    filterLabel_ =
        child(0, L"STATIC", L"Filter", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 0);
    filterBox_ = child(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL,
                       PluginWindow::kFilterBox);
    list_ = CreateWindowExW(0, kListClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0,
                            0, 0, frame_,
                            reinterpret_cast<HMENU>(INT_PTR{PluginWindow::kParamList}),
                            module(), this);
    if (!filterLabel_ || !filterBox_ || !list_) {
      for (HWND made : {noticeLabel_, filterLabel_, filterBox_, list_})
        if (made) DestroyWindow(made); // before this object goes, which the list names
      throw std::runtime_error("plugin window: cannot create its controls");
    }
    makeFont();
    readParams();
  }
  ~GenericWindow() {
    if (font_) DeleteObject(font_);
  }
  GenericWindow(const GenericWindow&) = delete;
  GenericWindow& operator=(const GenericWindow&) = delete;

  static LRESULT CALLBACK listMessage(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    return dispatch<GenericWindow, &GenericWindow::listEvent>(hwnd, message, w, l);
  }

  // The frame's client size it opens at: wide enough to read, tall enough for a few
  // rows and at most kOpenRows.
  SIZE openingSize() const {
    const int width = scaled(480);
    const int rows = std::clamp(static_cast<int>(listed_.size()), 4, kOpenRows);
    return {width, headerHeight(width) + rows * rowHeight()};
  }
  SIZE leastSize() const {
    const int width = scaled(260);
    return {width, headerHeight(width) + 2 * rowHeight()};
  }

  // Lays the controls out in the frame's client area.
  void layout() {
    if (!list_) return;
    RECT client{};
    GetClientRect(frame_, &client);
    const int margin = scaled(8);
    const int width = client.right;
    int top = margin;
    if (noticeLabel_) {
      const int height = noticeHeight(width);
      MoveWindow(noticeLabel_, margin, top, std::max(width - 2 * margin, 0), height,
                 TRUE);
      top += height + margin;
    }
    const int labelWidth = scaled(44);
    MoveWindow(filterLabel_, margin, top, labelWidth, boxHeight(), TRUE);
    MoveWindow(filterBox_, margin + labelWidth, top,
               std::max(width - 2 * margin - labelWidth, 0), boxHeight(), TRUE);
    top += boxHeight() + margin;
    MoveWindow(list_, 0, top, width, std::max(static_cast<int>(client.bottom) - top, 0),
               TRUE);
    updateScroll();
  }

  void dpiChanged(UINT dpi) {
    dpi_ = dpi;
    makeFont();
  }

  void focus() {
    if (filterBox_) SetFocus(filterBox_);
  }

  void filterChanged() { applyFilter(); }

  LRESULT wheel(WPARAM w, LPARAM l) {
    return list_ ? SendMessageW(list_, WM_MOUSEWHEEL, w, l) : 0;
  }

  // The frame's timer: the params afresh, as after a restart, and the list drawn again
  // when a value it shows was changed elsewhere (a command, the plugin, a state).
  void refresh() {
    if (!list_) return;
    readParams();
    for (const auto& [id, value] : painted_)
      if (node_.paramValue(id).value_or(0) != value) {
        InvalidateRect(list_, nullptr, FALSE);
        return;
      }
  }

  // The frame is going: the drag under way ends, and the controls are forgotten.
  void close() {
    failed();
    noticeLabel_ = filterLabel_ = filterBox_ = list_ = nullptr;
    listed_.clear();
    painted_.clear();
  }

  // After a throw in the list's messages: the gesture under way ends.
  void failed() noexcept {
    try {
      endDrag();
    } catch (...) {
      // An edit's handler refused the end too: the drag is over all the same.
    }
  }

  std::vector<PluginWindow::Row> rows() const {
    std::vector<PluginWindow::Row> shown;
    for (const auto index : listed_) {
      const auto& param = params_[index];
      const double value = node_.paramValue(param.id).value_or(0);
      shown.push_back({param.id, param.name, value, node_.paramText(param.id, value)});
    }
    return shown;
  }

  std::optional<PluginWindow::Area> sliderArea(PluginParamId id) const {
    const auto row = rowOf(id);
    if (!row || !list_) return std::nullopt;
    const auto area = slider(*row);
    if (area.top < 0 || area.bottom > listHeight()) return std::nullopt;
    return area;
  }

  LRESULT listEvent(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    const int x = static_cast<short>(LOWORD(l)), y = static_cast<short>(HIWORD(l));
    switch (message) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: updateScroll(); return 0;
    case WM_VSCROLL: scrollBar(LOWORD(w)); return 0;
    case WM_MOUSEWHEEL:
      if (!dragging_) wheelBy(GET_WHEEL_DELTA_WPARAM(w));
      return 0;
    case WM_KEYDOWN:
      switch (w) {
      case VK_UP: scrollBar(SB_LINEUP); return 0;
      case VK_DOWN: scrollBar(SB_LINEDOWN); return 0;
      case VK_PRIOR: scrollBar(SB_PAGEUP); return 0;
      case VK_NEXT: scrollBar(SB_PAGEDOWN); return 0;
      case VK_HOME: scrollBar(SB_TOP); return 0;
      case VK_END: scrollBar(SB_BOTTOM); return 0;
      }
      break;
    case WM_LBUTTONDOWN: press(x, y); return 0;
    case WM_MOUSEMOVE: drag(x); return 0;
    case WM_LBUTTONUP:
      drag(x);
      endDrag();
      return 0;
    case WM_CAPTURECHANGED: endDrag(); return 0;
    }
    return DefWindowProcW(hwnd, message, w, l);
  }

private:
  HWND child(DWORD extended, const wchar_t* type, const std::wstring& text, DWORD style,
             int id) const {
    return CreateWindowExW(extended, type, text.c_str(), WS_CHILD | WS_VISIBLE | style,
                           0, 0, 0, 0, frame_, reinterpret_cast<HMENU>(INT_PTR{id}),
                           module(), nullptr);
  }

  int scaled(int pixels) const { return MulDiv(pixels, static_cast<int>(dpi_), 96); }
  int rowHeight() const { return lineHeight_ + scaled(12); }
  int boxHeight() const { return lineHeight_ + scaled(8); }

  // The height of what lies above the list in a frame this wide: the notice and the
  // filter box, each with its margin.
  int headerHeight(int width) const {
    const int margin = scaled(8);
    const int notice = noticeLabel_ ? noticeHeight(width) + margin : 0;
    return margin + notice + boxHeight() + margin;
  }

  // The notice's height wrapped to a frame this wide.
  int noticeHeight(int width) const {
    RECT text{0, 0, std::max(width - 2 * scaled(8), scaled(100)), 0};
    HDC dc = GetDC(frame_);
    const auto before =
        SelectObject(dc, font_ ? font_ : GetStockObject(DEFAULT_GUI_FONT));
    const auto shown = wide(notice_);
    DrawTextW(dc, shown.c_str(), static_cast<int>(shown.size()), &text,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, before);
    ReleaseDC(frame_, dc);
    return text.bottom;
  }

  // Windows' message font at the frame's scale, given to every control.
  void makeFont() {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof metrics;
    HFONT made = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0,
                                   dpi_))
      made = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!made) return;
    HDC dc = GetDC(frame_);
    const auto before = SelectObject(dc, made);
    TEXTMETRICW text{};
    GetTextMetricsW(dc, &text);
    SelectObject(dc, before);
    ReleaseDC(frame_, dc);
    lineHeight_ = text.tmHeight;
    for (HWND control : {noticeLabel_, filterLabel_, filterBox_, list_})
      if (control)
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(made), TRUE);
    if (font_) DeleteObject(font_); // only once no control holds it
    font_ = made;
  }

  // Takes the plugin's params afresh, keeping the filter, when their ids or names
  // changed.
  void readParams() {
    auto now = node_.params();
    const auto same = [](const PluginParam& a, const PluginParam& b) {
      return a.id == b.id && a.name == b.name;
    };
    if (paramsRead_ && std::equal(now.begin(), now.end(), params_.begin(), params_.end(),
                                  same))
      return;
    paramsRead_ = true;
    params_ = std::move(now);
    names_.clear();
    for (const auto& param : params_) names_.push_back(folded(wide(param.name)));
    applyFilter();
  }

  void applyFilter() {
    std::wstring typed;
    if (filterBox_) {
      typed.resize(static_cast<std::size_t>(GetWindowTextLengthW(filterBox_)) + 1);
      typed.resize(static_cast<std::size_t>(
          GetWindowTextW(filterBox_, typed.data(), static_cast<int>(typed.size()))));
    }
    const auto wanted = words(folded(typed));
    listed_.clear();
    for (std::size_t i = 0; i < params_.size(); ++i)
      if (std::all_of(wanted.begin(), wanted.end(), [&](const std::wstring& word) {
            return names_[i].find(word) != std::wstring::npos;
          }))
        listed_.push_back(i);
    scroll_ = 0;
    updateScroll();
    if (list_) InvalidateRect(list_, nullptr, FALSE);
  }

  int listHeight() const {
    RECT client{};
    if (list_) GetClientRect(list_, &client);
    return client.bottom;
  }

  void updateScroll() {
    if (!list_) return;
    const int total = static_cast<int>(listed_.size()) * rowHeight();
    const int page = listHeight();
    scroll_ = std::clamp(scroll_, 0, std::max(total - page, 0));
    SCROLLINFO info{sizeof info, SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL};
    info.nMax = std::max(total - 1, 0);
    info.nPage = static_cast<UINT>(std::max(page, 0));
    info.nPos = scroll_;
    SetScrollInfo(list_, SB_VERT, &info, TRUE);
  }

  void scrollTo(int pixel) {
    const int before = scroll_;
    scroll_ = pixel;
    updateScroll();
    if (scroll_ != before) InvalidateRect(list_, nullptr, FALSE);
  }

  void scrollBar(int request) {
    const int page = listHeight();
    switch (request) {
    case SB_LINEUP: scrollTo(scroll_ - rowHeight()); break;
    case SB_LINEDOWN: scrollTo(scroll_ + rowHeight()); break;
    case SB_PAGEUP: scrollTo(scroll_ - page); break;
    case SB_PAGEDOWN: scrollTo(scroll_ + page); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
      SCROLLINFO info{sizeof info, SIF_TRACKPOS};
      GetScrollInfo(list_, SB_VERT, &info);
      scrollTo(info.nTrackPos);
      break;
    }
    case SB_TOP: scrollTo(0); break;
    case SB_BOTTOM: scrollTo(std::numeric_limits<int>::max() / 2); break;
    }
  }

  void wheelBy(int delta) {
    wheel_ += delta;
    const int notches = wheel_ / WHEEL_DELTA;
    wheel_ -= notches * WHEEL_DELTA;
    if (notches != 0) scrollTo(scroll_ - notches * kWheelRows * rowHeight());
  }

  // Where a listed row's slider lies, in the list's client coordinates, in view or not.
  PluginWindow::Area slider(std::size_t row) const {
    RECT client{};
    GetClientRect(list_, &client);
    const int margin = scaled(8);
    const int width = client.right;
    const int top = static_cast<int>(row) * rowHeight() - scroll_;
    PluginWindow::Area area;
    area.left = margin + width * 34 / 100 + margin;
    area.right = std::max(width - margin - width * 22 / 100 - margin, area.left + 2);
    area.top = top + scaled(4);
    area.bottom = top + rowHeight() - scaled(4);
    return area;
  }

  std::optional<std::size_t> rowOf(PluginParamId id) const {
    const auto at = std::find_if(listed_.begin(), listed_.end(),
                                 [&](std::size_t i) { return params_[i].id == id; });
    if (at == listed_.end()) return std::nullopt;
    return static_cast<std::size_t>(at - listed_.begin());
  }

  std::optional<std::size_t> rowAt(int x, int y) const {
    if (y < 0) return std::nullopt;
    const auto row = static_cast<std::size_t>((y + scroll_) / rowHeight());
    if (row >= listed_.size()) return std::nullopt;
    const auto area = slider(row);
    if (x < area.left || x >= area.right || y < area.top || y >= area.bottom)
      return std::nullopt;
    return row;
  }

  static double valueAt(const PluginWindow::Area& area, int x) {
    const int span = area.right - 1 - area.left;
    if (span <= 0) return 0;
    return std::clamp(static_cast<double>(x - area.left) / span, 0.0, 1.0);
  }

  // A press on a slider begins its param's edit and moves it there; each move while
  // pressed moves it again when that changes it; the release ends it. An edit's
  // handler may close the window between these, so each step looks again.
  void press(int x, int y) {
    SetFocus(list_);
    const auto row = rowAt(x, y);
    if (!row || dragging_) return;
    const PluginParamId id = params_[listed_[*row]].id;
    node_.edit({PluginEdit::Kind::kBegin, id, 0});
    if (!list_) { // closed by the handler: the begin still gets its end
      node_.edit({PluginEdit::Kind::kEnd, id, 0});
      return;
    }
    dragging_ = id;
    dragValue_ = std::numeric_limits<double>::quiet_NaN();
    SetCapture(list_);
    drag(x);
  }

  void drag(int x) {
    if (!dragging_ || !list_) return;
    const auto row = rowOf(*dragging_);
    if (!row) return endDrag();
    const double value = valueAt(slider(*row), x);
    if (value == dragValue_) return;
    dragValue_ = value;
    node_.edit({PluginEdit::Kind::kValue, *dragging_, value});
    if (list_) InvalidateRect(list_, nullptr, FALSE);
  }

  void endDrag() {
    if (!dragging_) return;
    const PluginParamId id = *dragging_;
    dragging_.reset(); // first: releasing the capture comes back here
    if (list_ && GetCapture() == list_) ReleaseCapture();
    node_.edit({PluginEdit::Kind::kEnd, id, 0});
  }

  void paint() {
    const BufferedPaint painting(list_);
    HDC dc = painting.dc();
    const RECT& client = painting.client();
    SelectObject(dc, font_ ? font_ : GetStockObject(DEFAULT_GUI_FONT));
    FillRect(dc, &client, GetSysColorBrush(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    painted_.clear();

    if (listed_.empty()) {
      RECT text = client;
      SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
      DrawTextW(dc, params_.empty() ? L"No params" : L"No param's name holds that", -1,
                &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
      return;
    }
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    const int margin = scaled(8);
    for (auto row = static_cast<std::size_t>(scroll_ / rowHeight()); row < listed_.size();
         ++row) {
      const int top = static_cast<int>(row) * rowHeight() - scroll_;
      if (top >= client.bottom) break;
      const auto& param = params_[listed_[row]];
      const double value = node_.paramValue(param.id).value_or(0);
      painted_.emplace_back(param.id, value);
      const auto area = slider(row);

      RECT name{margin, top, area.left - margin, top + rowHeight()};
      const auto label = wide(param.name);
      DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &name,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

      const int middle = (area.top + area.bottom) / 2;
      const RECT track{area.left, middle - scaled(3), area.right, middle + scaled(3)};
      FillRect(dc, &track, GetSysColorBrush(COLOR_BTNFACE));
      RECT filled = track;
      filled.right = area.left + static_cast<LONG>(std::lround(
                                     (area.right - 1 - area.left) * value));
      FillRect(dc, &filled, GetSysColorBrush(COLOR_HIGHLIGHT));
      FrameRect(dc, &track, GetSysColorBrush(COLOR_BTNSHADOW));
      const RECT thumb{filled.right - scaled(2), area.top + scaled(2),
                       filled.right + scaled(2), area.bottom - scaled(2)};
      FillRect(dc, &thumb, GetSysColorBrush(dragging_ == param.id ? COLOR_HIGHLIGHT
                                                                  : COLOR_BTNTEXT));

      RECT text{area.right + margin, top, client.right - margin, top + rowHeight()};
      const auto shown = wide(node_.paramText(param.id, value));
      DrawTextW(dc, shown.c_str(), static_cast<int>(shown.size()), &text,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
  }

  PluginNode& node_;
  HWND frame_;
  std::string notice_;
  UINT dpi_;
  HFONT font_ = nullptr;
  int lineHeight_ = 16;
  HWND noticeLabel_ = nullptr, filterLabel_ = nullptr, filterBox_ = nullptr,
       list_ = nullptr;

  bool paramsRead_ = false;
  std::vector<PluginParam> params_;  // the automatable ones, in the plugin's order
  std::vector<std::wstring> names_;  // each param's name, folded
  std::vector<std::size_t> listed_;  // indices into params_ that pass the filter
  int scroll_ = 0;                   // the list's first pixel in view
  int wheel_ = 0;                    // a wheel's turn short of one notch
  std::optional<PluginParamId> dragging_;
  double dragValue_ = 0;             // the dragged param's last value sent
  std::vector<std::pair<PluginParamId, double>> painted_; // the rows last drawn
};

} // namespace

struct PluginWindow::Impl {
  explicit Impl(PluginNode& node) : node(node) {}
  ~Impl() {
    close();
    release();
  }

  PluginNode& node;
  Kind kind = Kind::kGeneric;
  std::string notice;
  std::vector<Kind> claimed; // in openWindows()
  HWND frame = nullptr;
  UINT dpi = USER_DEFAULT_SCREEN_DPI;
  bool sizing = false; // the frame is being sized by this code, not by a person
  std::unique_ptr<PluginOwnWindow> own;
  std::unique_ptr<GenericWindow> generic;

  static LRESULT CALLBACK frameMessage(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    return dispatch<Impl, &Impl::frameEvent>(hwnd, message, w, l);
  }

  // Takes the plugin's place for a kind of window, or says why not.
  void claim(Kind wanted, const std::string& refusal) {
    std::lock_guard lock(openMutex);
    if (!openWindows().insert({&node, wanted}).second)
      throw std::invalid_argument(refusal);
    claimed.push_back(wanted);
  }

  void release() {
    std::lock_guard lock(openMutex);
    for (const auto kind : claimed) openWindows().erase({&node, kind});
    claimed.clear();
  }

  void open(Kind wanted, const std::string& title) {
    registerClasses(&Impl::frameMessage, &GenericWindow::listMessage);
    frame = CreateWindowExW(0, kFrameClass,
                            wide(title.empty() ? node.reference().name : title).c_str(),
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
                                WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 400, 300, nullptr, nullptr,
                            module(), this);
    if (!frame) throw std::runtime_error("plugin window: cannot create a window");
    dpi = GetDpiForWindow(frame);
    if (wanted == Kind::kOwn) openOwn();
    if (!own) {
      if (wanted == Kind::kOwn) {
        release();
        claim(Kind::kGeneric,
              "plugin window: " + notice + ", and its generic window is open already");
      }
      openGeneric();
    }
    ShowWindow(frame, SW_SHOWNORMAL);
    if (generic) generic->focus();
  }

  void openOwn() {
    const auto& name = node.reference().name;
    try {
      own = node.openOwnWindow(frame);
      if (!own) notice = name + " has no window of its own";
    } catch (const std::runtime_error& why) {
      notice = name + "'s own window would not open: " + why.what();
    } catch (...) {
      notice = name + "'s own window would not open: it failed as it opened";
    }
    if (!own) return;
    kind = Kind::kOwn;
    if (own->resizable()) addStyle(WS_THICKFRAME | WS_MAXIMIZEBOX);
    own->onResize([this](PluginOwnWindow::Size size) { return fit(size); });
    if (!fit(own->size())) setClientSize(400, 300);
  }

  void openGeneric() {
    kind = Kind::kGeneric;
    addStyle(WS_THICKFRAME | WS_MAXIMIZEBOX);
    generic = std::make_unique<GenericWindow>(node, frame, notice, dpi);
    const auto size = generic->openingSize();
    setClientSize(size.cx, size.cy);
    SetTimer(frame, kRefreshTimer, kRefreshMilliseconds, nullptr);
  }

  void addStyle(LONG_PTR style) {
    SetWindowLongPtrW(frame, GWL_STYLE, GetWindowLongPtrW(frame, GWL_STYLE) | style);
  }

  // Sizes the frame for a client area of this size; whether it took it.
  bool setClientSize(int width, int height) {
    const auto outer = frameAround(frame, width, height, dpi);
    sizing = true;
    SetWindowPos(frame, nullptr, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    sizing = false;
    if (generic) generic->layout();
    RECT client{};
    GetClientRect(frame, &client);
    return client.right == width && client.bottom == height;
  }

  // The frame fitted to the plugin's own window: the plugin's own requests, and the
  // size it took. False for no size, or one the frame would not take.
  bool fit(PluginOwnWindow::Size size) {
    if (size.width == 0 || size.height == 0) return false;
    return setClientSize(static_cast<int>(size.width), static_cast<int>(size.height));
  }

  static bool same(PluginOwnWindow::Size size, int width, int height) {
    return static_cast<int>(size.width) == width &&
           static_cast<int>(size.height) == height;
  }

  // A person dragging a resizable own window's edge: the plugin takes the size the
  // drag would give, or the nearest it allows, and the drag gives that instead, from
  // the edges not dragged.
  void personSizing(WPARAM edge, RECT& dragged) {
    if (!own || !own->resizable()) return;
    const auto border = frameAround(frame, 0, 0, dpi);
    const LONG extraWidth = border.right - border.left;
    const LONG extraHeight = border.bottom - border.top;
    own->resize({static_cast<std::uint32_t>(
                     std::max<LONG>(dragged.right - dragged.left - extraWidth, 0)),
                 static_cast<std::uint32_t>(
                     std::max<LONG>(dragged.bottom - dragged.top - extraHeight, 0))});
    const auto took = own->size();
    if (took.width == 0 || took.height == 0) return;
    const LONG width = static_cast<LONG>(took.width) + extraWidth;
    const LONG height = static_cast<LONG>(took.height) + extraHeight;
    if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT)
      dragged.left = dragged.right - width;
    else
      dragged.right = dragged.left + width;
    if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT)
      dragged.top = dragged.bottom - height;
    else
      dragged.bottom = dragged.top + height;
  }

  // The frame took another size some other way, as maximized or moved by a program:
  // the plugin takes it, or the nearest it allows, and the frame fits what it took.
  void personResized(int width, int height) {
    if (!own || sizing || same(own->size(), width, height)) return;
    own->resize({static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)});
    const auto took = own->size();
    if (!same(took, width, height)) fit(took);
  }

  // On a screen of another scale the generic window takes the size Windows suggests;
  // a plugin's own keeps the plugin's size, which only the plugin changes.
  void dpiChanged(UINT now, const RECT& suggested) {
    dpi = now;
    if (generic) generic->dpiChanged(now);
    sizing = true;
    SetWindowPos(frame, nullptr, suggested.left, suggested.top,
                 suggested.right - suggested.left, suggested.bottom - suggested.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    sizing = false;
    if (own) fit(own->size());
    if (generic) generic->layout();
  }

  void close() {
    if (frame) DestroyWindow(frame);
  }

  // The frame is going, closed here, by a person or by Windows. Its plugin's view
  // leaves while the frame still stands, and every gesture under way in it ends: a
  // plugin may leave its own open when its view goes.
  void destroyed() {
    if (generic) generic->close();
    if (own) {
      own.reset();
      for (const auto id : node.editsUnderWay()) {
        try {
          node.edit({PluginEdit::Kind::kEnd, id, 0});
        } catch (...) {
          // An edit's handler refused it; the window goes all the same.
        }
      }
    }
    KillTimer(frame, kRefreshTimer);
    frame = nullptr;
    release();
  }

  void failed() noexcept {}

  LRESULT frameEvent(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_SIZE:
      if (w == SIZE_MINIMIZED || sizing) break;
      if (own) personResized(LOWORD(l), HIWORD(l));
      if (generic) generic->layout();
      return 0;
    case WM_SIZING:
      if (!own) break;
      personSizing(w, *reinterpret_cast<RECT*>(l));
      return TRUE;
    case WM_GETMINMAXINFO:
      if (generic) {
        const auto least = generic->leastSize();
        const auto outer = frameAround(hwnd, least.cx, least.cy, dpi);
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {outer.right - outer.left,
                                                            outer.bottom - outer.top};
        return 0;
      }
      break;
    case WM_COMMAND:
      if (generic && LOWORD(w) == kFilterBox && HIWORD(w) == EN_CHANGE) {
        generic->filterChanged();
        return 0;
      }
      break;
    case WM_SETFOCUS:
      if (generic) {
        generic->focus();
        return 0;
      }
      break;
    case WM_MOUSEWHEEL:
      if (generic) return generic->wheel(w, l);
      break;
    case WM_TIMER:
      if (generic && w == kRefreshTimer) {
        generic->refresh();
        return 0;
      }
      break;
    case WM_DPICHANGED:
      dpiChanged(HIWORD(w), *reinterpret_cast<const RECT*>(l));
      return 0;
    case WM_CLOSE: close(); return 0;
    case WM_DESTROY: destroyed(); return 0;
    }
    return DefWindowProcW(hwnd, message, w, l);
  }
};

PluginWindow::PluginWindow(PluginNode& node, Kind kind, std::string title) {
  const auto& name = node.reference().name;
  if (std::this_thread::get_id() != node.thread())
    throw std::invalid_argument("plugin window: " + name +
                                " belongs to another thread, the one that made it");
  if (!node.loaded())
    throw std::invalid_argument("plugin window: " + describe(node.reference()) +
                                " is missing");
  impl_ = std::make_unique<Impl>(node);
  const char* which = kind == Kind::kOwn ? "own" : "generic";
  impl_->claim(kind, "plugin window: " + name + " has its " + which +
                         " window open already");
  impl_->open(kind, title);
}

PluginWindow::~PluginWindow() = default;

PluginWindow::Kind PluginWindow::kind() const { return impl_->kind; }

const std::string& PluginWindow::notice() const { return impl_->notice; }

bool PluginWindow::isOpen() const { return impl_->frame != nullptr; }

void* PluginWindow::handle() const { return impl_->frame; }

void PluginWindow::close() { impl_->close(); }

std::vector<PluginWindow::Row> PluginWindow::rows() const {
  if (!isOpen() || !impl_->generic) return {};
  return impl_->generic->rows();
}

std::optional<PluginWindow::Area> PluginWindow::sliderArea(PluginParamId id) const {
  if (!isOpen() || !impl_->generic) return std::nullopt;
  return impl_->generic->sliderArea(id);
}

} // namespace modular::nodes
