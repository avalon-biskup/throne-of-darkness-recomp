// The launcher on Linux: same design as launcher/mac; settings and import are in launcher/pc/common.h.
// It is the AppImage's AppRun. With arguments (--play for none), the game starts at once; --prepare --game=PATH [--art] only imports.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "../pc/common.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace {

fs::path UserFolder(const char* variable, const char* otherwise) {
  if (const char* set = std::getenv(variable); set && *set == '/') return set;
  const char* home = std::getenv("HOME");
  return fs::path(home ? home : ".") / otherwise;
}
constexpr float kHeaderFade = 90;
fs::path g_app, g_beside;

// Runs a program to its end, with its messages in a file. Returns its exit code, or -1.
int Run(const std::vector<string>& command, const fs::path& log) {
  std::vector<char*> arguments;
  for (const string& s : command) arguments.push_back(const_cast<char*>(s.c_str()));
  arguments.push_back(nullptr);
  posix_spawn_file_actions_t files;
  posix_spawn_file_actions_init(&files);
  posix_spawn_file_actions_addopen(&files, 2, log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  pid_t child = 0;
  const int failed = posix_spawn(&child, arguments[0], &files, nullptr, arguments.data(), environ);
  posix_spawn_file_actions_destroy(&files);
  int status = 0;
  if (failed || waitpid(child, &status, 0) != child) return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
string Program(const char* name) { return (g_app / "usr/bin" / name).string(); }

}  // namespace
bool Unpack(const fs::path& setup, const fs::path& folder) {
  return Run({Program("innoextract"), "--silent", "--include", "app", "--output-dir", folder.string(), setup.string()}, "/dev/null") == 0;
}
bool Open(Child& child, const std::vector<string>& arguments) {
  const string program = Program("throne");
  std::vector<char*> list{const_cast<char*>(program.c_str())};
  for (const string& s : arguments) list.push_back(const_cast<char*>(s.c_str()));
  list.push_back(nullptr);
  int in[2], out[2];
  if (pipe2(in, O_CLOEXEC)) return false;
  if (pipe2(out, O_CLOEXEC)) return close(in[0]), close(in[1]), false;
  posix_spawn_file_actions_t files;
  posix_spawn_file_actions_init(&files);
  posix_spawn_file_actions_adddup2(&files, in[0], 0);
  posix_spawn_file_actions_adddup2(&files, out[1], 1);
  pid_t pid = 0;
  const int failed = posix_spawn(&pid, program.c_str(), &files, nullptr, list.data(), environ);
  posix_spawn_file_actions_destroy(&files);
  close(in[0]);
  close(out[1]);
  if (failed) return close(in[1]), close(out[0]), false;
  child = {in[1], out[0], pid};
  return true;
}
int ReadSome(Child& child, char* to, int size) { return int(read(int(child.output), to, size_t(size))); }
void CloseInput(Child& child) {
  if (const intptr_t input = std::exchange(child.input, -1); input != -1) close(int(input));
}
int Wait(Child& child) {
  int status = 0;
  const bool ended = waitpid(pid_t(child.process), &status, 0) == child.process;
  close(int(child.output));
  return ended && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
namespace {

// ------------------------------------------------------------------ window
SDL_Window* g_window;
SDL_Renderer* g_renderer;
bool g_busy = false, g_ready = false, g_playing = false, g_mapping = false;  // g_mapping: the page with the controller's buttons is open
string g_message, g_art_reason;
Helper g_art_helper, g_pad_helper;
Art g_art;
// What other threads (import, the game, the file dialog) report to the window.
std::mutex g_mutex;
std::optional<string> g_import_result, g_chosen, g_dialog_error;
std::optional<int> g_game_code, g_art_code;
std::optional<double> g_art_progress;
std::optional<std::vector<string>> g_new_pads;

void Wake() {
  SDL_Event event{};
  event.type = SDL_EVENT_USER;
  SDL_PushEvent(&event);
}
template <typename T>
void Report(std::optional<T>& slot, T value) {
  {
    std::lock_guard lock(g_mutex);
    slot = std::move(value);
  }
  Wake();
}
template <typename T>
std::optional<T> Take(std::optional<T>& slot) {
  std::lock_guard lock(g_mutex);
  return std::exchange(slot, std::nullopt);
}

// Draws the sharper interface when it is wanted and not there yet; stops otherwise.
void UpdateArt() {
  const bool wanted = g_ready && !g_busy && !g_playing && g_art.Unfinished();
  if (wanted == g_art.drawing) return;
  g_art.drawing = false;
  g_art_helper.Stop();
  Take(g_art_code);
  if (!wanted) return;
  g_art.drawing = g_art_helper.Start(ArtArguments(), [](string line) {
    if (const double p = Progress(line); p >= 0) return Report(g_art_progress, p);
    std::lock_guard lock(g_mutex);
    g_art_reason = line;
  }, [](int code) { Report(g_art_code, code); });
}
void WatchPads() {
  g_pad_helper.Start({"--pads"}, [list = std::vector<string>()](string line) mutable {
    if (line == ".") Report(g_new_pads, std::exchange(list, {}));
    else list.push_back(line);
  }, [](int) {});
}

void StartImport(const string& source) {
  if (source.empty() || g_busy || g_playing) return;
  g_busy = true;
  UpdateArt();
  g_message.clear();
  std::thread([source] { Report(g_import_result, Import(source)); }).detach();
}

void SDLCALL Chosen(void*, const char* const* files, int) {
  if (!files) Report(g_dialog_error, string("No file chooser found. Drop GOG’s installer or the game’s folder on this window instead."));
  else if (*files) Report(g_chosen, string(*files));
}

void Play() {
  if (!g_ready || g_busy || g_playing) return;
  g_message.clear();
  if (!SaveSettings()) {
    g_message = "Couldn’t save the settings in " + g_data.string() + ".";
    return;
  }
  g_playing = true;
  UpdateArt();  // the graphics card is the game's now
  g_pad_helper.Stop();
  SDL_HideWindow(g_window);
  SDL_QuitSubSystem(SDL_INIT_GAMEPAD);  // the controller is the game's now
  std::thread([] { Report(g_game_code, Run({Program("throne"), g_game.string()}, g_data / "throne.log")); }).detach();
}

void CheckFiles() { g_ready = Ready(); }

ImU32 Accent(float brightness = 1) { return IM_COL32(int(float(kAccentRGB[0]) * brightness), int(float(kAccentRGB[1]) * brightness), int(float(kAccentRGB[2]) * brightness), 255); }
constexpr ImU32 kBackground = IM_COL32(kBackRGB[0], kBackRGB[1], kBackRGB[2], 255), kClear = IM_COL32(kBackRGB[0], kBackRGB[1], kBackRGB[2], 0);

SDL_Texture* LoadPicture(const fs::path& path, float* w, float* h) {
  int width = 0, height = 0;
  stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, nullptr, 4);
  if (!pixels) return nullptr;
  SDL_Surface* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4);
  SDL_Texture* texture = SDL_CreateTextureFromSurface(g_renderer, surface);
  SDL_DestroySurface(surface);
  stbi_image_free(pixels);
  *w = float(width);
  *h = float(height);
  return texture;
}

bool Button(const char* label, ImVec2 position, ImVec2 size, bool enabled, bool main) {
  const ImU32 fill = main ? Accent() : IM_COL32(66, 64, 82, 255);
  ImGui::SetCursorPos(position);
  ImGui::BeginDisabled(!enabled);
  ImGui::PushStyleColor(ImGuiCol_Button, enabled ? fill : IM_COL32(48, 46, 60, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, main ? Accent(0.9f) : IM_COL32(80, 78, 98, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, main ? Accent(0.75f) : IM_COL32(50, 48, 62, 255));
  const bool pressed = ImGui::Button(label, size);
  ImGui::PopStyleColor(3);
  ImGui::EndDisabled();
  return pressed;
}

constexpr float kWidth = 740, kPicture = 416;
int Rows() {
  int rows[2] = {0, 0};
  for (const Option& o : g_options) ++rows[o.column];
  return std::max(rows[0], rows[1]);
}
// The controller's buttons, in the place of everything else.
void DrawButtons(float s, ImFont* font) {
  constexpr int half = (pad_button_count + 1) / 2;
  static bool failed;
  ImGui::PushFont(font, 18 * s);
  ImGui::SetCursorPos({24 * s, 24 * s});
  ImGui::TextUnformatted("Controller buttons");
  ImGui::PopFont();
  for (int b = 0; b < pad_button_count; ++b) {
    const float x = 24 + float(b / half) * 364, line = 74 + float(b % half) * 44;
    ImGui::SetCursorPos({x * s, (line + 5) * s});
    ImGui::TextUnformatted(ButtonName(b).c_str());
    ImGui::SetCursorPos({(x + 132) * s, line * s});
    ImGui::SetNextItemWidth(196 * s);
    int selected = 0;
    const std::vector<Choice> choices = ButtonChoices(b, &selected);
    if (ImGui::BeginCombo(("##button" + std::to_string(b)).c_str(), choices[size_t(selected)].label.c_str(), ImGuiComboFlags_HeightLarge)) {
      for (int i = 0; i < int(choices.size()); ++i) {
        if (ImGui::Selectable(choices[size_t(i)].label.c_str(), i == selected)) {
          g_bound[size_t(b)] = choices[size_t(i)].text;
          failed = !SaveButtons(b);
        }
        if (i == selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
  }
  const float bottom = 74 + half * 44 + 30;
  ImGui::SetCursorPos({24 * s, bottom * s});
  ImGui::PushTextWrapPos(420 * s);
  ImGui::TextUnformatted(failed ? kButtonsFailed : kButtonsHint);
  ImGui::PopTextWrapPos();
  if (Button("Reset to default", {440 * s, bottom * s}, {150 * s, 34 * s}, true, false)) {
    FirstButtons();
    failed = !SaveButtons(-1);
  }
  if (Button("Done", {602 * s, bottom * s}, {114 * s, 34 * s}, true, true) ||
      (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) g_mapping = failed = false;
}
float Bottom() { return kPicture + 20 + 34 + float(Rows()) * 34 + 14; }

void Draw(float s, SDL_Texture* picture, float picture_w, float picture_h, ImFont* font) {
  const ImGuiViewport* view = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(view->Pos);
  ImGui::SetNextWindowSize(view->Size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
  ImGui::Begin("launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar();
  if (g_mapping) {
    DrawButtons(s, font);
    ImGui::End();
    return;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float w = kWidth * s, h = kPicture * s, fade = kHeaderFade * s;
  if (picture) {  // fills the area, keeping the picture's proportions
    const float k = std::max(w / picture_w, h / picture_h), x = (picture_w - w / k) / 2 / picture_w, y = (picture_h - h / k) / 2 / picture_h;
    list->AddImage(ImTextureRef(picture), {0, 0}, {w, h}, {x, y}, {1 - x, 1 - y});
  }
  list->AddRectFilledMultiColor({0, h - fade}, {w, h + 1}, kClear, kClear, kBackground, kBackground);

  const char* titles[2] = {"Display and controls", "Graphics"};
  float y[2];
  for (int c = 0; c < 2; ++c) {
    ImGui::PushFont(font, 18 * s);
    ImGui::SetCursorPos({(24 + float(c) * 364) * s, (kPicture + 18) * s});
    ImGui::TextUnformatted(titles[c]);
    ImGui::PopFont();
    y[c] = kPicture + 54;
  }
  for (Option& o : g_options) {
    const float x = 24 + float(o.column) * 364, line = y[o.column];
    y[o.column] += 34;
    ImGui::SetCursorPos({x * s, (line + 5) * s});
    ImGui::TextUnformatted(o.label.c_str());
    const bool pad = !std::strcmp(o.key, "controller");
    ImGui::SetCursorPos({(x + (pad ? 78 : 152)) * s, line * s});
    ImGui::SetNextItemWidth((pad ? 160 : 176) * s);
    ImGui::BeginDisabled(g_busy || (!std::strcmp(o.key, "window") && Value("fullscreen")));
    if (ImGui::BeginCombo(("##" + o.label).c_str(), o.choices[size_t(o.selected)].label.c_str(), ImGuiComboFlags_HeightLargest)) {
      for (int i = 0; i < int(o.choices.size()); ++i) {
        if (ImGui::Selectable((o.choices[size_t(i)].label + "##" + std::to_string(i)).c_str(), i == o.selected)) {
          o.selected = i;
          NameSizes();
          UpdateArt();
          if (!SaveSettings()) g_message = "Couldn’t save the settings in " + g_data.string() + ".";
        }
        if (i == o.selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (pad && Button("Buttons…", {(x + 244) * s, line * s}, {84 * s, ImGui::GetFrameHeight()}, true, false)) {
      LoadButtons();
      g_mapping = true;
    }
  }

  const float bottom = Bottom();
  const string status = g_busy ? "Importing game files…" : !g_message.empty() ? g_message : g_ready ? g_art.Status() : kImportHint;
  ImGui::SetCursorPos({24 * s, (bottom + (g_message.empty() && !g_art.drawing ? 8 : 0)) * s});
  ImGui::PushTextWrapPos(428 * s);
  ImGui::PushStyleColor(ImGuiCol_Text, !g_busy && !g_message.empty() ? IM_COL32(255, 140, 115, 255) : IM_COL32(235, 235, 240, 255));
  ImGui::TextUnformatted(status.c_str());
  ImGui::PopStyleColor();
  ImGui::PopTextWrapPos();
  if (Button(g_ready ? "Replace files…" : "Import game files…", {440 * s, bottom * s}, {150 * s, 34 * s}, !g_busy, !g_ready)) {
    static const SDL_DialogFileFilter programs[] = {{"GOG installer or Throne.exe", "exe;EXE"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(Chosen, nullptr, g_window, programs, 2, g_beside.c_str(), false);
  }
  if (Button("Play", {602 * s, bottom * s}, {114 * s, 34 * s}, g_ready && !g_busy, g_ready)) Play();
  if (g_ready && ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
  ImGui::End();
}

void Style(float s) {
  ImGuiStyle& style = ImGui::GetStyle();
  style = ImGuiStyle();
  ImGui::StyleColorsDark();
  style.WindowPadding = {10, 8};
  style.WindowBorderSize = 0;
  style.FrameRounding = style.PopupRounding = 6;
  style.FramePadding = {9, 5};
  style.ItemSpacing = {8, 6};
  style.ScaleAllSizes(s);
  style.FontSizeBase = 15 * s;
  auto set = [&](ImGuiCol which, ImU32 colour) { style.Colors[which] = ImGui::ColorConvertU32ToFloat4(colour); };
  set(ImGuiCol_WindowBg, kBackground);
  set(ImGuiCol_PopupBg, IM_COL32(38, 37, 48, 255));
  set(ImGuiCol_FrameBg, IM_COL32(56, 54, 70, 255));
  set(ImGuiCol_FrameBgHovered, IM_COL32(70, 68, 86, 255));
  set(ImGuiCol_Button, IM_COL32(56, 54, 70, 255));
  set(ImGuiCol_ButtonHovered, IM_COL32(70, 68, 86, 255));
  set(ImGuiCol_Header, Accent(0.8f));
  set(ImGuiCol_HeaderHovered, Accent());
  set(ImGuiCol_HeaderActive, Accent(0.7f));
  set(ImGuiCol_NavCursor, IM_COL32(255, 255, 255, 200));
}

void SavePicture(const char* path) {  // TOD_LAUNCHER_PICTURE, for tests
  if (SDL_Surface* surface = SDL_RenderReadPixels(g_renderer, nullptr)) {
    SDL_SaveBMP(surface, path);
    SDL_DestroySurface(surface);
  }
}

}  // namespace

int main(int argc, char** argv) {
  g_app = fs::read_symlink("/proc/self/exe").parent_path();
  const char* launcher_data = std::getenv("RECOMPLAUNCHER_DATA");  // started by RecompLauncher: everything goes there
  if (launcher_data && *launcher_data != '/') launcher_data = nullptr;
  g_data = launcher_data ? fs::path(launcher_data) : UserFolder("XDG_DATA_HOME", ".local/share") / kName;
  g_game = g_data / "Game";
  g_saves = g_data / "userdata";
  if (const char* image = std::getenv("APPIMAGE")) g_beside = fs::path(image).parent_path();
  setenv("TOD_USER", g_saves.c_str(), launcher_data != nullptr);
  if (argc < 2 || !std::strncmp(argv[1], "--", 2)) setenv("TOD_LOG", (g_data / "throne.log").c_str(), 1);
  setenv("RC_ART", ArtFile().c_str(), 0);
  setenv("TOD_PARENT", "1", 1);  // for the helpers
  g_model = g_app / "usr/share/throne/model.bin";
  if (argc > 1 && !std::strcmp(argv[1], "--prepare")) {
    const char* game = "";
    bool art = false;
    for (int i = 2; i < argc; ++i) {
      if (!std::strncmp(argv[i], "--game=", 7)) game = argv[i] + 7;
      if (!std::strcmp(argv[i], "--art")) art = true;
    }
    return Prepare(game, art);
  }
  if (argc > 1) {
    const string game = Program("throne"), folder = g_game.string();
    const char* what = std::strcmp(argv[1], "--play") ? argv[1] : folder.c_str();
    execl(game.c_str(), game.c_str(), what, nullptr);
    std::perror(game.c_str());
    return 1;
  }

  SDL_SetHint(SDL_HINT_APP_ID, "throne");
  SDL_SetHint(SDL_HINT_APP_NAME, kName);
  SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");  // the click that activates the window counts too
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "%s: no screen to open a window on: %s\n", kName, SDL_GetError());
    return 1;
  }
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  LoadSettings();
  CheckFiles();

  const float height = Bottom() + 60;
  float content = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  if (content <= 0) content = 1;
  // On Wayland window sizes are already in scaled units; on X11 they are pixels.
  const string driver = SDL_GetCurrentVideoDriver();
  const float units = driver == "wayland" ? 1 : content;
  g_window = SDL_CreateWindow(kName, int(kWidth * units), int(height * units), SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
  g_renderer = g_window ? SDL_CreateRenderer(g_window, nullptr) : nullptr;
  if (g_window && !g_renderer) g_renderer = SDL_CreateRenderer(g_window, SDL_SOFTWARE_RENDERER);
  if (!g_renderer) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kName, SDL_GetError(), g_window);
    return 1;
  }
  SDL_SetRenderVSync(g_renderer, 1);
  int icon_w = 0, icon_h = 0;
  if (stbi_uc* icon = stbi_load((g_app / "throne.png").c_str(), &icon_w, &icon_h, nullptr, 4)) {
    SDL_Surface* surface = SDL_CreateSurfaceFrom(icon_w, icon_h, SDL_PIXELFORMAT_RGBA32, icon, icon_w * 4);
    SDL_SetWindowIcon(g_window, surface);
    SDL_DestroySurface(surface);
    stbi_image_free(icon);
  }
  float picture_w = 1, picture_h = 1;
  SDL_Texture* picture = LoadPicture(g_app / "usr/share/throne/header.jpg", &picture_w, &picture_h);

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  ImGui_ImplSDL3_InitForSDLRenderer(g_window, g_renderer);
  ImGui_ImplSDLRenderer3_Init(g_renderer);
  ImFont* font = io.Fonts->AddFontFromFileTTF((g_app / "usr/share/throne/Roboto-Medium.ttf").c_str());
  float styled = 0;
  SDL_ShowWindow(g_window);
  UpdateArt();
  WatchPads();

  const char* test_picture = std::getenv("TOD_LAUNCHER_PICTURE");
  if (std::getenv("TOD_LAUNCHER_BUTTONS")) LoadButtons(), g_mapping = true;  // for tests
  if (const char* test_import = std::getenv("TOD_LAUNCHER_IMPORT")) StartImport(test_import);
  for (int frames = 0, active = 0; ;) {
    SDL_Event event;
    bool any = active > 0 && !g_playing ? SDL_PollEvent(&event) : SDL_WaitEventTimeout(&event, 250);
    bool quit = false;
    for (; any; any = SDL_PollEvent(&event)) {
      active = 10;  // a few frames, so hover and menus settle
      if (g_playing) continue;
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) StartImport(event.drop.data);
      if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
    }
    if (quit && !g_busy) break;
    if (auto path = Take(g_chosen)) StartImport(*path);
    if (auto error = Take(g_dialog_error)) g_message = *error;
    if (auto result = Take(g_import_result)) {
      g_message = *result;
      g_busy = false;
      CheckFiles();
      LoadSettings();
      UpdateArt();
    }
    if (auto pads = Take(g_new_pads)) {
      SetPads(*pads);
      NameControllers();
    }
    if (auto progress = Take(g_art_progress)) g_art.progress = *progress;
    if (auto code = Take(g_art_code); code && g_art.drawing) {
      g_art.drawing = false;
      if (!ArtReady()) {
        g_art.failed = true;
        std::lock_guard lock(g_mutex);
        if (g_message.empty()) g_message = kArtFailed + g_art_reason;
      }
    }
    if (auto code = Take(g_game_code)) {
      if (*code == 0 && !g_art.Unfinished()) break;
      if (*code) g_message = "The game stopped unexpectedly. Its log is in " + g_data.string() + ".";
      g_playing = false;
      UpdateArt();
      WatchPads();
      SDL_InitSubSystem(SDL_INIT_GAMEPAD);
      SDL_ShowWindow(g_window);
      SDL_RaiseWindow(g_window);
    }
    if (g_playing) continue;
    --active;
    // The window's own units: what it was made with, whatever the screen's scale.
    int window_w = 0, window_h = 0;
    SDL_GetWindowSize(g_window, &window_w, &window_h);
    const float s = float(window_w) / kWidth;
    if (s != styled) Style(styled = s);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    Draw(s, picture, picture_w, picture_h, font);
    ImGui::Render();
    SDL_SetRenderScale(g_renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    const ImVec4 back = ImGui::ColorConvertU32ToFloat4(kBackground);
    SDL_SetRenderDrawColorFloat(g_renderer, back.x, back.y, back.z, 1);
    SDL_RenderClear(g_renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), g_renderer);
    if (test_picture && ++frames % 10 == 0) SavePicture(test_picture);
    SDL_RenderPresent(g_renderer);
  }
  g_art_helper.Stop();
  g_pad_helper.Stop();
  SDL_Quit();
  return 0;
}
