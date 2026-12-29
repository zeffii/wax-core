// The app's typefaces, one chosen in Config (UI font):
//   ProggyVector (scalable Proggy, MIT; third_party/imgui/ProggyVector_Licence.txt), the first one;
//   IBM Plex Mono (OFL; third_party/fonts/OFL-IBMPlexMono.txt), drawn as outlines from the start, so it spaces evenly when hinted.
//   Unscii 16 (public domain; made by tools/make_pixel_font.py), a DOS screen's face, which a skin brings with it (theme.h) unless Config says not to.
// All are drawn through FreeType when the build has it, hinted onto the pixel grid so they stay sharp at every size.
#pragma once

namespace wax::app {

// Call once, after the ImGui context is made and before the first frame.
void loadFonts();

// Before each frame: makes the font chosen in Config the one drawn, at its size (each face has its own: Plex is larger on the em).
void applyFont();

}  // namespace wax::app
