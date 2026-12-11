#include "app/fonts.h"

#include <string>

#include "app/config.h"
#include "imgui.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "misc/freetype/imgui_freetype.h"
#endif

namespace wax::app {
namespace {
#include "app/font_proggy_vector.inc"
#include "app/font_plex_mono.inc"

ImFont* proggy = nullptr;
ImFont* plex = nullptr;

ImFontConfig hinted() {
  ImFontConfig config;
  config.OversampleH = config.OversampleV = 1;   // (the stb rasteriser's fallback: one sample per pixel, not blurred over three)
  config.PixelSnapH = true;
#ifdef IMGUI_ENABLE_FREETYPE
  config.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_ForceAutoHint;   // the auto-hinter aligns the strokes and the x-height to whole pixels
#endif
  return config;
}

}  // namespace

void loadFonts() {
  ImFontConfig proggyConfig = hinted();
  proggy = ImGui::GetIO().Fonts->AddFontFromMemoryCompressedBase85TTF(proggyVector_compressed_data_base85, 15.0f, &proggyConfig);
  ImFontConfig plexConfig = hinted();
  plexConfig.FontDataOwnedByAtlas = false;   // (the bytes are the program's own)
  plex = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kPlexMono), static_cast<int>(sizeof kPlexMono), 14.0f, &plexConfig);
}

void applyFont() {
  const bool usePlex = settings().uiFont == "plex" && plex;
  ImGui::GetIO().FontDefault = usePlex ? plex : proggy;
  ImGui::GetStyle().FontSizeBase = usePlex ? 14.0f : 15.0f;   // (Plex is bigger on its em: 14 px matches Proggy's 15 in width)
}

}  // namespace wax::app
