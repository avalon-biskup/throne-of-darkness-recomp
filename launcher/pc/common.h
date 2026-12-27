// What the Windows and Linux launchers share (as launcher/mac): settings and the import of the player's own game. Text is UTF-8.
#pragma once
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../runtime/buttons.h"

namespace fs = std::filesystem;
using std::string;

inline const char kName[] = "Throne of Darkness";
// The program files the native code was translated from (GOG's release 1.2.18); any other release has other addresses.
inline const char* const kFiles[3][2] = {{"throne.exe", "8994ca44bf27fc8a6ac9c2b89cd2272856facc86"},
                                         {"hmg_kernel.dll", "bac45f023ca779206ad4ddfd9e077b25f7aabbfe"},
                                         {"hmg_sps_plus.dll", "e87e1385f055cce4aa2da6ab1418caf752ae5939"}};
inline constexpr int kAccentRGB[3] = {184, 41, 26}, kBackRGB[3] = {14, 11, 10};
inline fs::path g_data, g_game, g_saves;  // everything of the player's; the imported game; saves and settings
inline fs::path g_model;  // the network that draws the sharper interface, into g_data/art.pak
bool Unpack(const fs::path& setup, const fs::path& folder);  // GOG's installer, with innoextract: the installer itself never runs

// ------------------------------------------------------------------ settings
// userdata/settings.txt, "name=number" lines read by settings() in runtime/video.c. The notes are the same in launcher/mac/Settings.swift.
struct Choice {
  string label;
  int value;
  string text = {};  // written in the place of value
};
struct Option {
  string label;
  const char* key;
  const char* note;
  int column;
  std::vector<Choice> choices;
  int selected;  // at first: the choice on the first run
  void* control = nullptr;
};
inline std::vector<Option> g_options = {
    {"Aspect ratio", "wide", "The shape of the picture. 0: 4:3, as in 2001. 1: widescreen.", 0, {{"4:3", 0}, {"Widescreen", 1}}, 1},
    {"Mode", "fullscreen", "0: in a window. 1: full screen. Alt+Enter switches while you play.", 0, {{"Window", 0}, {"Full screen", 1}}, 0},
    {"Window size", "window", "The height of the window: 600, 720, 900, 1080 or 1440.", 0, {{"", 600}, {"", 720}, {"", 900}, {"", 1080}, {"", 1440}}, 1},
    {"Controller", "controller", "The controller the game uses. auto: the one you pressed last. 1 to 4: the first, second, third or fourth connected. Or the one picked in the launcher.", 0, {{"Automatic", 0, "auto"}}, 0},
    {"Smooth motion", "smooth", "Smooth motion between the game's own steps. 0: off. 1: on.", 1, {{"Off", 0}, {"On", 1}}, 1},
    {"Anti-aliasing", "antialias", "Softer edges. 0: off. 1: on.", 1, {{"Off", 0}, {"On", 1}}, 1},
    {"Redrawn interface", "art", "The interface, icons and faces redrawn at a higher resolution. 0: off. 1: on.", 1, {{"Off", 0}, {"On", 1}}, 1},
};
inline Option& Get(const char* key) {
  for (Option& o : g_options) {
    if (!std::strcmp(o.key, key)) return o;
  }
  return g_options[0];
}
inline int Value(const char* key) { return Get(key).choices[size_t(Get(key).selected)].value; }
inline void NameSizes() {
  for (Choice& c : Get("window").choices) c.label = std::to_string(Value("wide") ? c.value * 16 / 9 : c.value * 4 / 3) + " × " + std::to_string(c.value);
}
// The controllers there are, from "throne --pads": lines "ID#N NAME". A saved choice stays in the list while its controller is away.
inline std::vector<string> g_pads;
inline std::vector<int> g_kinds;  // whose names each one's buttons have: 0 Xbox, 1 PlayStation, 2 Nintendo (lines "+N")
inline void SetPads(const std::vector<string>& lines) {
  g_pads.clear();
  g_kinds.clear();
  for (const string& line : lines) {
    if (line[0] == '+' && !g_kinds.empty()) g_kinds.back() = std::clamp(std::atoi(line.c_str() + 1), 0, 2);
    else g_pads.push_back(line), g_kinds.push_back(0);
  }
}
inline string g_controller = "auto";
inline void NameControllers() {
  Option& o = Get("controller");
  o.choices = {{"Automatic", 0, "auto"}};
  o.selected = 0;
  auto id = [](const string& s) { return s.substr(0, s.find(' ')); };
  auto name = [](const string& s) { return s.find(' ') == string::npos ? string() : s.substr(s.find(' ') + 1); };
  for (const string& pad : g_pads) {
    const auto same = std::count_if(g_pads.begin(), g_pads.begin() + (&pad - g_pads.data()), [&](const string& p) { return name(p) == name(pad); });
    o.choices.push_back({name(pad) + (same ? " (" + std::to_string(same + 1) + ")" : ""), 0, pad});
  }
  if (g_controller == "auto") return;
  for (int by_name = 0; by_name < 2 && !o.selected; ++by_name) {
    for (int i = int(o.choices.size()) - 1; i > 0; --i) {
      const string& text = o.choices[size_t(i)].text;
      if (by_name ? !name(text).empty() && name(text) == name(g_controller) : id(text) == id(g_controller)) o.selected = i;
    }
  }
  if (o.selected) return;
  const string known = name(g_controller);
  o.choices.push_back({known.empty() ? "Controller " + g_controller : "Not connected: " + known, 0, g_controller});
  o.selected = int(o.choices.size()) - 1;
}
inline void LoadSettings() {
  std::ifstream file(g_saves / "settings.txt");
  for (string line; std::getline(file, line);) {
    const size_t eq = line.find('=');
    if (eq == string::npos) continue;
    if (line.substr(0, eq) == "controller") {
      g_controller = line.substr(eq + 1);
      while (!g_controller.empty() && std::isspace(static_cast<unsigned char>(g_controller.back()))) g_controller.pop_back();
      if (g_controller.empty()) g_controller = "auto";
      continue;
    }
    for (Option& o : g_options) {
      for (int i = 0; line.substr(0, eq) == o.key && i < int(o.choices.size()); ++i) {
        if (o.choices[size_t(i)].value == std::atoi(line.c_str() + eq + 1)) o.selected = i;
      }
    }
  }
  NameSizes();
  NameControllers();
}
inline bool SaveSettings() {
  g_controller = Get("controller").choices[size_t(Get("controller").selected)].text;
  std::error_code ec;
  fs::create_directories(g_saves, ec);
  const fs::path temporary = g_saves / "settings.new";
  {
    std::ofstream file(temporary, std::ios::trunc);
    file << "# Throne of Darkness: settings. The launcher writes this file; you can also change it by hand while the game is closed.\n";
    for (const Option& o : g_options) {
      const Choice& c = o.choices[size_t(o.selected)];
      file << "\n# " << o.note << "\n" << o.key << "=" << (c.text.empty() ? std::to_string(c.value) : c.text) << "\n";
    }
    if (!file.flush()) return false;
  }
  fs::rename(temporary, g_saves / "settings.txt", ec);
  return !ec;
}

// ------------------------------------------------------------------ the controller's buttons
// userdata/controller.txt, read by pad_init() in runtime/pad.c. The list is runtime/buttons.h.
inline std::vector<string> g_bound = std::vector<string>(pad_button_count);  // what each button does
inline int PadKind() {
  const string& chosen = Get("controller").choices[size_t(Get("controller").selected)].text;
  for (size_t i = 0; i < g_pads.size(); ++i) {
    if (chosen == "auto" || g_pads[i] == chosen) return g_kinds[i];
  }
  return 0;
}
inline string ButtonName(int button) { return pad_button_text(button, 2 + PadKind()); }
inline string Trim(const string& s) {
  const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == string::npos ? string() : s.substr(a, b - a + 1);
}
inline std::vector<string> ButtonLines() {
  std::vector<string> lines;
  std::ifstream file(g_saves / "controller.txt");
  for (string line; std::getline(file, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(line);
  }
  return lines;
}
// The button a line of the file is about; -1: none.
inline int ButtonOf(const string& line) {
  const size_t eq = line.find('=');
  if (eq == string::npos || line[0] == '#') return -1;
  for (int b = 0; b < pad_button_count; ++b) {
    if (Trim(line.substr(0, eq)) == pad_button_text(b, 0)) return b;
  }
  return -1;
}
inline void FirstButtons() {
  for (int b = 0; b < pad_button_count; ++b) g_bound[size_t(b)] = pad_button_text(b, 1);
}
inline void LoadButtons() {
  auto same = [](const string& a, const string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
  };
  FirstButtons();
  for (const string& line : ButtonLines()) {
    const int b = ButtonOf(line);
    if (b < 0) continue;
    string value = line.substr(line.find('=') + 1);
    value = Trim(value.substr(0, value.find('#')));
    if (value.empty()) continue;
    for (int a = 0; a < pad_action_count; ++a) {
      if (same(value, pad_action_text(a, 0))) value = pad_action_text(a, 0);
    }
    g_bound[size_t(b)] = value;
  }
}
// What one button's list offers; a key written into the file by hand stays in it.
inline std::vector<Choice> ButtonChoices(int button, int* selected) {
  std::vector<Choice> choices;
  *selected = -1;
  for (int a = 0; a < pad_action_count; ++a) {
    if (g_bound[size_t(button)] == pad_action_text(a, 0)) *selected = a;
    choices.push_back({pad_action_text(a, 1), 0, pad_action_text(a, 0)});
  }
  if (*selected < 0) {
    *selected = pad_action_count;
    choices.push_back({"Key: " + g_bound[size_t(button)], 0, g_bound[size_t(button)]});
  }
  return choices;
}
// Changes only the line of one button, or of all (-1).
inline bool SaveButtons(int button) {
  std::vector<string> lines = ButtonLines();
  for (int b = 0; b < pad_button_count; ++b) {
    if (button >= 0 && b != button) continue;
    const string now = string(pad_button_text(b, 0)) + "=" + g_bound[size_t(b)];
    bool there = false;
    for (string& line : lines) {
      if (ButtonOf(line) == b) line = now, there = true;
    }
    if (!there) lines.push_back(now);
  }
  std::error_code ec;
  fs::create_directories(g_saves, ec);
  const fs::path temporary = g_saves / "controller.new";
  {
    std::ofstream file(temporary, std::ios::trunc);
    for (const string& line : lines) file << line << "\n";
    if (!file.flush()) return false;
  }
  fs::rename(temporary, g_saves / "controller.txt", ec);
  return !ec;
}
inline const char kButtonsHint[] = "The left stick walks and the right stick moves the pointer. In menus, up and down go from button to button.";
inline const char kButtonsFailed[] = "Couldn’t save the buttons: is the folder read-only?";

// ------------------------------------------------------------------ files
inline string Sha1(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> d((std::istreambuf_iterator<char>(file)), {});
  uint32_t h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
  const uint64_t bits = uint64_t(d.size()) * 8;
  d.push_back(0x80);
  while (d.size() % 64 != 56) d.push_back(0);
  for (int i = 7; i >= 0; --i) d.push_back(uint8_t(bits >> (8 * i)));
  auto turn = [](uint32_t x, int n) { return x << n | x >> (32 - n); };
  for (size_t at = 0; at < d.size(); at += 64) {
    uint32_t w[80], v[5];
    for (size_t i = 0; i < 16; ++i) w[i] = uint32_t(d[at + 4 * i]) << 24 | uint32_t(d[at + 4 * i + 1]) << 16 | uint32_t(d[at + 4 * i + 2]) << 8 | d[at + 4 * i + 3];
    for (int i = 16; i < 80; ++i) w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::copy(h, h + 5, v);
    for (int i = 0; i < 80; ++i) {
      const uint32_t f = i < 20 ? (v[1] & v[2]) | (~v[1] & v[3]) : i >= 40 && i < 60 ? (v[1] & v[2]) | (v[1] & v[3]) | (v[2] & v[3]) : v[1] ^ v[2] ^ v[3];
      const uint32_t k[4] = {0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xca62c1d6}, t = turn(v[0], 5) + f + v[4] + k[i / 20] + w[i];
      v[4] = v[3], v[3] = v[2], v[2] = turn(v[1], 30), v[1] = v[0], v[0] = t;
    }
    for (int i = 0; i < 5; ++i) h[i] += v[i];
  }
  char text[41];
  for (int i = 0; i < 5; ++i) std::snprintf(text + 8 * i, 9, "%08x", unsigned(h[i]));
  return text;
}
inline string Name(const fs::path& path) {
  const auto s = path.filename().u8string();
  return string(s.begin(), s.end());
}
inline string Lower(string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}
// A file or folder of that name, whatever its capitals; empty if there is none.
inline fs::path Item(const fs::path& folder, const string& name) {
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    if (Lower(Name(it->path())) == name) return it->path();
  }
  return {};
}
// What is wrong with the game in a folder; empty: nothing.
inline string Fault(const fs::path& folder, const string& name) {
  for (const auto& [file, sum] : kFiles) {
    const fs::path path = Item(folder, file);
    if (path.empty()) return "HMG_KERNEL.dll or HMG_SPS_Plus.dll is missing from “" + name + "”. Copy the whole game.";
    if (Sha1(path) != sum) return "“" + name + "” is another version of the game. This app needs version 1.2.18 from GOG.";
  }
  const fs::path lots = Item(folder, "lotfiles");
  if (lots.empty() || Item(lots, "world.lot").empty() || Item(lots, "patch2.lot").empty()) return "Game archives are missing from “" + name + "”. Copy the whole game.";
  return {};
}
inline bool Ready() { return !Item(g_game, "throne.exe").empty() && Fault(g_game, "").empty(); }

// ------------------------------------------------------------------ import
// The nearest folder holding Throne.exe: the chosen one, or one a few levels inside it.
inline fs::path Find(const fs::path& source) {
  std::error_code ec;
  std::vector<fs::path> level{fs::is_directory(source, ec) ? source : source.parent_path()};
  size_t seen = 0;
  for (int depth = 0; depth < 4 && seen < 20000; ++depth) {
    for (const fs::path& folder : level) {
      if (!Item(folder, "throne.exe").empty()) return folder;
    }
    std::vector<fs::path> next;
    for (const fs::path& folder : level) {
      std::error_code skip;
      for (fs::directory_iterator it(folder, skip), end; !skip && it != end; it.increment(skip)) {
        std::error_code ignored;
        if (it->is_directory(ignored)) next.push_back(it->path());
      }
    }
    seen += next.size();
    level = std::move(next);
  }
  return {};
}
inline bool IsInstaller(const fs::path& path) {
  const string name = Lower(Name(path));
  return name.rfind("setup", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0;
}
// GOG's installer: the file itself, or one in the chosen folder.
inline fs::path Installer(const fs::path& source) {
  std::error_code ec;
  if (!fs::is_directory(source, ec)) return IsInstaller(source) ? source : fs::path();
  for (fs::directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
    if (IsInstaller(it->path())) return it->path();
  }
  return {};
}
// Works next to the game first, so a failed import never touches a working one. Only reads what was chosen.
// Returns what went wrong, or nothing; `wrong` tells that the chosen file or folder is at fault.
inline string Import(const fs::path& source, bool* wrong = nullptr) {
  auto refuse = [&](const string& why) { if (wrong) *wrong = true; return why; };
  std::error_code ec, ignored;
  const fs::path staging = g_data / "import-temporary", old = g_data / "import-old", setup = Installer(source);
  fs::create_directories(g_data, ec);
  fs::remove_all(staging, ignored);
  struct Clean {
    fs::path folder;
    ~Clean() { std::error_code e; fs::remove_all(folder, e); }
  } clean{staging};
  fs::path ready;
  if (!setup.empty()) {
    fs::create_directories(staging, ec);
    if (ec || !Unpack(setup, staging)) return refuse("“" + Name(setup) + "” could not be unpacked. The download may be damaged, or the disk full.");
    ready = Find(staging);
    if (ready.empty()) return refuse("“" + Name(setup) + "” isn’t the Throne of Darkness installer.");
    if (string fault = Fault(ready, Name(setup)); !fault.empty()) return refuse(fault);
  } else {
    const fs::path game = Find(source);
    if (game.empty()) return refuse("No game there. Choose GOG’s installer (setup_throne_of_darkness….exe) or Throne.exe in the installed game’s folder.");
    if (string fault = Fault(game, Name(game)); !fault.empty()) return refuse(fault);
    if (fs::equivalent(game, g_game, ignored)) return {};
    fs::copy(fs::canonical(game, ignored), staging, fs::copy_options::recursive, ec);
    if (ec) return "Couldn’t copy the game files. Is there enough free space?";
    ready = staging;
  }
  fs::remove_all(old, ignored);
  ec.clear();
  if (fs::exists(fs::symlink_status(g_game, ignored))) fs::rename(g_game, old, ec);
  if (!ec) fs::rename(ready, g_game, ec);
  if (ec) {
    if (!fs::exists(g_game, ignored)) fs::rename(old, g_game, ignored);
    return "Couldn’t put the game files in place: is the folder read-only?";
  }
  fs::remove_all(old, ignored);
  return {};
}
// ------------------------------------------------------------------ helpers
// The game program with --art or --pads, in the background. It ends by itself when its input closes, so also when the launcher ends.
struct Child {
  intptr_t input = -1, output = -1, process = -1;
};
bool Open(Child& child, const std::vector<string>& arguments);  // these four are each launcher's own
int ReadSome(Child& child, char* to, int size);                 // 0 or less: the end
void CloseInput(Child& child);
int Wait(Child& child);  // its exit code; frees the rest
class Helper {
 public:
  // `line` and `end` are called on another thread; `end` not after Stop.
  bool Start(const std::vector<string>& arguments, std::function<void(string)> line, std::function<void(int)> end) {
    Stop();
    child_ = {};
    stopped_ = false;
    if (!Open(child_, arguments)) return false;
    thread_ = std::thread([this, line = std::move(line), end = std::move(end)] {
      string text;
      char some[512];
      for (int n; (n = ReadSome(child_, some, sizeof(some))) > 0;) {
        text.append(some, size_t(n));
        for (size_t at; (at = text.find('\n')) != string::npos; text.erase(0, at + 1)) {
          string one = text.substr(0, at);
          if (!one.empty() && one.back() == '\r') one.pop_back();
          if (!stopped_) line(one);
        }
      }
      const int code = Wait(child_);
      if (!stopped_) end(code);
    });
    return true;
  }
  void Stop() {
    if (!thread_.joinable()) return;
    stopped_ = true;
    CloseInput(child_);
    thread_.join();
  }
  ~Helper() { Stop(); }

 private:
  Child child_;
  std::thread thread_;
  std::atomic<bool> stopped_ = false;
};
inline string Utf8(const fs::path& path) {
  const auto s = path.u8string();
  return string(s.begin(), s.end());
}
inline fs::path ArtFile() { return g_data / "art.pak"; }
inline bool ArtReady() {
  std::error_code ec;
  return fs::exists(ArtFile(), ec);
}
inline std::vector<string> ArtArguments() { return {"--art", Utf8(g_game), Utf8(ArtFile()), Utf8(g_model)}; }
// "progress 0.42 text": the number; -1: another line, which says what is wrong.
inline double Progress(const string& line) { return line.rfind("progress ", 0) == 0 ? std::atof(line.c_str() + 9) : -1; }

// The sharper interface, drawn while the launcher's window is open; the game uses what there is.
struct Art {
  bool drawing = false, failed = false;
  double progress = 0;
  bool Unfinished() const { return Value("art") && !failed && !ArtReady(); }
  string Status() const {
    if (!drawing) return "Ready to play";
    char text[160];
    std::snprintf(text, sizeof(text), "Ready to play. Drawing the sharper interface: %d %%. It goes on while this window is open.", int(progress * 100));
    return text;
  }
};
inline const char kArtFailed[] = "The sharper interface can’t be drawn on this computer; the game shows its original one. ";

inline const char kImportHint[] = "Import GOG’s Throne of Darkness (version 1.2.18) to play.";

// ------------------------------------------------------------------ RecompLauncher (https://recomplauncher.com)
inline uintmax_t Size(const fs::path& path) {
  std::error_code ec, skip;
  if (!fs::is_directory(path, ec)) return fs::exists(path, ec) ? fs::file_size(path, ec) : 0;
  uintmax_t sum = 0;
  for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
    if (it->is_regular_file(skip)) sum += it->file_size(skip);
  }
  return sum;
}
// --prepare --game=PATH [--art]: the import without a window, with its progress on stdout; --art draws the sharper interface as well.
// Returns the exit code.
inline int Prepare(const fs::path& source, bool art) {
  auto say = [](const string& line) { std::printf("%s\n", line.c_str()); std::fflush(stdout); };
  std::error_code ec, ignored;
  const fs::path staging = g_data / "import-temporary", old = g_data / "import-old", mark = g_game / "imported.txt";
  // What a cancelled run left behind.
  if (!fs::exists(g_game, ignored) && fs::exists(old, ignored)) fs::rename(old, g_game, ignored);
  fs::remove_all(staging, ignored);
  fs::remove_all(old, ignored);
  auto finish = [&](const char* text) {
    std::ofstream(mark) << "1.2.18\n";
    if (!fs::exists(mark, ignored)) return say("Couldn’t write in the game’s folder: is it read-only?"), 1;
    if (art && !ArtReady()) {
      Helper helper;
      std::atomic<int> code = -2;
      string reason;
      const bool started = helper.Start(ArtArguments(), [&](string line) {
        const double p = Progress(line);
        if (p < 0) reason = line;
        else if (p < 1) { char now[80]; std::snprintf(now, sizeof(now), "progress %.3f Drawing the sharper interface", 0.1 + 0.9 * p); say(now); }
      }, [&](int c) { code = c; });
      while (started && code == -2) std::this_thread::sleep_for(std::chrono::milliseconds(100));
      helper.Stop();
      if (!ArtReady()) say(kArtFailed + reason);  // the game itself is ready
    }
    return say(string("progress 1 ") + text), 0;
  };
  if (Ready()) return finish("Already built");
  if (source.empty()) return say("The imported game files are missing or damaged. Pick your copy of the game again."), 1;
  if (!fs::exists(source, ec)) return say("wrong-input game That file or folder is no longer there."), 1;
  say("progress 0 Reading your copy");
  const fs::path setup = Installer(source);
  const uintmax_t size = std::max<uintmax_t>(1, Size(setup.empty() ? Find(source) : setup)), need = size + size / 8;
  fs::create_directories(g_data, ec);
  if (const fs::space_info disk = fs::space(g_data, ec); !ec && disk.available < need) {
    return say("Not enough free space: the import needs " + std::to_string(need / 1000000 + 1) + " MB."), 1;
  }
  std::atomic<bool> done = false;
  std::thread watch([&] {
    for (int tick = 1; !done; ++tick) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (tick % 10 || done) continue;
      char line[80];
      std::snprintf(line, sizeof(line), "progress %.3f Copying the game files", (art ? 0.1 : 1) * std::min(0.98, double(Size(staging)) / double(size)));
      say(line);
    }
  });
  bool wrong = false;
  const string error = Import(source, &wrong);
  done = true;
  watch.join();
  if (error.empty()) return finish("Ready to play");
  return say((wrong ? "wrong-input game " : "") + error), 1;
}
