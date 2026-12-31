#include "app/theme.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace wax::app {

namespace {

struct Rgb { int r, g, b; };
struct ThemeDef {
  const char* name;
  bool light;
  Rgb bg, fg, panel, hi, hiFg, field, accent, cc, line;
};

#include "app/themes_table.inc"

// The skins, after the colour themes in every list. Written by hand (the table above is generated).
struct SkinDef {
  ThemeDef panels;    // what everything outside the screens is drawn in; its name is the skin's
  ThemeDef screens;   // the ink on the dark screens; its bg is the screens' ground
  float dim;          // how far the panels' dim text goes toward their ground (a mid-tone ground needs darker dim text than a theme's half way)
  Rgb light, shadow;  // the two sides of a bevel
  Rgb beatRow, barRow;   // the pattern grid's marked rows, solid
};
const SkinDef kSkins[] = {
  // light brown panels like a DOS tracker's, green on black screens
  {{"khaki", true, {184, 156, 120}, {14, 9, 4}, {198, 171, 136}, {112, 26, 12}, {255, 240, 214}, {208, 183, 149}, {112, 26, 12}, {92, 48, 8}, {104, 80, 52}},
   {"", false, {0, 0, 0}, {134, 206, 112}, {20, 22, 14}, {150, 140, 50}, {0, 0, 0}, {0, 0, 0}, {244, 214, 96}, {244, 214, 96}, {74, 72, 48}},
   0.26f, {240, 220, 188}, {88, 66, 42}, {24, 30, 16}, {48, 50, 24}},
  // the same in steel blue, pale blue on black screens
  {{"cobalt", true, {120, 146, 182}, {4, 8, 16}, {138, 163, 197}, {14, 44, 104}, {226, 238, 252}, {152, 176, 208}, {4, 44, 132}, {112, 36, 0}, {62, 84, 116}},
   {"", false, {0, 0, 0}, {150, 198, 234}, {12, 20, 32}, {64, 122, 176}, {0, 0, 0}, {0, 0, 0}, {248, 222, 122}, {248, 222, 122}, {48, 66, 90}},
   0.26f, {198, 216, 238}, {42, 60, 90}, {14, 24, 38}, {28, 46, 70}},
};
constexpr int kThemeCount = static_cast<int>(sizeof kThemes / sizeof kThemes[0]), kSkinCount = static_cast<int>(sizeof kSkins / sizeof kSkins[0]);

int gTheme = 0;
float gDpi = 1;
bool gOnScreen = false;   // a ScreenInk lives

const SkinDef* skin() { return gTheme >= kThemeCount ? &kSkins[gTheme - kThemeCount] : nullptr; }
const ThemeDef& themeAt(int index) { return index < kThemeCount ? kThemes[index] : kSkins[index - kThemeCount].panels; }

ImU32 pack(Rgb c, int a = 255) { return IM_COL32(c.r, c.g, c.b, a); }
ImVec4 vec(Rgb c, float a = 1.0f) { return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, a); }
Rgb mix(Rgb a, Rgb b, float t) { return {static_cast<int>(a.r + (b.r - a.r) * t), static_cast<int>(a.g + (b.g - a.g) * t), static_cast<int>(a.b + (b.b - a.b) * t)}; }

// The variables the views read. `dimming`: how far the dim text is from the text toward the ground.
void setInk(const ThemeDef& t, float dimming) {
  kBg = pack(t.bg); kText = pack(t.fg); kPanel = pack(t.panel); kField = pack(t.field); kLine = pack(t.line);
  kSoft = pack(mix(t.fg, t.bg, dimming * 0.6f)); kDimText = pack(mix(t.fg, t.bg, dimming)); kAccent = pack(t.accent); kHiFg = pack(t.hiFg);
  kWarm = t.light ? IM_COL32(190, 110, 20, 255) : IM_COL32(226, 164, 74, 255);
  kSubBeatRow = withAlpha(kText, 5);
  kBeatRow = withAlpha(kText, 10);
  kBarRow = withAlpha(kText, 22);
  kCursorCell = withAlpha(pack(t.hi), 90);
  kSheet = pack(mix(t.bg, t.light ? Rgb{255, 255, 255} : Rgb{0, 0, 0}, 0.10f));
}

// The ink of everything outside the screens.
void applyInk() {
  const SkinDef* s = skin();
  setInk(themeAt(gTheme), s ? s->dim : 0.5f);
  if (!s) return;
  kSheet = pack(s->screens.bg);
  kWarm = pack(s->panels.cc);   // (the themes' orange is lost on a mid-tone)
}

void applyColours() {
  const ThemeDef& t = themeAt(gTheme);
  const SkinDef* s = skin();
  const float dimming = s ? s->dim : 0.5f;
  applyInk();
  const Rgb dim = mix(t.fg, t.bg, dimming), raised = mix(t.bg, t.fg, 0.12f), hot = mix(t.bg, t.fg, 0.22f);

  ImGuiStyle& style = ImGui::GetStyle();
  style.FrameRounding = style.GrabRounding = style.TabRounding = cornerRadius(std::floor(3 * gDpi));
  style.ScrollbarRounding = cornerRadius(std::floor(9 * gDpi));
  style.FrameBorderSize = style.WindowBorderSize = s ? std::max(1.0f, std::floor(gDpi)) : 0.0f;

  ImVec4* c = style.Colors;
  c[ImGuiCol_Text] = vec(t.fg);
  c[ImGuiCol_TextDisabled] = vec(dim);
  c[ImGuiCol_WindowBg] = vec(t.bg);
  c[ImGuiCol_ChildBg] = vec(t.bg);
  c[ImGuiCol_PopupBg] = vec(t.panel);
  c[ImGuiCol_Border] = vec(t.line, 0.6f);
  c[ImGuiCol_FrameBg] = vec(t.field);
  c[ImGuiCol_FrameBgHovered] = vec(raised);
  c[ImGuiCol_FrameBgActive] = vec(hot);
  c[ImGuiCol_Button] = vec(raised);
  c[ImGuiCol_ButtonHovered] = vec(hot);
  c[ImGuiCol_ButtonActive] = vec(t.accent);
  c[ImGuiCol_Header] = vec(raised);
  c[ImGuiCol_HeaderHovered] = vec(hot);
  c[ImGuiCol_HeaderActive] = vec(hot);
  c[ImGuiCol_Tab] = vec(t.panel);
  c[ImGuiCol_TabHovered] = vec(hot);
  c[ImGuiCol_TabSelected] = vec(raised);
  c[ImGuiCol_TabSelectedOverline] = vec(t.accent);
  c[ImGuiCol_TabDimmed] = vec(t.panel);
  c[ImGuiCol_TabDimmedSelected] = vec(raised);
  c[ImGuiCol_CheckMark] = vec(t.accent);
  c[ImGuiCol_SliderGrab] = vec(t.accent);
  c[ImGuiCol_TableHeaderBg] = vec(t.panel);
  c[ImGuiCol_TableBorderLight] = vec(raised);
  c[ImGuiCol_TableBorderStrong] = vec(t.line);
  c[ImGuiCol_ScrollbarBg] = vec(t.bg);
  c[ImGuiCol_ScrollbarGrab] = vec(raised);
  c[ImGuiCol_Separator] = vec(raised);
  c[ImGuiCol_TitleBg] = vec(t.panel);
  c[ImGuiCol_TitleBgActive] = vec(mix(t.panel, t.accent, s ? 0.0f : 0.35f));
  c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
  if (s) {   // ImGui draws a frame's border twice, the second time a pixel down and right: dark and light, that is a sunken edge
    c[ImGuiCol_Border] = vec(s->shadow);
    c[ImGuiCol_BorderShadow] = vec(s->light);
    c[ImGuiCol_ScrollbarBg] = vec(mix(t.bg, s->shadow, 0.35f));
    c[ImGuiCol_ScrollbarGrab] = vec(t.panel);
    c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = vec(t.field);
    c[ImGuiCol_CheckboxSelectedBg] = vec(t.field);   // (ImGui's own blue otherwise)
    c[ImGuiCol_SliderGrabActive] = vec(t.accent);
    c[ImGuiCol_ResizeGrip] = c[ImGuiCol_ResizeGripHovered] = c[ImGuiCol_ResizeGripActive] = vec(s->shadow);
  }
}

void edge(ImDrawList* dl, ImVec2 min, ImVec2 max, ImU32 topLeft, ImU32 bottomRight) {   // filled strips: exactly whole pixels at every scale
  const float w = std::max(1.0f, std::floor(gDpi));
  min = ImVec2(std::floor(min.x), std::floor(min.y)); max = ImVec2(std::floor(max.x), std::floor(max.y));
  dl->AddRectFilled(ImVec2(min.x, max.y - w), max, bottomRight);
  dl->AddRectFilled(ImVec2(max.x - w, min.y), max, bottomRight);
  dl->AddRectFilled(min, ImVec2(max.x, min.y + w), topLeft);
  dl->AddRectFilled(min, ImVec2(min.x + w, max.y), topLeft);
}

constexpr ImGuiCol kScreenColours[] = {ImGuiCol_Text, ImGuiCol_TextDisabled, ImGuiCol_ChildBg, ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_InputTextCursor,
                                        ImGuiCol_PopupBg};   // (a tooltip shown from inside a screen takes its ink, so it takes its ground too)

}  // namespace

void applyTheme(float dpiScale) {
  ImGuiStyle& style = ImGui::GetStyle();
  ImGui::StyleColorsDark(&style);
  style.WindowRounding = 0;
  style.ItemSpacing = ImVec2(8, 5);
  style.CellPadding = ImVec2(6, 1);
  style.ScaleAllSizes(dpiScale);
  style.FontSizeBase = 15.0f;
  style.FontScaleDpi = dpiScale;
  gDpi = dpiScale;
  applyColours();
}

int themeCount() { return kThemeCount + kSkinCount; }
const char* themeName(int index) { return themeAt(index).name; }
int themeIndex() { return gTheme; }

void setTheme(int index) {
  if (index < 0 || index >= themeCount()) return;
  gTheme = index;
  applyColours();
}

bool themeIsLight() { return !gOnScreen && themeAt(gTheme).light; }
bool themeIsSkin() { return skin() != nullptr; }

ScreenInk::ScreenInk() {
  const SkinDef* s = skin();
  if (!s || gOnScreen) return;
  changed_ = gOnScreen = true;
  const ThemeDef& t = s->screens;
  setInk(t, 0.5f);
  kSubBeatRow = 0;
  kBeatRow = pack(s->beatRow);
  kBarRow = pack(s->barRow);
  const Rgb hot = mix(t.bg, t.fg, 0.12f);
  const ImVec4 colours[] = {vec(t.fg), vec(mix(t.fg, t.bg, 0.5f)), vec(t.bg), vec(t.field), vec(hot), vec(hot), vec(t.fg), vec(t.panel)};
  static_assert(sizeof colours / sizeof colours[0] == sizeof kScreenColours / sizeof kScreenColours[0]);
  for (std::size_t i = 0; i < sizeof colours / sizeof colours[0]; i++) ImGui::PushStyleColor(kScreenColours[i], colours[i]);
}

ScreenInk::~ScreenInk() {
  if (!changed_) return;
  ImGui::PopStyleColor(static_cast<int>(sizeof kScreenColours / sizeof kScreenColours[0]));
  gOnScreen = false;
  applyInk();
}

void raisedEdge(ImDrawList* dl, ImVec2 min, ImVec2 max) { if (const SkinDef* s = skin()) edge(dl, min, max, pack(s->light), pack(s->shadow)); }
void sunkenEdge(ImDrawList* dl, ImVec2 min, ImVec2 max) { if (const SkinDef* s = skin()) edge(dl, min, max, pack(s->shadow), pack(s->light)); }
float cornerRadius(float radius) { return skin() ? 0.0f : radius; }
ImU32 writingInk(ImU32 colour) {
  if (!skin() || gOnScreen) return colour;
  const auto channel = [&](int shift) { return static_cast<int>((colour >> shift) & 0xFF); };
  const int top = std::max({1, channel(0), channel(8), channel(16)});
  const auto part = [&](int shift) { return channel(shift) * channel(shift) * 105 / (top * top); };   // the strongest channel to 105; squared, so the hue gets stronger as it darkens
  return IM_COL32(part(0), part(8), part(16), 255);
}

bool setThemeByName(const char* name) {
  for (int i = 0; i < themeCount(); i++) if (std::strcmp(themeAt(i).name, name) == 0) { setTheme(i); return true; }
  return false;
}

}  // namespace wax::app
