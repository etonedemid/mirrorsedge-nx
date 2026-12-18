// Mirror's Edge launcher: sets up the game's files from the player's disc image or extracted disc, then starts
// mirrorsedge-nx.nro, and updates itself from the repository's releases (update.cpp). SDL2, SDL2_image, SDL2_ttf and
// libcurl; the same code builds on Linux (a folder stands in for the SD card) to test it. Its romfs/ holds a screenshot
// of the port for the background, Xelu's button glyphs (CC0) and Fira Sans (SIL Open Font License), regular and
// semibold.
//
// Linux test options:
//   --sd DIR                 the folder that stands for sdmc:/
//   --script a,b,...         actions instead of keys: up, down, a, b, wait (one per frame; "wait": until the install,
//                            update check or download ends)
//   --shot FILE.bmp          writes the last frame and quits when the script is done
//   --size WxH               window size (1280x720 by default)
//   --romfs DIR              the pictures' folder (romfs/ by default: run it from launcher/)
//   --self FILE.nro          the NRO an update replaces (<sd>switch/mirrorsedge-launcher/mirrorsedge-launcher.nro)
//   --extract IMAGE... OUT   extracts a disc image (its parts in order) and quits
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "setup.h"
#include "update.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace {

// ---- Look -----------------------------------------------------------------------------------------------------------

struct Color {
  uint8_t r, g, b, a = 255;
};
// 1.5.0 (the owner: "remake how launcher looks"): light text on the screenshot, full screen and darkened.
constexpr Color kInk{236, 238, 241}, kDim{176, 182, 190}, kGrey{150, 156, 165}, kFaint{92, 98, 106},
    kRed{228, 46, 38}, kWhite{255, 255, 255}, kPaper{10, 11, 14}, kTrack{255, 255, 255, 46};

SDL_Renderer* g_ren = nullptr;
float g_scale = 1.0f;  // output pixels per layout pixel (the layout is 1280x720)
int g_out_w = 1280, g_out_h = 720;

void SetColor(Color c) { SDL_SetRenderDrawColor(g_ren, c.r, c.g, c.b, c.a); }

SDL_Vertex V(float x, float y, Color c) {
  return SDL_Vertex{{x * g_scale, y * g_scale}, {c.r, c.g, c.b, c.a}, {0, 0}};
}

// A filled quad, corners in order; each corner its own colour (gradients).
void Quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, Color c0, Color c1, Color c2,
          Color c3) {
  const SDL_Vertex v[4] = {V(x0, y0, c0), V(x1, y1, c1), V(x2, y2, c2), V(x3, y3, c3)};
  const int idx[6] = {0, 1, 2, 0, 2, 3};
  SDL_RenderGeometry(g_ren, nullptr, v, 4, idx, 6);
}
void Quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, Color c) {
  Quad(x0, y0, x1, y1, x2, y2, x3, y3, c, c, c, c);
}
void Rect(float x, float y, float w, float h, Color c) { Quad(x, y, x + w, y, x + w, y + h, x, y + h, c); }

void Circle(float cx, float cy, float r, Color c) {
  constexpr int n = 32;
  SDL_Vertex v[n + 1];
  int idx[n * 3];
  v[0] = V(cx, cy, c);
  for (int i = 0; i < n; ++i) {
    const float a = float(i) * 6.2831853f / n;
    v[i + 1] = V(cx + std::cos(a) * r, cy + std::sin(a) * r, c);
    idx[i * 3] = 0, idx[i * 3 + 1] = i + 1, idx[i * 3 + 2] = (i + 1) % n + 1;
  }
  SDL_RenderGeometry(g_ren, nullptr, v, n + 1, idx, n * 3);
}

// ---- Text -----------------------------------------------------------------------------------------------------------

// The faces (the owner: "change the font", "unitalize the title"): upright only.
enum Face { kRegular = 0, kBold = 1 };
std::vector<char> g_font_data[2];  // each face's file, read at the start (romfs is closed after that)
std::map<int, TTF_Font*> g_fonts;  // by pixel size * 4 + face

std::string g_romfs = "romfs/";  // romfs:/ on the Switch

bool LoadFonts() {
  const char* names[2] = {"Regular", "SemiBold"};
  for (int i = 0; i < 2; ++i) {
    const std::string path = g_romfs + "fonts/FiraSans-" + names[i] + ".ttf";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    g_font_data[i].resize(size_t(std::max(0L, std::ftell(f))));
    std::fseek(f, 0, SEEK_SET);
    const bool ok = std::fread(g_font_data[i].data(), 1, g_font_data[i].size(), f) == g_font_data[i].size();
    std::fclose(f);
    if (!ok) return false;
  }
  return true;
}

TTF_Font* Font(float size, int face) {
  const int px = std::max(6, int(std::lround(size * g_scale)));
  face = face ? kBold : kRegular;
  TTF_Font*& f = g_fonts[px * 4 + face];
  if (!f && !g_font_data[face].empty())
    f = TTF_OpenFontRW(SDL_RWFromConstMem(g_font_data[face].data(), int(g_font_data[face].size())), 1, px);
  return f;
}

struct Text {
  SDL_Texture* tex = nullptr;
  int w = 0, h = 0;
  uint64_t used = 0;
};
std::map<std::string, Text> g_texts;
uint64_t g_frame = 0;

void ClearText() {
  for (auto& [k, t] : g_texts) SDL_DestroyTexture(t.tex);
  g_texts.clear();
  for (auto& [k, f] : g_fonts) TTF_CloseFont(f);
  g_fonts.clear();
}

// Textures unused for two seconds go (the progress screen's numbers change every frame).
void TrimText() {
  for (auto it = g_texts.begin(); it != g_texts.end();) {
    if (g_frame - it->second.used > 120) {
      SDL_DestroyTexture(it->second.tex);
      it = g_texts.erase(it);
    } else {
      ++it;
    }
  }
}

const Text* GetText(const std::string& s, float size, int face, Color c, float wrap = 0) {
  if (s.empty()) return nullptr;
  char key[96];
  std::snprintf(key, sizeof(key), "%g|%d|%02x%02x%02x%02x|%g|", size, face, c.r, c.g, c.b, c.a, wrap);
  Text& t = g_texts[key + s];
  t.used = g_frame;
  if (t.tex) return &t;
  TTF_Font* f = Font(size, face);
  if (!f) return nullptr;
  const SDL_Color sc{c.r, c.g, c.b, 255};
  SDL_Surface* surf = wrap > 0 ? TTF_RenderUTF8_Blended_Wrapped(f, s.c_str(), sc, uint32_t(wrap * g_scale))
                               : TTF_RenderUTF8_Blended(f, s.c_str(), sc);
  if (!surf) return nullptr;
  t.tex = SDL_CreateTextureFromSurface(g_ren, surf);
  SDL_SetTextureAlphaMod(t.tex, c.a);
  t.w = surf->w, t.h = surf->h;
  SDL_FreeSurface(surf);
  return &t;
}

// Draws text with its top left at (x, y) in layout pixels; align 0 left, 1 centre, 2 right. Returns its width.
float Draw(const std::string& s, float x, float y, float size, int face, Color c, int align = 0, float wrap = 0) {
  const Text* t = GetText(s, size, face, c, wrap);
  if (!t) return 0;
  const float w = float(t->w) / g_scale;
  const SDL_FRect r{(x - (align == 1 ? w / 2 : align == 2 ? w : 0)) * g_scale, y * g_scale, float(t->w),
                    float(t->h)};
  SDL_RenderCopyF(g_ren, t->tex, nullptr, &r);
  return w;
}

// Letter-spaced capitals (headings, menus): glyph by glyph, `track` layout pixels between them, over a soft shadow
// as in the game's menus.
float DrawTracked(const std::string& s, float x, float y, float size, int face, Color c, float track) {
  float pen = x;
  TTF_Font* f = Font(size, face);
  for (char ch : s) {
    int adv = 0;
    if (f) TTF_GlyphMetrics(f, uint16_t((unsigned char)ch), nullptr, nullptr, nullptr, nullptr, &adv);
    if (ch != ' ') {
      Draw(std::string(1, ch), pen + size * 0.06f, y + size * 0.06f, size, face, {0, 0, 0, 56});
      Draw(std::string(1, ch), pen, y, size, face, c);
    }
    pen += float(adv) / g_scale + track;
  }
  return pen - x - track;
}

std::string Size(uint64_t b) {
  char s[32];
  if (b >= 1000000000ull) std::snprintf(s, sizeof(s), "%.1f GB", double(b) / 1e9);
  else std::snprintf(s, sizeof(s), "%.0f MB", double(b) / 1e6);
  return s;
}

// ---- Pictures ---------------------------------------------------------------------------------------------------------

SDL_Texture* g_shot = nullptr;   // the background screenshot: the city right of the panel, 570x720

std::map<std::string, SDL_Texture*> g_glyphs;  // Xelu's Switch buttons by name: A, B, Plus

SDL_Texture* LoadPicture(const std::string& name) {
  SDL_Texture* t = IMG_LoadTexture(g_ren, (g_romfs + name).c_str());
  if (!t) std::fprintf(stderr, "can't load %s: %s\n", name.c_str(), IMG_GetError());
  return t;
}

// The screenshot over the whole screen with dark fades over it (left for the menu, bottom for the button hints),
// drawn once per window size at twice the resolution.
SDL_Texture* g_bg = nullptr;
int g_bg_w = 0, g_bg_h = 0;

void DrawBackground() {
  if (g_bg && g_bg_w == g_out_w && g_bg_h == g_out_h) {
    SDL_RenderCopy(g_ren, g_bg, nullptr, nullptr);
    return;
  }
  if (g_bg) SDL_DestroyTexture(g_bg);
  g_bg_w = g_out_w, g_bg_h = g_out_h;
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
  g_bg = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, g_out_w * 2, g_out_h * 2);
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
  if (!g_bg) return;
  SDL_SetRenderTarget(g_ren, g_bg);
  const float keep = g_scale;
  g_scale *= 2;
  SetColor(kPaper);
  SDL_RenderClear(g_ren);
  if (g_shot) {
    // Cover 1280x720: the full width of the picture, a 16:9 band of it from 32 % of its height (the towers and
    // the rooftop, under the sky).
    int w = 0, h = 0;
    SDL_QueryTexture(g_shot, nullptr, nullptr, &w, &h);
    const int band = std::min(h, w * 9 / 16);
    const SDL_Rect src{0, std::min(h - band, h * 32 / 100), w, band};
    const SDL_FRect dst{0, 0, 1280 * g_scale, 720 * g_scale};
    SDL_RenderCopyF(g_ren, g_shot, &src, &dst);
  }
  const Color shade{8, 9, 12, 96}, dark{8, 9, 12, 228}, clear{8, 9, 12, 0}, foot{8, 9, 12, 210};
  Rect(0, 0, 1280, 720, shade);
  Quad(0, 0, 880, 0, 880, 720, 0, 720, dark, clear, clear, dark);
  Quad(0, 540, 1280, 540, 1280, 720, 0, 720, clear, clear, foot, foot);
  g_scale = keep;
  SDL_SetRenderTarget(g_ren, nullptr);
  SDL_RenderCopy(g_ren, g_bg, nullptr, nullptr);
}

// ---- Input ----------------------------------------------------------------------------------------------------------

enum Action { kNone, kUp, kDown, kAccept, kBack, kQuit };

// ---- Screens --------------------------------------------------------------------------------------------------------

enum class Screen { kStart, kMain, kSources, kConfirm, kWorking, kResult, kUpdating };

struct App {
  Paths paths;
  Installed installed;
  std::vector<Source> sources;
  int source = -1;  // the one being set up
  Install install;
  Screen screen = Screen::kMain;
  int row = 0;
  float bar_y = -1;  // the selection bar's place, eased toward the row
  bool full_ram = true;
  bool play = false, quit = false;
  std::string note;  // a line under the main menu
  std::string settings;    // launcher.ini
  bool autoplay = false;   // its autoplay
  std::string language;    // the game's (mirrorsedge.toml's language key; empty = System)
  uint32_t work_start = 0;  // the install's, the update's or the start screen's start
  Update update;
  Update game{Update::kGame};  // the game's build, from the latest release
  Update* running = nullptr;   // the update on the Updating screen
  std::string self;  // this NRO (the update goes over it)
  std::string next;  // the NRO hbloader starts when this one exits: the game, or this one after an update
};

struct Item {
  std::string label;
  bool enabled = true;
};

void Header(const std::string& title) { DrawTracked(title, 78, 76, 54, kBold, kInk, 1.5f); }

// The menu rows from y; the selected one in red (the owner: "highlight the text red instead of a line"). Returns the
// y below them.
float Menu(App& a, const std::vector<Item>& items, float y, float row_h = 58) {
  for (size_t i = 0; i < items.size(); ++i) {
    const bool sel = int(i) == a.row;
    const Color c = !items[i].enabled ? kFaint : sel ? kRed : kDim;
    DrawTracked(items[i].label, 84, y + float(i) * row_h + 8, 25, sel ? kBold : kRegular, c, 1.6f);
  }
  return y + float(items.size()) * row_h;
}

// A button hint: the button's glyph as it is, no white disc under it (the owner: "remove circles from glyphs"), then
// its action.
void Hint(float& x, float y, const char* button, const char* label) {
  if (SDL_Texture* t = g_glyphs[button]) {
    const SDL_FRect r{x * g_scale, (y - 3) * g_scale, 32 * g_scale, 32 * g_scale};
    SDL_RenderCopyF(g_ren, t, nullptr, &r);
  }
  x += 38;
  x += Draw(label, x, y + 1, 18, kRegular, kInk) + 30;
}

void Footer(const std::vector<std::pair<const char*, const char*>>& hints) {
  float x = 80;
  for (const auto& [b, l] : hints) Hint(x, 658, b, l);
}

// The launcher and the game update together (the owner: "launcher and game should be one update"): one row checks
// both, and A downloads the game's build first, then the launcher, which starts itself.
bool UpdateChecking(const App& a) {
  return a.update.state() == Update::kChecking || a.game.state() == Update::kChecking;
}
bool UpdateFound(const App& a) { return a.update.state() == Update::kFound || a.game.state() == Update::kFound; }

std::string UpdateLabel(const App& a) {
  return UpdateChecking(a) ? "CHECKING FOR UPDATES" : UpdateFound(a) ? "UPDATE" : "CHECK FOR UPDATES";
}

// The game's languages (the disc has these Coalesced.<lang>), as the language key writes them.
const char* const kLanguages[] = {"System", "English", "French", "German", "Italian", "Spanish", "Russian"};

std::string LanguageLabel(const App& a) {
  std::string name = a.language.empty() ? "System" : a.language;
  for (char& c : name) c = char(std::toupper((unsigned char)c));
  return "LANGUAGE: " + name;
}

std::vector<Item> MainItems(const App& a) {
  return {{"PLAY", a.installed.ready() && a.full_ram},
          {"SET UP GAME FILES"},
          {a.installed.on_nand ? "MOVE TO SD CARD" : "MOVE TO SYSTEM MEMORY", a.installed.ready()},
          {"AUTOPLAY"},
          {LanguageLabel(a)},
          {UpdateLabel(a), !UpdateChecking(a)},
          {"EXIT"}};
}
enum MainRow { kRowPlay, kRowSetUp, kRowMove, kRowAutoplay, kRowLanguage, kRowUpdate, kRowExit };
constexpr float kMainTop = 186, kMainRow = 44;

// mirrorsedge.toml's language = "..." (empty when it is not set).
std::string ReadLanguage(const std::string& toml) {
  FILE* f = std::fopen(toml.c_str(), "rb");
  if (!f) return "";
  std::string value;
  for (char line[512]; std::fgets(line, sizeof(line), f);) {
    if (line[0] == '[') break;  // past the top-level keys
    char v[64] = {};
    if (std::sscanf(line, " language = \"%63[^\"]\"", v) == 1) value = v;
  }
  std::fclose(f);
  return value == "System" ? "" : value;
}

// Sets language = "<value>" in mirrorsedge.toml: the line replaced, or added before the first [section].
bool WriteLanguage(const std::string& toml, const std::string& value) {
  std::string text, out;
  if (FILE* f = std::fopen(toml.c_str(), "rb")) {
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, n);
    std::fclose(f);
  }
  const std::string line = "language = \"" + (value.empty() ? std::string("System") : value) + "\"";
  bool done = false;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string l = text.substr(at, end - at);
    const size_t a = l.find_first_not_of(" \t");
    if (!done && a != std::string::npos && l[a] == '[') out += line + "\n", done = true;
    char v[64];
    if (!done && std::sscanf(l.c_str(), " language = \"%63[^\"]\"", v) == 1) l = line, done = true;
    out += l + (end < text.size() ? "\n" : "");
    at = end + 1;
  }
  if (!done) out += (out.empty() || out.back() == '\n' ? "" : "\n") + line + "\n";
  const std::string part = toml + ".new";
  FILE* f = std::fopen(part.c_str(), "wb");
  const bool wrote = f && std::fwrite(out.data(), 1, out.size(), f) == out.size();
  if (!f || std::fclose(f) != 0 || !wrote) return false;
  std::remove(toml.c_str());
  return std::rename(part.c_str(), toml.c_str()) == 0;
}

// launcher.ini beside the launcher: autoplay = true starts the game by itself when its files are ready.
bool ReadAutoplay(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  bool on = false;
  for (char line[256]; std::fgets(line, sizeof(line), f);) {
    std::string t;
    for (const char* c = line; *c; ++c)
      if (!std::isspace((unsigned char)*c)) t += *c;
    if (t == "autoplay=true") on = true;
    if (t == "autoplay=false") on = false;
  }
  std::fclose(f);
  return on;
}
bool WriteAutoplay(const std::string& path, bool on) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  std::fprintf(f,
               "# Mirror's Edge launcher. true: the game starts by itself when its files are ready; press B on "
               "the start screen to see the menu.\nautoplay = %s\n",
               on ? "true" : "false");
  return std::fclose(f) == 0;
}
const char* kAutoplayHelp =
    "Starts the game at once. Press B at start for this menu.";
// The start screen with autoplay: B in this time opens the menu. A button held from before the launcher starts
// is not reported to it, so the check is for a press.
constexpr uint32_t kStartMs = 1500;

void DrawStart(App& a) {
  Header("MIRROR'S EDGE");
  const float f = std::min(1.0f, float(SDL_GetTicks() - a.work_start) / float(kStartMs));
  Draw("Starting the game", 80, 200, 24, true, kInk);
  Rect(80, 250, 470, 6, kTrack);
  Rect(80, 250, 470 * f, 6, kRed);
  Footer({{"A", "Play now"}, {"B", "Menu"}});
}

std::vector<Item> SourceItems(const App& a) {
  std::vector<Item> items;
  for (const auto& s : a.sources) items.push_back({"", s.usable()});
  items.push_back({"SCAN AGAIN"});
  items.push_back({"BACK"});
  return items;
}

void Rescan(App& a) {
  a.installed = CheckInstalled(a.paths);
  a.sources = FindSources(a.paths);
}

std::string InstalledLine(const App& a) {
  if (a.installed.ready()) return a.installed.on_nand ? "Ready, in system memory" : "Ready";
  if (a.installed.xex == XexCheck::kMissing) return "Not set up";
  if (!a.installed.has_tdgame && a.installed.xex == XexCheck::kGood) return "No TdGame folder in game_root";
  return XexCheckText(a.installed.xex);
}

// A checkbox, its top left at (x, y): 26x26, a frame that fills red when on (the owner: "make autoplay toggle a
// checkbox that fills/unfills red").
void Checkbox(float x, float y, bool on, bool selected) {
  constexpr float s = 26, b = 3;
  const Color frame = on ? kRed : selected ? kWhite : kDim;
  Rect(x, y, s, b, frame);
  Rect(x, y + s - b, s, b, frame);
  Rect(x, y + b, b, s - 2 * b, frame);
  Rect(x + s - b, y + b, b, s - 2 * b, frame);
  if (on) Rect(x + b + 3, y + b + 3, s - 2 * b - 6, s - 2 * b - 6, kRed);
}

std::string UpdateLine(const App& a) {
  if (UpdateChecking(a)) return "Checking...";
  if (a.game.state() == Update::kFailed) return "Game update failed: " + a.game.message() + ".";
  if (a.update.state() == Update::kFailed) return "Launcher update failed: " + a.update.message() + ".";
  std::string found;
  if (a.game.state() == Update::kFound)
    found = "Game build " + a.game.version() + " (" + Size(a.game.total_bytes()) + ")";
  if (a.update.state() == Update::kFound)
    found += (found.empty() ? "Launcher " : ", launcher ") + a.update.version();
  if (!found.empty()) return found + ".";
  return std::string("Up to date. Launcher ") + LAUNCHER_VERSION +
         (a.game.version().empty() ? "" : ", game build " + a.game.version()) + ".";
}

std::string MoveLine(const App& a) {
  const std::string& dir = a.installed.on_nand ? a.paths.game_dir : a.paths.nand_dir;
  uint64_t free = FreeBytes(dir);
  if (free == UINT64_MAX) free = FreeBytes(dir.substr(0, dir.find('/') + 1));  // no folder there yet: the drive's
  const std::string room = free == UINT64_MAX ? "" : " " + Size(free) + " free.";
  return a.installed.on_nand ? "Back to the SD card." + room : "Needs about 6 GB." + room;
}

void DrawMain(App& a) {
  Header("MIRROR'S EDGE");
  const auto items = MainItems(a);
  const float y = Menu(a, items, kMainTop, kMainRow);
  Checkbox(468, kMainTop + kMainRow * kRowAutoplay + 7, a.autoplay, a.row == kRowAutoplay);
  float ty = y + 26;
  Circle(88, ty + 11, 6, a.installed.ready() ? Color{46, 160, 90} : kRed);
  const std::string line = InstalledLine(a);
  Draw(line, 104, ty, 19, false, kInk, 0, 470);
  const Text* t = GetText(line, 19, false, kInk, 470);
  ty += (t ? float(t->h) / g_scale : 24) + 12;
  if (!a.full_ram)
    Draw("Needs full memory: open it from a game while holding R.",
         80, ty, 18, false, kRed, 0, 480);
  else if (const std::string note = a.row == kRowAutoplay && a.note.empty() ? kAutoplayHelp
                                    : a.row == kRowUpdate                  ? UpdateLine(a)
                                    : a.row == kRowMove && a.note.empty()  ? MoveLine(a)
                                                                           : a.note;
           !note.empty())
    Draw(note, 80, ty, 18, false, kGrey, 0, 480);
  Footer({{"A", "Select"}, {"Plus", "Exit"}});
}

void DrawSources(App& a) {
  Header("GAME FILES");
  float y = 190;
  if (a.sources.empty()) {
    const std::pair<const char*, Color> help[] = {
        {"No disc found. Copy one to the SD card, then scan again:", kInk},
        {"- an image: switch/mirrorsedge-nx/<name>.iso (split on FAT32: .iso.1, .iso.2 ...)", kGrey},
        {"- a folder with default.xex and TdGame, there or in the SD root", kGrey}};
    for (const auto& [text, color] : help) {
      Draw(text, 80, y, 18, false, color, 0, 490);
      const Text* t = GetText(text, 18, false, color, 490);
      y += (t ? float(t->h) / g_scale : 0) + 10;
    }
    y += 24;
  }
  const auto items = SourceItems(a);
  const float row_h = 58;
  const float top = y;
  // Source rows: name and a second line on what it is; the selected one's name in red.
  for (size_t i = 0; i < items.size(); ++i) {
    const bool sel = int(i) == a.row;
    const float ry = top + float(i) * row_h;
    if (i < a.sources.size()) {
      const Source& s = a.sources[i];
      std::string name = s.name;
      if (name.size() > 34) name = name.substr(0, 31) + "...";
      Draw(name, 84, ry + 5, 20, true, sel ? kRed : s.usable() ? kInk : kFaint);
      std::string what = (s.kind == Source::kImage ? "Image in " : "Folder in ") + s.where;
      if (!s.error.empty()) what += " - " + s.error;
      else if (s.xex != XexCheck::kGood) what += std::string(" - ") + XexCheckText(s.xex);
      else if (s.kind == Source::kImage) what += ", " + Size(s.bytes);
      if (what.size() > 70) what = what.substr(0, 67) + "...";
      Draw(what, 84, ry + 30, 15, false, sel ? kInk : kGrey);
    } else {
      DrawTracked(items[i].label, 84, ry + 12, 25, sel ? kBold : kRegular, sel ? kRed : kDim, 1.6f);
    }
  }
  Footer({{"A", "Select"}, {"B", "Back"}});
}

void DrawConfirm(App& a) {
  const Source& s = a.sources[size_t(a.source)];
  Header(s.kind == Source::kImage ? "EXTRACT" : "MOVE");
  float y = 196;
  Draw(s.name, 80, y, 21, true, kInk);
  y += 40;
  std::string body;
  if (s.kind == Source::kImage) {
    const uint64_t free = FreeBytes(a.paths.game_dir);
    body = std::to_string(s.files) + " files, " + Size(s.bytes) +
           (free != UINT64_MAX ? " (" + Size(free) + " free)" : std::string()) + ". A few minutes; keep the console awake.";
  } else {
    body = "Moved into game_root at once, nothing copied.";
  }
  if (Installed i = CheckInstalled(a.paths); i.xex != XexCheck::kMissing || i.has_tdgame)
    body += " The old game_root becomes game_root.old.";
  Draw(body, 80, y, 19, false, kInk, 0, 480);
  Menu(a, {{s.kind == Source::kImage ? "EXTRACT" : "MOVE"}, {"BACK"}}, 430);
  Footer({{"A", "Select"}, {"B", "Back"}});
}

// A progress screen: percent, bar, what is being done, the amount and the time left.
void DrawProgress(App& a, const char* title, uint64_t done, uint64_t total, std::string cur) {
  Header(title);
  total = std::max<uint64_t>(1, total);
  const float f = std::min(1.0f, float(double(done) / double(total)));
  char pct[16];
  std::snprintf(pct, sizeof(pct), "%d%%", int(f * 100));
  Draw(pct, 76, 200, 96, true, kInk);
  Rect(80, 330, 470, 6, kTrack);
  Rect(80, 330, 470 * f, 6, kRed);
  if (cur.size() > 52) cur = "..." + cur.substr(cur.size() - 49);
  Draw(cur.empty() ? "Checking files..." : cur, 80, 352, 17, false, kGrey);
  const float secs = float(SDL_GetTicks() - a.work_start) / 1000.0f;
  char line[128];
  if (secs > 2 && done > 0) {
    const double rate = double(done) / secs;
    const int left = int(double(total - std::min(done, total)) / rate);
    std::snprintf(line, sizeof(line), "%s of %s  -  %.0f MB/s  -  %d:%02d left", Size(done).c_str(),
                  Size(total).c_str(), rate / 1e6, left / 60, left % 60);
  } else {
    std::snprintf(line, sizeof(line), "%s of %s", Size(done).c_str(), Size(total).c_str());
  }
  Draw(line, 80, 384, 19, false, kInk);
  Footer({{"B", "Stop"}});
}

void DrawWorking(App& a) {
  DrawProgress(a, a.install.moving() ? "MOVING" : "SETTING UP", a.install.done_bytes(), a.install.total_bytes(), a.install.current());
}

void DrawUpdating(App& a) {
  const Update& u = *a.running;
  DrawProgress(a, "UPDATING", u.done_bytes(), u.total_bytes(),
               (&u == &a.game ? "Game build " : "Launcher ") + u.version());
}

void DrawResult(App& a) {
  const bool ok = a.install.ok();
  Header(ok ? "READY TO RUN" : a.install.moving() ? "MOVE STOPPED" : "SETUP STOPPED");
  Draw(a.install.message(), 80, 200, 20, false, ok ? kInk : kRed, 0, 480);
  Menu(a, {{"PLAY", ok && a.full_ram}, {"BACK TO MENU"}}, 330);
  Footer({{"A", "Select"}});
}

// One action on the current screen.
void Act(App& a, Action act) {
  if (act == kNone) return;
  if (act == kQuit && a.screen != Screen::kWorking && a.screen != Screen::kUpdating) {
    a.quit = true;
    return;
  }
  if (a.screen == Screen::kStart) {
    if (act == kAccept) a.play = true;
    if (act == kBack) a.screen = Screen::kMain;
    return;
  }
  if (a.screen == Screen::kUpdating) {
    if (act == kBack) a.running->Stop();
    return;
  }
  std::vector<Item> items;
  switch (a.screen) {
    case Screen::kStart: case Screen::kUpdating: return;
    case Screen::kMain: items = MainItems(a); break;
    case Screen::kSources: items = SourceItems(a); break;
    case Screen::kConfirm: items = {{"GO"}, {"BACK"}}; break;
    case Screen::kResult: items = {{"PLAY", a.install.ok() && a.full_ram}, {"BACK"}}; break;
    case Screen::kWorking:
      if (act == kBack) a.install.Cancel();
      return;
  }
  const int n = int(items.size());
  auto go = [&](Screen s, int row) {
    a.screen = s, a.row = row, a.bar_y = -1;
  };
  if (act == kUp || act == kDown) {
    const int step = act == kUp ? -1 : 1;
    for (int i = 1; i <= n; ++i) {  // skips rows that can't be chosen
      const int r = ((a.row + step * i) % n + n) % n;
      if (items[size_t(r)].enabled) {
        a.row = r;
        break;
      }
    }
    return;
  }
  if (act == kBack) {
    if (a.screen == Screen::kSources || a.screen == Screen::kResult)
      go(Screen::kMain, a.installed.ready() ? kRowPlay : kRowSetUp);
    if (a.screen == Screen::kConfirm) go(Screen::kSources, a.source);
    return;
  }
  if (!items[size_t(a.row)].enabled) return;
  switch (a.screen) {
    case Screen::kMain:
      if (a.row == kRowPlay) a.play = true;
      if (a.row == kRowSetUp) {
        Rescan(a);
        int first = 0;
        while (first < int(a.sources.size()) && !a.sources[size_t(first)].usable()) ++first;
        go(Screen::kSources, first);
      }
      if (a.row == kRowMove) {
        a.note.clear();
        a.install.StartMove(a.paths, !a.installed.on_nand);
        a.work_start = SDL_GetTicks();
        go(Screen::kWorking, 0);
      }
      if (a.row == kRowAutoplay) {
        a.autoplay = !a.autoplay;
        a.note.clear();
        if (!WriteAutoplay(a.settings, a.autoplay)) {
          a.autoplay = !a.autoplay;
          a.note = "Can't write " + a.settings;
        }
      }
      if (a.row == kRowLanguage) {  // the next language; the game reads it at its next start
        size_t i = 0;
        const std::string now = a.language.empty() ? "System" : a.language;
        while (i < std::size(kLanguages) && now != kLanguages[i]) ++i;
        const std::string next = kLanguages[(i + 1) % std::size(kLanguages)];
        a.note.clear();
        if (WriteLanguage(a.paths.game_dir + "mirrorsedge.toml", next == "System" ? "" : next))
          a.language = next == "System" ? "" : next;
        else
          a.note = "Can't write " + a.paths.game_dir + "mirrorsedge.toml";
      }
      if (a.row == kRowUpdate) {
        a.note.clear();
        if (UpdateFound(a)) {  // the game first: the launcher's update ends by starting the new launcher
          Update& u = a.game.state() == Update::kFound ? a.game : a.update;
          u.Download(a.self);
          a.running = &u;
          a.work_start = SDL_GetTicks();
          go(Screen::kUpdating, 0);
        } else {
          a.update.Check();
          a.game.Check(a.paths.game_dir);
        }
      }
      if (a.row == kRowExit) a.quit = true;
      break;
    case Screen::kSources:
      if (a.row < int(a.sources.size())) {
        a.source = a.row;
        go(Screen::kConfirm, 0);
      } else if (a.row == n - 2) {
        Rescan(a);
        a.row = std::min(a.row, int(a.sources.size()));
      } else {
        go(Screen::kMain, a.installed.ready() ? kRowPlay : kRowSetUp);
      }
      break;
    case Screen::kConfirm:
      if (a.row == 0) {
        a.install.Start(a.paths, a.sources[size_t(a.source)]);
        a.work_start = SDL_GetTicks();
        go(Screen::kWorking, 0);
      } else {
        go(Screen::kSources, a.source);
      }
      break;
    case Screen::kResult:
      if (a.row == 0) a.play = true;
      else go(Screen::kMain, a.installed.ready() ? kRowPlay : kRowSetUp);
      break;
    case Screen::kStart: case Screen::kWorking: case Screen::kUpdating: break;
  }
}

void DrawFrame(App& a) {
  SetColor(kPaper);
  SDL_RenderClear(g_ren);
  DrawBackground();
  if (a.screen == Screen::kWorking && !a.install.running()) {
    a.installed = CheckInstalled(a.paths);
    a.screen = Screen::kResult, a.row = a.install.ok() ? 0 : 1, a.bar_y = -1;
  }
  if (a.screen == Screen::kStart && SDL_GetTicks() - a.work_start >= kStartMs) a.play = true;
  if (a.screen == Screen::kUpdating && !a.running->busy() && a.running == &a.game) {
    // The game's build done: the launcher's next if it has one. Done: on PLAY. Stopped: on the update row.
    const bool done = a.game.state() == Update::kDone;
    a.installed = CheckInstalled(a.paths);
    if (done && a.update.state() == Update::kFound) {
      a.update.Download(a.self);
      a.running = &a.update;
      a.work_start = SDL_GetTicks();
    } else {
      a.note = done ? "Updated to game build " + a.game.version() + "." : "";
      a.screen = Screen::kMain, a.row = done && a.installed.ready() && a.full_ram ? kRowPlay : kRowUpdate, a.bar_y = -1;
    }
  } else if (a.screen == Screen::kUpdating && !a.running->busy()) {
    if (a.update.state() == Update::kDone && a.full_ram) {
      a.next = a.self, a.quit = true;  // the new launcher starts
    } else {
      a.note = a.update.state() == Update::kDone ? "Updated. Start the launcher again."
                                                 : "Update failed: " + a.update.message() + ".";
      a.screen = Screen::kMain, a.row = kRowUpdate, a.bar_y = -1;
    }
  }
  switch (a.screen) {
    case Screen::kStart: DrawStart(a); break;
    case Screen::kMain: DrawMain(a); break;
    case Screen::kSources: DrawSources(a); break;
    case Screen::kConfirm: DrawConfirm(a); break;
    case Screen::kWorking: DrawWorking(a); break;
    case Screen::kResult: DrawResult(a); break;
    case Screen::kUpdating: DrawUpdating(a); break;
  }
}

// The services' end; `next` (when set) starts when this one exits: hbloader loads it in the same full-memory slot.
// Elsewhere it only says so.
int Finish(const std::string& next) {
#ifdef __SWITCH__
  appletSetMediaPlaybackState(false);
  if (!next.empty()) {
    const std::string args = "\"" + next + "\"";
    envSetNextLoad(next.c_str(), args.c_str());
  }
  socketExit();
  fsdevUnmountDevice("nand");
#else
  if (!next.empty()) std::printf("next: %s\n", next.c_str());
#endif
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::string sd = "sdmc:/", shot, self;
  std::vector<std::string> script;
  int win_w = 1280, win_h = 720;
#ifndef __SWITCH__
  sd = "sd/";
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--extract" && argc - i >= 3) {
      const std::vector<std::string> parts(argv + i + 1, argv + argc - 1);
      const std::string err = ExtractImage(parts, argv[argc - 1]);
      if (!err.empty()) std::fprintf(stderr, "error: %s\n", err.c_str());
      return err.empty() ? 0 : 1;
    }
    if (i + 1 >= argc) break;
    if (arg == "--sd") sd = argv[++i];
    else if (arg == "--shot") shot = argv[++i];
    else if (arg == "--self") self = argv[++i];
    else if (arg == "--romfs") g_romfs = argv[++i];
    else if (arg == "--size") std::sscanf(argv[++i], "%dx%d", &win_w, &win_h);
    else if (arg == "--script") {
      std::string s = argv[++i];
      for (size_t at = 0; at <= s.size();) {
        const size_t comma = std::min(s.find(',', at), s.size());
        script.push_back(s.substr(at, comma - at));
        at = comma + 1;
      }
    }
  }
#endif

  App a;
  a.paths = MakePaths(sd);
  {
    std::error_code ec;  // the folder launcher.ini goes in (the launcher's own, when it is where the README says)
    std::filesystem::create_directories(a.paths.sd + "switch/mirrorsedge-launcher", ec);
  }
#ifdef __SWITCH__
  romfsInit();
  g_romfs = "romfs:/";
  socketInitializeDefault();
  // System memory's user partition as nand: (the game reads its game_root from there when it is there).
  if (FsFileSystem bis; R_SUCCEEDED(fsOpenBisFileSystem(&bis, FsBisPartitionId_User, "")))
    fsdevMountDevice("nand", bis);
  if (argc > 0 && argv[0] && std::strncmp(argv[0], "sdmc:/", 6) == 0) self = argv[0];  // hbloader: this NRO's path
  const AppletType at = appletGetAppletType();
  // The album applet's homebrew has too little memory for the game, and only hbloader can start another NRO.
  a.full_ram = (at == AppletType_Application || at == AppletType_SystemApplication) && envHasNextLoad();
  PadState pad;
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  padInitializeDefault(&pad);
  appletSetMediaPlaybackState(true);  // keeps the console awake through a long extraction
#endif
  curl_global_init(CURL_GLOBAL_DEFAULT);
  a.self = !self.empty() ? self : a.paths.sd + "switch/mirrorsedge-launcher/mirrorsedge-launcher.nro";
  a.settings = a.paths.sd + "switch/mirrorsedge-launcher/launcher.ini";
  a.autoplay = ReadAutoplay(a.settings);
  a.language = ReadLanguage(a.paths.game_dir + "mirrorsedge.toml");

  if (SDL_Init(SDL_INIT_VIDEO) != 0 || TTF_Init() != 0) {
    std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* win = SDL_CreateWindow("Mirror's Edge Launcher", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w,
                                     win_h, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
  g_ren = SDL_CreateRenderer(win, -1, shot.empty() ? SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC : 0);
  if (!g_ren) g_ren = SDL_CreateRenderer(win, -1, 0);
  SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");  // the pictures are scaled: smooth
  g_shot = LoadPicture("background.jpg");
  for (const char* b : {"A", "B", "Plus"}) g_glyphs[b] = LoadPicture(std::string("Switch_") + b + ".png");
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
  if (!LoadFonts()) std::fprintf(stderr, "can't read the fonts in %sfonts/\n", g_romfs.c_str());
#ifdef __SWITCH__
  romfsExit();  // all read: the NRO file is free for an update
#endif

  a.installed = CheckInstalled(a.paths);  // the sources are found when Set up game files is chosen
  a.row = a.installed.ready() && a.full_ram ? kRowPlay : kRowSetUp;
  if (a.autoplay && a.full_ram && a.installed.ready()) a.screen = Screen::kStart, a.work_start = SDL_GetTicks();
  if (a.installed.xex == XexCheck::kMissing) a.note = "Set up game files first.";

  size_t step = 0;
  while (!a.play && !a.quit) {
    // The update check starts with the menu (never on autoplay's start screen, which goes straight to the game).
    if (a.screen != Screen::kStart && a.update.state() == Update::kIdle) a.update.Check();
    if (a.screen != Screen::kStart && a.game.state() == Update::kIdle) a.game.Check(a.paths.game_dir);
    Action act = kNone;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) a.quit = true;
      if (e.type == SDL_KEYDOWN) switch (e.key.keysym.sym) {
          case SDLK_UP: act = kUp; break;
          case SDLK_DOWN: act = kDown; break;
          case SDLK_RETURN: case SDLK_a: act = kAccept; break;
          case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_b: act = kBack; break;
          case SDLK_q: act = kQuit; break;
          default: break;
        }
    }
#ifdef __SWITCH__
    if (!appletMainLoop()) break;
    padUpdate(&pad);
    const uint64_t down = padGetButtonsDown(&pad);
    if (down & HidNpadButton_AnyUp) act = kUp;
    if (down & HidNpadButton_AnyDown) act = kDown;
    if (down & HidNpadButton_A) act = kAccept;
    if (down & HidNpadButton_B) act = kBack;
    if (down & HidNpadButton_Plus) act = kQuit;
#endif
    if (!script.empty() && step < script.size()) {
      const std::string& s = script[step];
      if (s == "wait") {
        if (a.screen != Screen::kWorking && !a.update.busy() && !a.game.busy()) ++step;
      } else {
        act = s == "up" ? kUp : s == "down" ? kDown : s == "a" ? kAccept : s == "b" ? kBack : kNone;
        ++step;
      }
    }
    Act(a, act);

    SDL_GetRendererOutputSize(g_ren, &g_out_w, &g_out_h);
    const float scale = std::min(float(g_out_w) / 1280.0f, float(g_out_h) / 720.0f);
    if (scale != g_scale) {
      g_scale = scale;
      ClearText();
    }
    ++g_frame;
    DrawFrame(a);
    if (!shot.empty() && step >= script.size()) {
      // A few frames for the selection bar to settle, then the picture.
      static int settle = 0;
      if (++settle > 20) {
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, g_out_w, g_out_h, 32, SDL_PIXELFORMAT_ARGB8888);
        SDL_RenderReadPixels(g_ren, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
        SDL_SaveBMP(s, shot.c_str());
        SDL_FreeSurface(s);
        break;
      }
    }
    SDL_RenderPresent(g_ren);
    if (g_frame % 60 == 0) TrimText();
    if (!shot.empty()) SDL_Delay(script.empty() || step >= script.size() ? 1 : 4);
  }

  a.install.Cancel();
  a.update.Stop();  // their threads end before the sockets do (and before hbloader loads the next NRO)
  a.game.Stop();
  ClearText();
  if (g_bg) SDL_DestroyTexture(g_bg);
  if (g_shot) SDL_DestroyTexture(g_shot);
  for (auto& [k, t] : g_glyphs)
    if (t) SDL_DestroyTexture(t);
  SDL_DestroyRenderer(g_ren);
  SDL_DestroyWindow(win);
  TTF_Quit();
  SDL_Quit();
  return Finish(a.play ? a.paths.game_nro : a.next);
}
