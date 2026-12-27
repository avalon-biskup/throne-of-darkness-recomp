// The launcher on Windows: same design as launcher/mac; settings and import are in launcher/pc/common.h.
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <uxtheme.h>

#include <thread>

#include "../pc/common.h"
using std::wstring;

wstring Wide(const string& s) {
  wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
  return w;
}
// Runs a program to its end. Returns its exit code, or -1.
long Run(const fs::path& program, const wstring& arguments, bool hidden) {
  wstring line = L"\"" + program.wstring() + L"\" " + arguments;
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, hidden ? CREATE_NO_WINDOW : 0, nullptr, program.parent_path().c_str(), &start, &process)) return -1;
  AllowSetForegroundWindow(process.dwProcessId);
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return long(code & 0x7FFFFFFF);
}
namespace {
fs::path g_root;  // the program's own folder; everything stays there
}
bool Unpack(const fs::path& setup, const fs::path& folder) {
  return Run(g_root / L"innoextract.exe", L"--silent --include app --output-dir \"" + folder.wstring() + L"\" \"" + setup.wstring() + L"\"", true) == 0;
}

bool Open(Child& child, const std::vector<string>& arguments) {
  // Each argument in quotes; none ends with a backslash or holds a quote (they are paths and names of ours).
  const fs::path program = g_root / L"throne.exe";
  wstring line = L"\"" + program.wstring() + L"\"";
  for (const string& a : arguments) line += L" \"" + Wide(a) + L"\"";
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE in[2], out[2];
  if (!CreatePipe(&in[0], &in[1], &inherit, 0)) return false;
  if (!CreatePipe(&out[0], &out[1], &inherit, 0)) return CloseHandle(in[0]), CloseHandle(in[1]), false;
  SetHandleInformation(in[1], HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(out[0], HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  start.dwFlags = STARTF_USESTDHANDLES;
  start.hStdInput = in[0];
  start.hStdOutput = start.hStdError = out[1];
  PROCESS_INFORMATION process{};
  const bool ok = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, g_root.c_str(), &start, &process);
  CloseHandle(in[0]);
  CloseHandle(out[1]);
  if (!ok) return CloseHandle(in[1]), CloseHandle(out[0]), false;
  CloseHandle(process.hThread);
  child = {intptr_t(in[1]), intptr_t(out[0]), intptr_t(process.hProcess)};
  return true;
}
int ReadSome(Child& child, char* to, int size) {
  DWORD n = 0;
  return ReadFile(HANDLE(child.output), to, DWORD(size), &n, nullptr) ? int(n) : 0;
}
void CloseInput(Child& child) {
  if (const intptr_t input = std::exchange(child.input, -1); input != -1) CloseHandle(HANDLE(input));
}
int Wait(Child& child) {
  WaitForSingleObject(HANDLE(child.process), INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(HANDLE(child.process), &code);
  CloseHandle(HANDLE(child.process));
  CloseHandle(HANDLE(child.output));
  return int(code);
}

namespace {
constexpr COLORREF kAccent = RGB(kAccentRGB[0], kAccentRGB[1], kAccentRGB[2]), kBackground = RGB(kBackRGB[0], kBackRGB[1], kBackRGB[2]);
constexpr int kHeaderFade = 90;

// ------------------------------------------------------------------ window
enum { kPlay = 100, kImport, kButtons, kReset, kFirstOption = 200, kFirstButton = 300 };
constexpr UINT kDone = WM_APP + 1, kGameEnded = WM_APP + 2, kPads = WM_APP + 3, kArtLine = WM_APP + 4, kArtEnded = WM_APP + 5;
HWND g_window, g_status, g_play, g_import, g_map;
HWND g_map_label[pad_button_count], g_map_choice[pad_button_count], g_map_status;
HFONT g_font, g_bold;
HBRUSH g_back;
Gdiplus::Image* g_header = nullptr;
double g_scale = 1;
bool g_busy = false, g_ready = false;
string g_message, g_art_reason;
Helper g_art_helper, g_pad_helper;
Art g_art;

int S(int v) { return int(v * g_scale + 0.5); }
fs::path Choose() {
  fs::path chosen;
  IFileOpenDialog* dialog = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, reinterpret_cast<void**>(&dialog)))) {
    return chosen;
  }
  DWORD options = 0;
  dialog->GetOptions(&options);
  dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
  const COMDLG_FILTERSPEC programs[] = {{L"GOG installer or Throne.exe", L"setup*.exe;Throne.exe"}, {L"All files", L"*.*"}};
  dialog->SetFileTypes(2, programs);
  dialog->SetTitle(L"Choose GOG’s installer (setup_throne_of_darkness….exe) or Throne.exe of the installed game");
  IShellItem* item = nullptr;
  if (SUCCEEDED(dialog->Show(g_window)) && SUCCEEDED(dialog->GetResult(&item))) {
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      chosen = path;
      CoTaskMemFree(path);
    }
    item->Release();
  }
  dialog->Release();
  return chosen;
}

// ------------------------------------------------------------------ behaviour
void Refresh() {
  EnableWindow(g_play, g_ready && !g_busy);
  EnableWindow(g_import, !g_busy);
  SetWindowTextW(g_import, g_ready ? L"Replace files…" : L"Import game files…");
  const string status = g_busy ? "Importing game files…" : !g_message.empty() ? g_message : g_ready ? g_art.Status() : kImportHint;
  static string shown;
  if (status != shown) SetWindowTextW(g_status, Wide(shown = status).c_str());
  EnableWindow(HWND(Get("window").control), !Value("fullscreen"));
  InvalidateRect(g_status, nullptr, TRUE);
  InvalidateRect(g_play, nullptr, FALSE);
  InvalidateRect(g_import, nullptr, FALSE);
}

void ShowChoices() {
  NameSizes();
  NameControllers();
  for (Option& o : g_options) {
    SendMessageW(HWND(o.control), CB_RESETCONTENT, 0, 0);
    for (const Choice& c : o.choices) SendMessageW(HWND(o.control), CB_ADDSTRING, 0, LPARAM(Wide(c.label).c_str()));
    SendMessageW(HWND(o.control), CB_SETCURSEL, WPARAM(o.selected), 0);
  }
}
void CheckFiles() { g_ready = Ready(); }
void Save() {
  if (!SaveSettings()) g_message = "Couldn’t save the settings: is the game folder read-only?";
}

// Draws the sharper interface when it is wanted and not there yet; stops otherwise.
void UpdateArt() {
  const bool wanted = g_ready && !g_busy && g_art.Unfinished();
  if (wanted == g_art.drawing) return;
  g_art.drawing = false;
  g_art_helper.Stop();
  if (!wanted) return;
  g_art_reason.clear();
  g_art.drawing = g_art_helper.Start(ArtArguments(), [](string line) { PostMessageW(g_window, kArtLine, 0, LPARAM(new string(line))); },
                                     [](int code) { PostMessageW(g_window, kArtEnded, WPARAM(code), 0); });
}
void WatchPads() {
  g_pad_helper.Start({"--pads"}, [list = std::vector<string>()](string line) mutable {
    if (line != ".") return list.push_back(line);
    PostMessageW(g_window, kPads, 0, LPARAM(new std::vector<string>(std::exchange(list, {}))));
  }, [](int) {});
}

void StartImport(const fs::path& source) {
  if (source.empty() || g_busy) return;
  g_art.drawing = false;
  g_art_helper.Stop();
  g_busy = true;
  g_message.clear();
  Refresh();
  std::thread([source] { PostMessageW(g_window, kDone, 0, LPARAM(new string(Import(source)))); }).detach();
}

void Play() {
  if (!g_ready || g_busy) return;
  g_message.clear();
  Save();
  g_art.drawing = false;
  g_art_helper.Stop();  // the graphics card is the game's now
  g_pad_helper.Stop();
  ShowWindow(g_window, SW_HIDE);
  std::thread([] {
    const wstring quote = L"\"";
    PostMessageW(g_window, kGameEnded, WPARAM(Run(g_root / L"throne.exe", quote + g_game.wstring() + quote, false)), 0);
  }).detach();
}

void DrawButton(const DRAWITEMSTRUCT& d) {
  const bool main = d.CtlID == IDOK || d.hwndItem == (g_ready ? g_play : g_import), off = d.itemState & ODS_DISABLED;
  const COLORREF fill = off ? RGB(48, 46, 60) : main ? kAccent : RGB(66, 64, 82);
  FillRect(d.hDC, &d.rcItem, g_back);
  HBRUSH brush = CreateSolidBrush(d.itemState & ODS_SELECTED ? RGB(GetRValue(fill) * 3 / 4, GetGValue(fill) * 3 / 4, GetBValue(fill) * 3 / 4) : fill);
  HGDIOBJ old_brush = SelectObject(d.hDC, brush), old_pen = SelectObject(d.hDC, GetStockObject(NULL_PEN));
  RoundRect(d.hDC, d.rcItem.left, d.rcItem.top, d.rcItem.right, d.rcItem.bottom, S(12), S(12));
  SelectObject(d.hDC, old_brush);
  SelectObject(d.hDC, old_pen);
  DeleteObject(brush);
  wchar_t text[64];
  GetWindowTextW(d.hwndItem, text, 64);
  SetBkMode(d.hDC, TRANSPARENT);
  SetTextColor(d.hDC, off ? RGB(130, 130, 140) : RGB(255, 255, 255));
  RECT r = d.rcItem;
  DrawTextW(d.hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if (d.itemState & ODS_FOCUS) {
    InflateRect(&r, -S(4), -S(4));
    DrawFocusRect(d.hDC, &r);
  }
}

void Paint(HDC dc) {
  Gdiplus::Graphics g(dc);
  g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  const int w = S(740), h = S(416), fade = S(kHeaderFade);
  if (g_header && g_header->GetLastStatus() == Gdiplus::Ok) {
    // Fills the area, keeping the picture's proportions.
    const double iw = g_header->GetWidth(), ih = g_header->GetHeight(), k = std::max(w / iw, h / ih);
    g.SetClip(Gdiplus::Rect(0, 0, w, h));
    g.DrawImage(g_header, Gdiplus::RectF(float((w - iw * k) / 2), float((h - ih * k) / 2), float(iw * k), float(ih * k)));
    g.ResetClip();
  }
  const Gdiplus::Color back(255, GetRValue(kBackground), GetGValue(kBackground), GetBValue(kBackground));
  const Gdiplus::Color clear(0, GetRValue(kBackground), GetGValue(kBackground), GetBValue(kBackground));
  Gdiplus::LinearGradientBrush gradient(Gdiplus::Point(0, h - fade - 1), Gdiplus::Point(0, h), clear, back);
  g.FillRectangle(&gradient, 0, h - fade, w, fade);
}

// Tests: TOD_LAUNCHER_BUTTONS=1 opens the window with the controller's buttons (the picture is of it then), TOD_LAUNCHER_IMPORT=path imports, TOD_LAUNCHER_PICTURE=file saves a picture of the window, which then stays hidden, and quits.
void SavePicture() {
  KillTimer(g_window, 1);
  const HWND shown = g_map ? g_map : g_window;
  RECT r;
  GetWindowRect(shown, &r);
  HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
  HBITMAP picture = CreateCompatibleBitmap(screen, r.right - r.left, r.bottom - r.top);
  HGDIOBJ old = SelectObject(dc, picture);
  SendMessageW(shown, WM_PRINT, WPARAM(dc), PRF_CLIENT | PRF_NONCLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
  SelectObject(dc, old);
  const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
  Gdiplus::Bitmap(picture, nullptr).Save(_wgetenv(L"TOD_LAUNCHER_PICTURE"), &png, nullptr);
  DeleteObject(picture);
  // Controls print no text while the window is hidden: their texts go into a file beside the picture.
  std::ofstream texts(fs::path(_wgetenv(L"TOD_LAUNCHER_PICTURE")).replace_extension(".txt"));
  EnumChildWindows(shown, [](HWND control, LPARAM out) -> BOOL {
    wchar_t text[500] = L"";
    SendMessageW(control, WM_GETTEXT, 500, LPARAM(text));
    char narrow[1500] = "";
    WideCharToMultiByte(CP_UTF8, 0, text, -1, narrow, 1500, nullptr, nullptr);
    *reinterpret_cast<std::ofstream*>(out) << (IsWindowEnabled(control) ? "" : "(off) ") << narrow << "\n";
    return TRUE;
  }, LPARAM(&texts));
  DeleteDC(dc);
  ReleaseDC(nullptr, screen);
}

void ShowButtons();
void NameButtons() {
  for (int b = 0; b < pad_button_count; ++b) SetWindowTextW(g_map_label[b], Wide(ButtonName(b)).c_str());
}

LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  switch (message) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      Paint(BeginPaint(window, &ps));
      EndPaint(window, &ps);
      return 0;
    }
    case WM_PRINTCLIENT: Paint(HDC(w)); return 0;
    case WM_TIMER:
      if (g_busy) return 0;
      SavePicture();
      DestroyWindow(window);
      return 0;
    case WM_CTLCOLORSTATIC:
      SetBkMode(HDC(w), TRANSPARENT);
      SetTextColor(HDC(w), HWND(l) == g_status && !g_message.empty() ? RGB(255, 140, 115) : RGB(235, 235, 240));
      return LRESULT(g_back);
    case WM_DRAWITEM: DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE;
    case WM_COMMAND:
      if (LOWORD(w) >= kFirstOption && HIWORD(w) == CBN_SELCHANGE) {
        Option& o = g_options[size_t(LOWORD(w) - kFirstOption)];
        o.selected = int(SendMessageW(HWND(o.control), CB_GETCURSEL, 0, 0));
        g_message.clear();
        Save();
        if (!std::strcmp(o.key, "wide")) ShowChoices();
        UpdateArt();
        Refresh();
      } else if (LOWORD(w) == kPlay || LOWORD(w) == IDOK) {
        Play();
      } else if (LOWORD(w) == kImport) {
        StartImport(Choose());
      } else if (LOWORD(w) == kButtons) {
        ShowButtons();
      }
      return 0;
    case WM_DROPFILES: {
      wchar_t path[32768];
      if (DragQueryFileW(HDROP(w), 0, path, 32768)) StartImport(path);
      DragFinish(HDROP(w));
      return 0;
    }
    case kDone: {
      auto* error = reinterpret_cast<string*>(l);
      g_message = *error;
      delete error;
      g_busy = false;
      CheckFiles();
      LoadSettings();
      ShowChoices();
      UpdateArt();
      Refresh();
      return 0;
    }
    case kPads: {
      auto* pads = reinterpret_cast<std::vector<string>*>(l);
      SetPads(*pads);
      delete pads;
      Option& o = Get("controller");
      NameControllers();
      SendMessageW(HWND(o.control), CB_RESETCONTENT, 0, 0);
      for (const Choice& c : o.choices) SendMessageW(HWND(o.control), CB_ADDSTRING, 0, LPARAM(Wide(c.label).c_str()));
      SendMessageW(HWND(o.control), CB_SETCURSEL, WPARAM(o.selected), 0);
      if (g_map) NameButtons();
      return 0;
    }
    case kArtLine: {
      auto* line = reinterpret_cast<string*>(l);
      if (const double p = Progress(*line); p >= 0) g_art.progress = p;
      else g_art_reason = *line;
      delete line;
      if (g_art.drawing) Refresh();
      return 0;
    }
    case kArtEnded:
      if (!g_art.drawing) return 0;
      g_art.drawing = false;
      if (!ArtReady()) {
        g_art.failed = true;
        if (g_message.empty()) g_message = kArtFailed + g_art_reason;
      }
      Refresh();
      return 0;
    case kGameEnded:
      if (w == 0 && !g_art.Unfinished()) {
        DestroyWindow(window);
        return 0;
      }
      if (w) g_message = "The game stopped unexpectedly. throne.log, next to this program, says why.";
      UpdateArt();
      WatchPads();
      Refresh();
      ShowWindow(window, SW_SHOW);
      SetForegroundWindow(window);
      return 0;
    case WM_CLOSE:
      if (!g_busy) DestroyWindow(window);
      return 0;
    case WM_DESTROY:
      g_art_helper.Stop();
      g_pad_helper.Stop();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(window, message, w, l);
}

HWND Add(const wchar_t* kind, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, HFONT font, HWND parent = nullptr) {
  HWND control = CreateWindowExW(0, kind, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), parent ? parent : g_window,
                                 HMENU(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
  SendMessageW(control, WM_SETFONT, WPARAM(font), TRUE);
  return control;
}

// ------------------------------------------------------------------ the window with the controller's buttons
void ShowBound() {
  for (int b = 0; b < pad_button_count; ++b) {
    int selected = 0;
    SendMessageW(g_map_choice[b], CB_RESETCONTENT, 0, 0);
    for (const Choice& c : ButtonChoices(b, &selected)) SendMessageW(g_map_choice[b], CB_ADDSTRING, 0, LPARAM(Wide(c.label).c_str()));
    SendMessageW(g_map_choice[b], CB_SETCURSEL, WPARAM(selected), 0);
  }
}
void SaveBound(int button) { SetWindowTextW(g_map_status, Wide(SaveButtons(button) ? kButtonsHint : kButtonsFailed).c_str()); InvalidateRect(g_map_status, nullptr, TRUE); }
LRESULT CALLBACK MapProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  switch (message) {
    case WM_CTLCOLORSTATIC:
      SetBkMode(HDC(w), TRANSPARENT);
      SetTextColor(HDC(w), RGB(235, 235, 240));
      return LRESULT(g_back);
    case WM_DRAWITEM: DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE;
    case WM_COMMAND:
      if (LOWORD(w) >= kFirstButton && HIWORD(w) == CBN_SELCHANGE) {
        const int b = LOWORD(w) - kFirstButton, chosen = int(SendMessageW(g_map_choice[b], CB_GETCURSEL, 0, 0));
        int selected = 0;
        if (chosen < 0) return 0;
        g_bound[size_t(b)] = ButtonChoices(b, &selected)[size_t(chosen)].text;
        SaveBound(b);
      } else if (LOWORD(w) == kReset) {
        FirstButtons();
        ShowBound();
        SaveBound(-1);
      } else if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) {
        SendMessageW(window, WM_CLOSE, 0, 0);
      }
      return 0;
    case WM_CLOSE:
      EnableWindow(g_window, TRUE);  // before this window goes, or another program's comes to the front
      DestroyWindow(window);
      return 0;
    case WM_DESTROY: g_map = nullptr; return 0;
  }
  return DefWindowProcW(window, message, w, l);
}
void ShowButtons() {
  if (g_map) return;
  WNDCLASSEXW type{sizeof(type)};
  type.lpfnWndProc = MapProcedure;
  type.hInstance = GetModuleHandleW(nullptr);
  type.hIcon = LoadIconW(type.hInstance, MAKEINTRESOURCEW(1));
  type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  type.hbrBackground = g_back;
  type.lpszClassName = L"ThroneOfDarknessButtons";
  RegisterClassExW(&type);
  constexpr int half = (pad_button_count + 1) / 2, bottom = 20 + half * 34 + 12;
  const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
  RECT r{0, 0, S(740), S(bottom + 56)}, over;
  AdjustWindowRect(&r, style, FALSE);
  GetWindowRect(g_window, &over);
  const int width = r.right - r.left, height = r.bottom - r.top;
  g_map = CreateWindowExW(0, type.lpszClassName, L"Controller buttons", style, (over.left + over.right - width) / 2, std::max(0L, (over.top + over.bottom - height) / 2),
                          width, height, g_window, nullptr, type.hInstance, nullptr);
  if (!g_map) return;
  for (int b = 0; b < pad_button_count; ++b) {
    const int x = 24 + b / half * 364, y = 20 + b % half * 34;
    g_map_label[b] = Add(L"STATIC", L"", SS_CENTERIMAGE, x, y, 130, 26, 0, g_font, g_map);
    g_map_choice[b] = Add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, x + 132, y, 196, 400, kFirstButton + b, g_font, g_map);
    SetWindowTheme(g_map_choice[b], L"DarkMode_CFD", nullptr);
  }
  g_map_status = Add(L"STATIC", L"", 0, 24, bottom, 400, 44, 0, g_font, g_map);
  Add(L"BUTTON", L"Reset to default", BS_OWNERDRAW | WS_TABSTOP, 440, bottom, 150, 34, kReset, g_font, g_map);
  Add(L"BUTTON", L"Done", BS_OWNERDRAW | WS_TABSTOP, 602, bottom, 114, 34, IDOK, g_font, g_map);
  LoadButtons();
  NameButtons();
  ShowBound();
  SetWindowTextW(g_map_status, Wide(kButtonsHint).c_str());
  EnableWindow(g_window, FALSE);
  if (!_wgetenv(L"TOD_LAUNCHER_PICTURE")) ShowWindow(g_map, SW_SHOW);
  SetFocus(g_map_choice[0]);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  static wchar_t path[32768];
  GetModuleFileNameW(nullptr, path, 32768);
  g_root = g_data = fs::path(path).parent_path();
  // Started by RecompLauncher: everything goes there.
  if (const wchar_t* data = _wgetenv(L"RECOMPLAUNCHER_DATA"); data && fs::path(data).is_absolute()) g_data = data;
  g_game = g_data / L"Game";
  g_saves = g_data / L"userdata";
  SetEnvironmentVariableW(L"TOD_USER", g_saves.c_str());
  SetEnvironmentVariableW(L"TOD_LOG", (g_data / L"throne.log").c_str());
  SetEnvironmentVariableW(L"RC_ART", ArtFile().c_str());
  SetEnvironmentVariableW(L"TOD_PARENT", L"1");  // for the helpers
  g_model = g_root / L"model.bin";
  // --prepare --game=PATH [--art] imports, --play starts the imported game: both without this window.
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argc > 1 && !wcscmp(argv[1], L"--prepare")) {
    const wchar_t* game = L"";
    bool art = false;
    for (int i = 2; i < argc; ++i) {
      if (!wcsncmp(argv[i], L"--game=", 7)) game = argv[i] + 7;
      if (!wcscmp(argv[i], L"--art")) art = true;
    }
    return Prepare(game, art);
  }
  if (argc > 1 && !wcscmp(argv[1], L"--play") && Ready()) {
    const long code = Run(g_root / L"throne.exe", L"\"" + g_game.wstring() + L"\"", false);
    return code < 0 ? 1 : int(code);
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&controls);
  Gdiplus::GdiplusStartupInput input;
  ULONG_PTR gdiplus = 0;
  Gdiplus::GdiplusStartup(&gdiplus, &input, nullptr);
  HDC screen = GetDC(nullptr);
  g_scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0;
  ReleaseDC(nullptr, screen);

  g_back = CreateSolidBrush(kBackground);
  g_font = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  g_bold = CreateFontW(-S(17), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  g_header = Gdiplus::Image::FromFile((g_root / L"header.jpg").c_str());

  WNDCLASSEXW type{sizeof(type)};
  type.lpfnWndProc = Procedure;
  type.hInstance = instance;
  type.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  type.hbrBackground = g_back;
  type.lpszClassName = L"ThroneOfDarknessLauncher";
  RegisterClassExW(&type);

  int rows[2] = {0, 0};
  for (const Option& o : g_options) ++rows[o.column];
  const int bottom = 416 + 20 + 34 + std::max(rows[0], rows[1]) * 34 + 14;
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
  RECT r{0, 0, S(740), S(bottom + 60)};
  AdjustWindowRect(&r, style, FALSE);
  const int width = r.right - r.left, height = r.bottom - r.top;
  g_window = CreateWindowExW(WS_EX_ACCEPTFILES, type.lpszClassName, Wide(kName).c_str(), style,
                             (GetSystemMetrics(SM_CXSCREEN) - width) / 2, std::max(0, (GetSystemMetrics(SM_CYSCREEN) - height) / 2),
                             width, height, nullptr, nullptr, instance, nullptr);

  const wchar_t* titles[2] = {L"Display and controls", L"Graphics"};
  int y[2];
  for (int c = 0; c < 2; ++c) {
    Add(L"STATIC", titles[c], 0, 24 + c * 364, 436, 200, 26, 0, g_bold);
    y[c] = 470;
  }
  for (size_t i = 0; i < g_options.size(); ++i) {
    Option& o = g_options[i];
    const int x = 24 + o.column * 364;
    const bool pad = !std::strcmp(o.key, "controller");
    Add(L"STATIC", Wide(o.label).c_str(), SS_CENTERIMAGE, x, y[o.column], pad ? 76 : 150, 26, 0, g_font);
    o.control = Add(L"COMBOBOX", Wide(o.label).c_str(), CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, x + (pad ? 78 : 152), y[o.column], pad ? 164 : 176, 260,
                  kFirstOption + int(i), g_font);
    if (pad) {
      SendMessageW(HWND(o.control), CB_SETDROPPEDWIDTH, WPARAM(S(300)), 0);
      Add(L"BUTTON", L"Buttons…", BS_OWNERDRAW | WS_TABSTOP, x + 248, y[o.column], 80, 26, kButtons, g_font);
    }
    SetWindowTheme(HWND(o.control), L"DarkMode_CFD", nullptr);
    y[o.column] += 34;
  }
  g_status = Add(L"STATIC", L"", 0, 24, bottom + 2, 400, 44, 0, g_font);
  g_import = Add(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 440, bottom, 150, 34, kImport, g_font);
  g_play = Add(L"BUTTON", L"Play", BS_OWNERDRAW | WS_TABSTOP, 602, bottom, 114, 34, kPlay, g_font);

  CheckFiles();
  LoadSettings();
  ShowChoices();
  UpdateArt();
  WatchPads();
  Refresh();
  if (!_wgetenv(L"TOD_LAUNCHER_PICTURE")) ShowWindow(g_window, SW_SHOWNORMAL);
  SetFocus(g_ready ? g_play : g_import);
  if (const wchar_t* test_import = _wgetenv(L"TOD_LAUNCHER_IMPORT")) StartImport(test_import);
  if (_wgetenv(L"TOD_LAUNCHER_BUTTONS")) ShowButtons();
  if (_wgetenv(L"TOD_LAUNCHER_PICTURE")) SetTimer(g_window, 1, 1500, nullptr);
  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (!(g_map && IsDialogMessageW(g_map, &message)) && !IsDialogMessageW(g_window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  delete g_header;
  Gdiplus::GdiplusShutdown(gdiplus);
  return 0;
}
