#include "modular/nodes/PluginWindow.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <exception>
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

// The plugin windows in plain Win32 (PluginWindow.h): one top-level window per plugin,
// holding either the plugin's own view or the generic window's filter box and list.
// The list draws its rows itself, only those in view, so a plugin with 1,800 params
// costs no more windows than one with two.

extern "C" IMAGE_DOS_HEADER __ImageBase; // the module this code is linked into

namespace modular::nodes {

namespace {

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

// The nodes that have a window open: one window per plugin.
std::mutex openMutex;
std::set<const PluginNode*>& openNodes() {
  static std::set<const PluginNode*> nodes;
  return nodes;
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

} // namespace

struct PluginWindow::Impl {
  explicit Impl(PluginNode& node) : node(node) {}
  ~Impl() {
    close();
    if (font) DeleteObject(font);
    forget();
  }

  PluginNode& node;
  Kind kind = Kind::kGeneric;
  std::string notice;
  bool counted = false; // in openNodes()
  UINT dpi = USER_DEFAULT_SCREEN_DPI;
  HFONT font = nullptr;
  int lineHeight = 16;

  HWND frame = nullptr;
  bool sizing = false; // the frame is being sized by this code, not by a person

  // The plugin's own window.
  std::unique_ptr<PluginOwnWindow> own;

  // The generic window.
  HWND noticeLabel = nullptr, filterLabel = nullptr, filterBox = nullptr, list = nullptr;
  bool read = false;                 // params has been read once
  std::vector<PluginParam> params;   // the automatable ones, in the plugin's order
  std::vector<std::wstring> names;   // each param's name, folded
  std::vector<std::size_t> listed;   // indices into params that pass the filter
  int scroll = 0;                    // the list's first pixel in view
  int wheel = 0;                     // a wheel's turn short of one notch
  std::optional<PluginParamId> dragging;
  double sent = 0;                   // the dragged param's last value
  std::vector<std::pair<PluginParamId, double>> painted; // the rows last drawn

  int scaled(int pixels) const { return MulDiv(pixels, static_cast<int>(dpi), 96); }
  int rowHeight() const { return lineHeight + scaled(12); }

  void open(Kind wanted, const std::string& title) {
    registerClasses(&Impl::frameMessage, &Impl::listMessage);
    const auto name = title.empty() ? node.reference().name : title;
    frame = CreateWindowExW(0, kFrameClass, wide(name).c_str(),
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
                                WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 400, 300, nullptr, nullptr,
                            module(), this);
    if (!frame) throw std::runtime_error("plugin window: cannot create a window");
    dpi = GetDpiForWindow(frame);
    if (wanted == Kind::kOwn) openOwn();
    if (!own) openGeneric();
    ShowWindow(frame, SW_SHOWNORMAL);
    if (filterBox) SetFocus(filterBox);
  }

  void openOwn() {
    const auto& name = node.reference().name;
    try {
      own = node.openOwnWindow(frame);
      if (!own) notice = name + " has no window of its own";
    } catch (const std::runtime_error& why) {
      notice = name + "'s own window would not open: " + why.what();
    }
    if (!own) return;
    kind = Kind::kOwn;
    if (own->resizable()) {
      const auto style = GetWindowLongPtrW(frame, GWL_STYLE);
      SetWindowLongPtrW(frame, GWL_STYLE, style | WS_THICKFRAME | WS_MAXIMIZEBOX);
    }
    own->onResize([this](PluginOwnWindow::Size size) {
      setClientSize(static_cast<int>(size.width), static_cast<int>(size.height));
      return true;
    });
    auto size = own->size();
    if (size.width == 0 || size.height == 0) size = {400, 300};
    setClientSize(static_cast<int>(size.width), static_cast<int>(size.height));
  }

  void openGeneric() {
    kind = Kind::kGeneric;
    const auto style = GetWindowLongPtrW(frame, GWL_STYLE);
    SetWindowLongPtrW(frame, GWL_STYLE, style | WS_THICKFRAME | WS_MAXIMIZEBOX);
    makeFont();
    if (!notice.empty())
      noticeLabel = child(0, L"STATIC", wide(notice), SS_LEFT | SS_NOPREFIX, 0);
    filterLabel = child(0, L"STATIC", L"Filter", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 0);
    filterBox = child(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                      kFilterBox);
    list = CreateWindowExW(0, kListClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                                   WS_TABSTOP,
                           0, 0, 0, 0, frame, reinterpret_cast<HMENU>(INT_PTR{kParamList}),
                           module(), this);
    if (!filterLabel || !filterBox || !list)
      throw std::runtime_error("plugin window: cannot create its controls");
    applyFont();
    readParams(node.params());
    // The width first, which the notice wraps to, then the height that fits it.
    const int rows = std::clamp(static_cast<int>(listed.size()), 4, kOpenRows);
    setClientSize(scaled(480), scaled(300));
    setClientSize(scaled(480), header() + rows * rowHeight());
    SetTimer(frame, kRefreshTimer, kRefreshMilliseconds, nullptr);
  }

  HWND child(DWORD extended, const wchar_t* type, const std::wstring& text, DWORD style,
             int id) {
    return CreateWindowExW(extended, type, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0,
                           0, 0, 0, frame, reinterpret_cast<HMENU>(INT_PTR{id}), module(),
                           nullptr);
  }

  void makeFont() {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof metrics;
    HFONT made = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0,
                                   dpi))
      made = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!made) return;
    if (font) DeleteObject(font);
    font = made;
    HDC dc = GetDC(frame);
    const auto before = SelectObject(dc, font);
    TEXTMETRICW text{};
    GetTextMetricsW(dc, &text);
    SelectObject(dc, before);
    ReleaseDC(frame, dc);
    lineHeight = text.tmHeight;
  }

  void applyFont() {
    if (!font) return;
    for (HWND control : {noticeLabel, filterLabel, filterBox, list})
      if (control) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }

  // The height of what lies above the list: the notice and the filter box.
  int header() const {
    return noticeHeight() + scaled(8) + lineHeight + scaled(8) + scaled(8);
  }

  int noticeHeight() const {
    if (!noticeLabel) return 0;
    RECT client{};
    GetClientRect(frame, &client);
    RECT text{0, 0, std::max<LONG>(client.right - scaled(16), scaled(100)), 0};
    HDC dc = GetDC(frame);
    const auto before = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    const auto wanted = wide(notice);
    DrawTextW(dc, wanted.c_str(), static_cast<int>(wanted.size()), &text,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, before);
    ReleaseDC(frame, dc);
    return text.bottom + scaled(8);
  }

  void setClientSize(int width, int height) {
    RECT wanted{0, 0, width, height};
    AdjustWindowRectExForDpi(&wanted, static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_STYLE)),
                             FALSE, static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_EXSTYLE)),
                             dpi);
    sizing = true;
    SetWindowPos(frame, nullptr, 0, 0, wanted.right - wanted.left,
                 wanted.bottom - wanted.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    sizing = false;
    if (kind == Kind::kGeneric) layout();
  }

  void layout() {
    if (!list) return;
    RECT client{};
    GetClientRect(frame, &client);
    const int margin = scaled(8);
    const int width = client.right;
    int top = margin;
    if (noticeLabel) {
      const int height = noticeHeight() - margin;
      MoveWindow(noticeLabel, margin, top, std::max(width - 2 * margin, 0), height, TRUE);
      top += height + margin;
    }
    const int boxHeight = lineHeight + scaled(8);
    const int labelWidth = scaled(44);
    MoveWindow(filterLabel, margin, top, labelWidth, boxHeight, TRUE);
    MoveWindow(filterBox, margin + labelWidth, top,
               std::max(width - 2 * margin - labelWidth, 0), boxHeight, TRUE);
    top += boxHeight + margin;
    MoveWindow(list, 0, top, width, std::max(static_cast<int>(client.bottom) - top, 0),
               TRUE);
    updateScroll();
  }

  // Takes the plugin's params afresh, keeping the filter, when they changed.
  void readParams(std::vector<PluginParam> now) {
    const auto same = [](const PluginParam& a, const PluginParam& b) {
      return a.id == b.id && a.name == b.name;
    };
    if (read && now.size() == params.size() &&
        std::equal(now.begin(), now.end(), params.begin(), same))
      return;
    read = true;
    params = std::move(now);
    names.clear();
    for (const auto& param : params) names.push_back(folded(wide(param.name)));
    applyFilter();
  }

  void applyFilter() {
    std::wstring typed;
    if (filterBox) {
      typed.resize(static_cast<std::size_t>(GetWindowTextLengthW(filterBox)) + 1);
      typed.resize(static_cast<std::size_t>(
          GetWindowTextW(filterBox, typed.data(), static_cast<int>(typed.size()))));
    }
    const auto wanted = words(folded(typed));
    listed.clear();
    for (std::size_t i = 0; i < params.size(); ++i)
      if (std::all_of(wanted.begin(), wanted.end(), [&](const std::wstring& word) {
            return names[i].find(word) != std::wstring::npos;
          }))
        listed.push_back(i);
    scroll = 0;
    updateScroll();
    if (list) InvalidateRect(list, nullptr, FALSE);
  }

  int listHeight() const {
    RECT client{};
    if (list) GetClientRect(list, &client);
    return client.bottom;
  }

  void updateScroll() {
    if (!list) return;
    const int total = static_cast<int>(listed.size()) * rowHeight();
    const int page = listHeight();
    scroll = std::clamp(scroll, 0, std::max(total - page, 0));
    SCROLLINFO info{sizeof info, SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL};
    info.nMin = 0;
    info.nMax = std::max(total - 1, 0);
    info.nPage = static_cast<UINT>(std::max(page, 0));
    info.nPos = scroll;
    SetScrollInfo(list, SB_VERT, &info, TRUE);
  }

  void scrollTo(int pixel) {
    const int before = scroll;
    scroll = pixel;
    updateScroll();
    if (scroll != before) InvalidateRect(list, nullptr, FALSE);
  }

  // A row's slider, in the list's client coordinates, wherever it lies.
  Area slider(std::size_t row) const {
    RECT client{};
    GetClientRect(list, &client);
    const int margin = scaled(8);
    const int width = client.right;
    const int top = static_cast<int>(row) * rowHeight() - scroll;
    Area area;
    area.left = margin + width * 34 / 100 + margin;
    area.right = std::max(width - margin - width * 22 / 100 - margin, area.left + 2);
    area.top = top + scaled(4);
    area.bottom = top + rowHeight() - scaled(4);
    return area;
  }

  std::optional<std::size_t> rowAt(int x, int y) const {
    if (y < 0) return std::nullopt;
    const auto row = static_cast<std::size_t>((y + scroll) / rowHeight());
    if (row >= listed.size()) return std::nullopt;
    const Area area = slider(row);
    if (x < area.left || x >= area.right || y < area.top || y >= area.bottom)
      return std::nullopt;
    return row;
  }

  double valueAt(const Area& area, int x) const {
    const int span = area.right - 1 - area.left;
    if (span <= 0) return 0;
    return std::clamp(static_cast<double>(x - area.left) / span, 0.0, 1.0);
  }

  // A press on a slider begins its param's edit and moves it there; each move while
  // pressed moves it again when that changes it; the release ends it.
  void press(int x, int y) {
    SetFocus(list);
    const auto row = rowAt(x, y);
    if (!row || dragging) return;
    const PluginParamId id = params[listed[*row]].id;
    node.edit({PluginEdit::Kind::kBegin, id, 0});
    dragging = id;
    sent = std::numeric_limits<double>::quiet_NaN();
    SetCapture(list);
    drag(x);
  }

  void drag(int x) {
    if (!dragging) return;
    const auto at = std::find_if(listed.begin(), listed.end(), [&](std::size_t i) {
      return params[i].id == *dragging;
    });
    if (at == listed.end()) return endDrag();
    const double value = valueAt(slider(static_cast<std::size_t>(at - listed.begin())), x);
    if (value == sent) return;
    sent = value;
    node.edit({PluginEdit::Kind::kValue, *dragging, value});
    InvalidateRect(list, nullptr, FALSE);
  }

  void endDrag() {
    if (!dragging) return;
    const PluginParamId id = *dragging;
    dragging.reset(); // first: releasing the capture comes back here
    if (GetCapture() == list) ReleaseCapture();
    node.edit({PluginEdit::Kind::kEnd, id, 0});
  }

  void wheelBy(int delta) {
    wheel += delta;
    const int notches = wheel / WHEEL_DELTA;
    wheel -= notches * WHEEL_DELTA;
    if (notches != 0) scrollTo(scroll - notches * kWheelRows * rowHeight());
  }

  void scrollBar(int request) {
    SCROLLINFO info{sizeof info, SIF_ALL};
    GetScrollInfo(list, SB_VERT, &info);
    const int page = listHeight();
    switch (request) {
    case SB_LINEUP: scrollTo(scroll - rowHeight()); break;
    case SB_LINEDOWN: scrollTo(scroll + rowHeight()); break;
    case SB_PAGEUP: scrollTo(scroll - page); break;
    case SB_PAGEDOWN: scrollTo(scroll + page); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: scrollTo(info.nTrackPos); break;
    case SB_TOP: scrollTo(0); break;
    case SB_BOTTOM: scrollTo(std::numeric_limits<int>::max() / 2); break;
    }
  }

  void paint() {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(list, &ps);
    RECT client{};
    GetClientRect(list, &client);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, std::max<LONG>(client.right, 1),
                                            std::max<LONG>(client.bottom, 1));
    const auto oldBitmap = SelectObject(dc, bitmap);
    const auto oldFont = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    FillRect(dc, &client, GetSysColorBrush(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    painted.clear();

    if (listed.empty()) {
      RECT text = client;
      SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
      DrawTextW(dc, params.empty() ? L"No params" : L"No param's name holds that", -1,
                &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    const int margin = scaled(8);
    const int first = scroll / rowHeight();
    for (int row = first; row < static_cast<int>(listed.size()); ++row) {
      const int top = row * rowHeight() - scroll;
      if (top >= client.bottom) break;
      const auto& param = params[listed[static_cast<std::size_t>(row)]];
      const double value = node.paramValue(param.id).value_or(0);
      painted.emplace_back(param.id, value);
      const Area area = slider(static_cast<std::size_t>(row));

      RECT name{margin, top, area.left - margin, top + rowHeight()};
      const auto label = wide(param.name);
      DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &name,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

      const int middle = (area.top + area.bottom) / 2;
      RECT track{area.left, middle - scaled(3), area.right, middle + scaled(3)};
      FillRect(dc, &track, GetSysColorBrush(COLOR_BTNFACE));
      RECT filled = track;
      filled.right = area.left + static_cast<LONG>(std::lround(
                                     (area.right - 1 - area.left) * value));
      FillRect(dc, &filled, GetSysColorBrush(COLOR_HIGHLIGHT));
      FrameRect(dc, &track, GetSysColorBrush(COLOR_BTNSHADOW));
      RECT thumb{filled.right - scaled(2), area.top + scaled(2), filled.right + scaled(2),
                 area.bottom - scaled(2)};
      FillRect(dc, &thumb, GetSysColorBrush(dragging == param.id ? COLOR_HIGHLIGHT
                                                                  : COLOR_BTNTEXT));

      RECT text{area.right + margin, top, client.right - margin, top + rowHeight()};
      const auto shown = wide(node.paramText(param.id, value));
      DrawTextW(dc, shown.c_str(), static_cast<int>(shown.size()), &text,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(list, &ps);
  }

  // The timer's: the params afresh, and the list drawn again when a value it shows
  // changed elsewhere (a command, the plugin itself, a state loaded).
  void refresh() {
    if (!list) return;
    readParams(node.params());
    for (const auto& [id, value] : painted)
      if (node.paramValue(id).value_or(0) != value) {
        InvalidateRect(list, nullptr, FALSE);
        return;
      }
  }

  // On a screen of another scale the generic window takes the size Windows suggests;
  // a plugin's own keeps the plugin's size, which only the plugin changes.
  void dpiChanged(UINT now, const RECT& suggested) {
    dpi = now;
    sizing = true;
    SetWindowPos(frame, nullptr, suggested.left, suggested.top,
                 suggested.right - suggested.left, suggested.bottom - suggested.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    sizing = false;
    if (own) {
      const auto size = own->size();
      if (size.width > 0 && size.height > 0)
        setClientSize(static_cast<int>(size.width), static_cast<int>(size.height));
      return;
    }
    makeFont();
    applyFont();
    layout();
  }

  // A person dragged the frame of a resizable own window: the plugin takes the size, or
  // one near it, and the frame fits what it took.
  void personResized(int width, int height) {
    if (!own || sizing) return;
    own->resize({static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)});
    const auto took = own->size();
    if (took.width > 0 && took.height > 0 &&
        (static_cast<int>(took.width) != width || static_cast<int>(took.height) != height))
      setClientSize(static_cast<int>(took.width), static_cast<int>(took.height));
  }

  void close() {
    if (!frame) return;
    try {
      endDrag();
    } catch (const std::exception&) {
      // The param went with a restart: no edit to end.
    }
    own.reset(); // the plugin's view leaves while its parent still stands
    DestroyWindow(frame);
  }

  // The frame is going, closed here or by Windows: nothing of it stays.
  void destroyed() {
    try {
      endDrag();
    } catch (const std::exception&) {
    }
    own.reset();
    KillTimer(frame, kRefreshTimer);
    frame = noticeLabel = filterLabel = filterBox = list = nullptr;
    listed.clear();
    painted.clear();
    forget();
  }

  void forget() {
    if (!counted) return;
    std::lock_guard lock(openMutex);
    openNodes().erase(&node);
    counted = false;
  }

  LRESULT frameEvent(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    switch (id) {
    case WM_SIZE:
      if (w == SIZE_MINIMIZED) break;
      if (kind == Kind::kOwn)
        personResized(LOWORD(l), HIWORD(l));
      else if (!sizing)
        layout();
      return 0;
    case WM_GETMINMAXINFO:
      if (list) {
        auto& limits = *reinterpret_cast<MINMAXINFO*>(l);
        RECT least{0, 0, scaled(260), header() + 2 * rowHeight()};
        AdjustWindowRectExForDpi(&least, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)),
                                 FALSE,
                                 static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)),
                                 dpi);
        limits.ptMinTrackSize = {least.right - least.left, least.bottom - least.top};
        return 0;
      }
      break;
    case WM_COMMAND:
      if (LOWORD(w) == kFilterBox && HIWORD(w) == EN_CHANGE) {
        applyFilter();
        return 0;
      }
      break;
    case WM_SETFOCUS:
      if (filterBox) {
        SetFocus(filterBox);
        return 0;
      }
      break;
    case WM_MOUSEWHEEL:
      if (list) return SendMessageW(list, id, w, l);
      break;
    case WM_TIMER:
      if (w == kRefreshTimer) {
        refresh();
        return 0;
      }
      break;
    case WM_DPICHANGED:
      dpiChanged(HIWORD(w), *reinterpret_cast<const RECT*>(l));
      return 0;
    case WM_CLOSE: close(); return 0;
    case WM_DESTROY: destroyed(); return 0;
    }
    return DefWindowProcW(hwnd, id, w, l);
  }

  LRESULT listEvent(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    const int x = static_cast<short>(LOWORD(l)), y = static_cast<short>(HIWORD(l));
    switch (id) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: updateScroll(); return 0;
    case WM_VSCROLL: scrollBar(LOWORD(w)); return 0;
    case WM_MOUSEWHEEL:
      if (!dragging) wheelBy(GET_WHEEL_DELTA_WPARAM(w));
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
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_LBUTTONDOWN: press(x, y); return 0;
    case WM_MOUSEMOVE: drag(x); return 0;
    case WM_LBUTTONUP:
      drag(x);
      endDrag();
      return 0;
    case WM_CAPTURECHANGED: endDrag(); return 0;
    }
    return DefWindowProcW(hwnd, id, w, l);
  }

  // Each window's messages reach its Impl, which CreateWindowExW was handed.
  template <LRESULT (Impl::*Handle)(HWND, UINT, WPARAM, LPARAM)>
  static LRESULT dispatch(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    if (id == WM_NCCREATE) {
      const auto* made = reinterpret_cast<const CREATESTRUCTW*>(l);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(made->lpCreateParams));
    }
    auto* impl = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (id == WM_NCDESTROY) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    if (!impl) return DefWindowProcW(hwnd, id, w, l);
    // Nothing may unwind through Windows' own frames: an edit refused, as for a param
    // a restart took away, ends the gesture instead.
    try {
      return (impl->*Handle)(hwnd, id, w, l);
    } catch (const std::exception&) {
      impl->dragging.reset();
      if (GetCapture() == hwnd) ReleaseCapture();
      return 0;
    }
  }

  static LRESULT CALLBACK frameMessage(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    return dispatch<&Impl::frameEvent>(hwnd, id, w, l);
  }

  static LRESULT CALLBACK listMessage(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    return dispatch<&Impl::listEvent>(hwnd, id, w, l);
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
  {
    std::lock_guard lock(openMutex);
    if (!openNodes().insert(&node).second)
      throw std::invalid_argument("plugin window: " + name + " has a window open already");
  }
  impl_->counted = true;
  impl_->open(kind, title);
}

PluginWindow::~PluginWindow() = default;

PluginWindow::Kind PluginWindow::kind() const { return impl_->kind; }

const std::string& PluginWindow::notice() const { return impl_->notice; }

bool PluginWindow::isOpen() const { return impl_->frame != nullptr; }

void* PluginWindow::handle() const { return impl_->frame; }

void PluginWindow::close() { impl_->close(); }

std::vector<PluginWindow::Row> PluginWindow::rows() const {
  std::vector<Row> shown;
  if (!impl_->list) return shown;
  for (const auto index : impl_->listed) {
    const auto& param = impl_->params[index];
    const double value = impl_->node.paramValue(param.id).value_or(0);
    shown.push_back({param.id, param.name, value, impl_->node.paramText(param.id, value)});
  }
  return shown;
}

std::optional<PluginWindow::Area> PluginWindow::sliderArea(PluginParamId id) const {
  if (!impl_->list) return std::nullopt;
  const auto& listed = impl_->listed;
  const auto at = std::find_if(listed.begin(), listed.end(), [&](std::size_t i) {
    return impl_->params[i].id == id;
  });
  if (at == listed.end()) return std::nullopt;
  const Area area = impl_->slider(static_cast<std::size_t>(at - listed.begin()));
  if (area.top < 0 || area.bottom > impl_->listHeight()) return std::nullopt;
  return area;
}

} // namespace modular::nodes
