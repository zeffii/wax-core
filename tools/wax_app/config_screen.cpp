// The Config screen, laid out as in the web app: one section per group, its name and a line about it on the left, and a card
// on the right with a row per setting (the name at the left, a (?) for the longer note, the control at the right edge).
#include "wax_app/app_state.h"

namespace wax::tool {

namespace {

// Lays out the sections and their cards. The card's ground is drawn under the rows once the card's height is known.
class ConfigLayout {
 public:
  explicit ConfigLayout(float scale) : scale_(scale) {
    dl_ = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    left_ = at.x + 14 * scale;   // (clear of the browser's edge)
    y_ = at.y + 8 * scale;
    const float avail = ImGui::GetContentRegionAvail().x - 14 * scale;
    headW_ = std::min(220 * scale, avail * 0.3f);
    cardX_ = left_ + headW_ + 24 * scale;
    cardW_ = std::max(260 * scale, std::min(560 * scale, left_ + avail - cardX_ - 4 * scale));
  }

  // A section: its title and a short line on the left, the card beginning on the right.
  void section(const char* title, const char* blurb) {
    if (sections_ > 0) {
      y_ += 14 * scale_;
      hairline(left_, cardX_ + cardW_, y_, lineColour(0.20f));
      y_ += 14 * scale_;
    }
    sections_++;
    ImGui::SetCursorScreenPos(ImVec2(left_, y_));
    ImGui::TextUnformatted(title);
    ImGui::PushTextWrapPos(left_ + headW_ - ImGui::GetWindowPos().x + ImGui::GetScrollX());
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "%s", blurb);
    ImGui::PopTextWrapPos();
    headBottom_ = ImGui::GetCursorScreenPos().y;
    cardTop_ = y_;
    rowY_ = y_;
    rows_ = 0;
    dl_->ChannelsSplit(2);
    dl_->ChannelsSetCurrent(1);
  }

  // One row of the card: the name (and its (?) when there is a note), then the cursor is put where a control `controlW` wide
  // sits at the right edge. Draw the control, then call endRow().
  void row(const char* label, const char* hint, float controlW) {
    const float padY = 5 * scale_, frameH = ImGui::GetFrameHeight();
    rowH_ = frameH + 2 * padY;
    const ImVec2 min(cardX_, rowY_), max(cardX_ + cardW_, rowY_ + rowH_);
    if (rows_ > 0) hairline(min.x, max.x, min.y, lineColour(0.12f));
    if (ImGui::IsMouseHoveringRect(min, max) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
      dl_->AddRectFilled(ImVec2(min.x + 1, min.y + 1), ImVec2(max.x - 1, max.y), lineColour(0.07f));
    }
    const float textY = rowY_ + padY + (frameH - ImGui::GetTextLineHeight()) / 2;
    ImGui::SetCursorScreenPos(ImVec2(cardX_ + 12 * scale_, textY));
    ImGui::TextUnformatted(label);
    if (hint && *hint) {
      ImGui::SameLine(0, 6 * scale_);
      ImGui::PushID(label);
      app::helpMark(hint);
      ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(cardX_ + cardW_ - 12 * scale_ - controlW, rowY_ + padY));
    ImGui::PushID(label);
  }

  void endRow() {
    ImGui::PopID();
    rowY_ += rowH_;
    rows_++;
  }

  // A row holding only a note in dim text (no control).
  void note(const char* text) {
    const float padY = 5 * scale_;
    const ImVec2 min(cardX_, rowY_);
    if (rows_ > 0) hairline(min.x, cardX_ + cardW_, rowY_, lineColour(0.12f));
    ImGui::SetCursorScreenPos(ImVec2(cardX_ + 12 * scale_, rowY_ + padY));
    ImGui::PushTextWrapPos(cardX_ + cardW_ - 12 * scale_ - ImGui::GetWindowPos().x + ImGui::GetScrollX());
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "%s", text);
    ImGui::PopTextWrapPos();
    rowY_ = ImGui::GetCursorScreenPos().y + padY - ImGui::GetStyle().ItemSpacing.y;
    rows_++;
  }

  // Closes the card: its ground and outline under the rows.
  void endSection() {
    dl_->ChannelsSetCurrent(0);
    const ImVec2 min(cardX_, cardTop_), max(cardX_ + cardW_, rowY_);
    dl_->AddRectFilled(min, max, cardGround());
    dl_->AddRect(min, max, lineColour(0.25f));
    dl_->ChannelsMerge();
    y_ = std::max(rowY_, headBottom_);
  }

  // Ends the page: an item reaching the bottom, so the window scrolls to it.
  void finish() {
    ImGui::SetCursorScreenPos(ImVec2(left_, y_));
    ImGui::Dummy(ImVec2(cardX_ + cardW_ - left_, 16 * scale_));
  }

  float scale() const { return scale_; }

 private:
  // A one-pixel line across (a filled rectangle: crisper than a thin stroked line).
  void hairline(float x0, float x1, float y, ImU32 colour) {
    const float top = std::floor(y);
    dl_->AddRectFilled(ImVec2(x0, top), ImVec2(x1, top + 1), colour);
  }
  // The text colour at a share of its strength, for the hairlines and the hover.
  static ImU32 lineColour(float share) {
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(app::kText);
    c.w *= share;
    return ImGui::ColorConvertFloat4ToU32(c);
  }
  // The panel colour lifted a quarter of the way to white, as the web's cards.
  static ImU32 cardGround() {
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(app::kPanel);
    for (float* ch : {&c.x, &c.y, &c.z}) *ch += (1.0f - *ch) * 0.24f;
    return ImGui::ColorConvertFloat4ToU32(c);
  }

  float scale_;
  ImDrawList* dl_ = nullptr;
  float left_ = 0, y_ = 0, headW_ = 0, cardX_ = 0, cardW_ = 0;
  float headBottom_ = 0, cardTop_ = 0, rowY_ = 0, rowH_ = 0;
  int sections_ = 0, rows_ = 0;
};

// The width of a row of choice words (see choiceWords).
float choiceWidth(std::initializer_list<const char*> words) {
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  float width = -gap;
  for (const char* word : words) width += ImGui::CalcTextSize(word).x + gap;
  return width;
}

// A short choice as words side by side, the chosen one lit: no dropdown for two or three options. True when one is picked.
bool choiceWords(std::string& value, std::initializer_list<std::pair<const char*, const char*>> options) {
  bool picked = false;
  bool first = true;
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);   // (words, not framed: on the row's text line)
  for (const auto& [id, word] : options) {
    if (!first) ImGui::SameLine();
    first = false;
    if (app::textButton(word, value == id) && value != id) { value = id; picked = true; }
  }
  return picked;
}

}  // namespace

// The Config screen: the settings, in groups as in the web app; each change is kept at once.
void drawConfigScreen(FrameContext& f) {
  Session* session = f.session;
  bool& follow = f.follow;
  const float scale = f.scale;
  const Options& options = f.options;
  app::Settings& cfg = app::settings();
  bool changed = false;
  ConfigLayout page(scale);
  const float tick = ImGui::GetFrameHeight() * app::kTickScale, sliderW = 130 * scale, swatch = ImGui::GetFrameHeight();

  const auto toggle = [&](const char* label, const char* hint, bool& value) {
    page.row(label, hint, tick);
    if (app::checkbox("##v", &value)) changed = true;
    page.endRow();
  };
  const auto number = [&](const char* label, const char* hint, int& value, int lo, int hi) {
    page.row(label, hint, sliderW);
    ImGui::SetNextItemWidth(sliderW);
    if (ImGui::SliderInt("##v", &value, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp)) changed = true;
    page.endRow();
  };
  const auto colour = [&](const char* label, const char* hint, ImU32& value) {
    page.row(label, hint, swatch);
    float rgb[3] = {(value & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, ((value >> 16) & 255) / 255.0f};
    if (ImGui::ColorEdit3("##v", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
      value = IM_COL32(static_cast<int>(rgb[0] * 255 + 0.5f), static_cast<int>(rgb[1] * 255 + 0.5f), static_cast<int>(rgb[2] * 255 + 0.5f), 255);
      changed = true;
    }
    page.endRow();
  };

  page.section("Look", "Colours and type. Applied at once.");
  {
    page.row("UI font", "The typeface of the whole program.", choiceWidth({"Proggy", "Plex Mono"}));
    if (choiceWords(cfg.uiFont, {{"proggy", "Proggy"}, {"plex", "Plex Mono"}})) changed = true;
    page.endRow();
    const float themeW = 140 * scale;
    page.row("Colour theme", nullptr, themeW);
    ImGui::SetNextItemWidth(themeW);
    if (ImGui::BeginCombo("##v", app::themeName(app::themeIndex()))) {
      for (int i = 0; i < app::themeCount(); i++) if (ImGui::Selectable(app::themeName(i), i == app::themeIndex())) { app::setTheme(i); saveTheme(); }
      ImGui::EndCombo();
    }
    page.endRow();
    if (app::themeIsSkin()) toggle("Skin's own typeface", "The skin's DOS screen letters; off, it uses the UI font above.", cfg.skinFont);
    toggle("Panel borders", "Floating parameter panels get a faint border.", cfg.panelBorders);
  }
  page.endSection();

  if (session->audio) {
    page.section("Audio", "The sound card and the cores that render the sound.");
    static const int sizes[] = {0, 64, 128, 256, 512, 1024, 2048, 4096};
    const int now = session->audio->bufferFrames();
    const double rate = session->audio->sampleRate();
    const auto bufferText = [rate](int size, char* out, size_t room) {
      if (size == 0) std::snprintf(out, room, "card's own");
      else std::snprintf(out, room, "%d  %.1f ms", size, 1000.0 * size / rate);
    };
    char shown[32];
    bufferText(now, shown, sizeof shown);
    const float bufferW = 140 * scale;
    page.row("Buffer", "The sound card's buffer: smaller is quicker to respond, larger is safer against crackle.", bufferW);
    ImGui::SetNextItemWidth(bufferW);
    if (ImGui::BeginCombo("##v", shown)) {
      for (const int size : sizes) {
        char item[32];
        bufferText(size, item, sizeof item);
        if (ImGui::Selectable(item, size == now)) {
          try { session->openAudio(options, size); }
          catch (const std::exception& e) { session->audioName = std::string("no sound: ") + e.what(); }
        }
      }
      ImGui::EndCombo();
    }
    page.endRow();
    const int available = std::max(1u, std::thread::hardware_concurrency());
    const int inUse = session->player->engine().runtime().threads();
    char threadsHint[160];
    std::snprintf(threadsHint, sizeof threadsHint, "How many cores render the sound (%d available, %d in use). The sound is the same on any number; it may not be in your best interest to use them all.", available, inUse);
    page.row("Render threads", threadsHint, sliderW);
    ImGui::SetNextItemWidth(sliderW);
    ImGui::SliderInt("##v", &cfg.threads, 1, available, "%d", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) {   // (applied when let go: it restarts the sound for a moment)
      changed = true;
      if (cfg.threads != inUse) session->setThreads(options, cfg.threads);
    }
    page.endRow();
    page.endSection();
  }

  page.section("Playing", "How the screens behave while the song runs.");
  {
    bool on = follow;
    toggle("Follow mode", "The grids scroll with the playing row.", on);
    if (on != follow) { follow = on; cfg.follow = on; }
  }
  toggle("Delay compensation", "Lines up what is late: quicker paths inside a machine, and quicker machines, wait for the slowest (spectral and oversampled nodes), so everything lands together on the beat. The whole mix then comes out as late as the slowest machine. Off, nothing is delayed. (The latency button in the status bar switches it too.)", cfg.delayComp);
  page.endSection();

  page.section("Graph", "Wire colours, the grid and dragging.");
  colour("Wire: audio", "A mono audio signal.", cfg.wireAudio);
  colour("Wire: control", "Envelopes, lfos and triggers.", cfg.wireControl);
  colour("Wire: stereo", "A left and right pair on one wire.", cfg.wireStereo);
  colour("Wire: parameter", "A control signal that drives a parameter port.", cfg.wireParam);
  toggle("Control wires are dashed", "Control and parameter wires are drawn dashed, so they read apart from audio at a glance.", cfg.wireDashed);
  number("Straight wires below (px)", "Below this distance the wire loses its S-curve and becomes a straight line; 0 keeps every wire curved.", cfg.wireStraight, 0, 400);
  toggle("Grid of dots", "A very faint dot grid behind the nodes, a brighter dot every few.", cfg.graphGrid);
  number("Grid spacing (px)", "Pixels between dots.", cfg.graphGridSize, 8, 96);
  number("Brighter dot every", "Dots; 0 for none.", cfg.graphGridMajor, 0, 64);
  toggle("Snap to the grid", "Moving a node lands it on a dot; hold Ctrl while dragging to move freely.", cfg.graphSnap);
  toggle("Pull out of a chain", "Dragging a node far out of its chain takes it out (the dashed line); off keeps every wire when you move a node.", cfg.graphPullOut);
  toggle("Hide command parameters", "The parameter view leaves out the parameters a CC command writes from a pattern.", cfg.pvHideCc);
  page.endSection();

  page.section("Editing", "Cursor keys and time sliders.");
  toggle("Piano roll behind notes", "The pattern editor draws each lane's notes faintly behind its rows: pitch left to right, a bar down the rows while a note sounds, in the pattern's colour.", cfg.noteRoll);
  toggle("Octave lines in the roll", "A faint line down the piano roll where each octave starts (at every C).", cfg.noteRollOctaves);
  toggle("Pattern names in the sequence", "Off: the cells show only the two-digit pattern number (H toggles).", cfg.seqNames);
  toggle("Up and Down wrap round", "Up on the first row goes to the last row, and Down on the last goes back to the first.", cfg.rowWrap);
  toggle("Left and Right wrap round", "In the All lanes view, Left on the first column goes to the last lane's last column, and back.", cfg.laneWrap);
  toggle("Time sliders: tick lines", "Faint light-blue lines where song ticks fall on time and rate parameters, and the value in ticks.", cfg.tickLines);
  toggle("Time sliders: snap to ticks", "A mouse drag lands on a line when it is close; hold Alt to drag freely.", cfg.tickSnap);
  page.endSection();

  page.section("Arrangement", "The song overview and the small pictures of each pattern.");
  toggle("Song overview", "A strip at the right of the sequence editor showing the whole song scaled to fit: click or drag to scroll.", cfg.seqOverview);
  toggle("Song overview in the pattern editor", "The same, small, over the pattern editor's top right: where the cursor and the rows on show are in the song. Click or drag to move the cursor there.", cfg.patternOverview);
  toggle("Pattern minimaps", "Each cell of the arrangement shows a small picture of its pattern.", cfg.minimapOn);
  ImGui::BeginDisabled(!cfg.minimapOn);
  toggle("Minimaps: note lengths", "A thin line from each note to the next note, note off or note cut.", cfg.minimapLengths);
  toggle("Minimaps: note off and kill", "Cyan for ===, magenta for ^^^.", cfg.minimapCaps);
  toggle("Minimaps: parameters", "One narrow column each at the right edge, darker the higher the value.", cfg.minimapParams);
  ImGui::EndDisabled();
  page.endSection();

  page.section("Sample", "Auto-slice and slice markers in the sample display.");
  number("Auto-slice: sensitivity (%)", "Shift+E marks a slice at each hit: higher finds smaller or softer hits.", cfg.sliceSensitivity, 0, 100);
  number("Auto-slice: shortest gap (ms)", "No two markers closer than this.", cfg.sliceMinGap, 5, 500);
  toggle("Auto-slice: replace markers", "On: the markers inside the range being sliced are replaced by the new ones; off: they stay and the new ones are added.", cfg.sliceReplace);
  toggle("Auto-slice: whole sample", "On: Auto-slice ignores the selection and works on the whole sample.", cfg.sliceWhole);
  toggle("Hide the loop region", "The hide switch at the end of the Loop line on the sample screen.", cfg.waveHideLoop);
  toggle("Hide the selection", "The edit tools still act on the selection.", cfg.waveHideSel);
  toggle("Hide the sustain loop", "The hide switch at the end of the SusLoop line on the sample screen.", cfg.waveHideSus);
  page.row("Marker hex value", "Relative: where the marker sits from 0000 to FFFF across the whole sample (what an Off cell holds). Absolute: the frame number. Both: relative first.", choiceWidth({"both", "relative", "absolute"}));
  if (choiceWords(cfg.hexMode, {{"both", "both"}, {"relative", "relative"}, {"absolute", "absolute"}})) changed = true;
  page.endRow();
  number("Ask before reading (MB)", "In the sample browser a file bigger than this is not read until you say so, with Preview or Load.", cfg.sampleAskMB, 1, 2000);
  page.endSection();

  page.section("Video export", "The picture of File > Export MP4.");
  number("Show every Nth row", "1 shows every row. 2 shows every second row (the others still play, their notes still show in the piano roll and the wave), so the rows pass half as fast: easier to read in a song with many ticks per beat.", cfg.videoRowStep, 1, 4);
  page.endSection();

  page.section("Backup", "Snapshots of the song in the preferences folder; File > Backups opens one.");
  toggle("Automatic backups", "Only when the song has changed.", cfg.backupOn);
  ImGui::BeginDisabled(!cfg.backupOn);
  number("Every (minutes)", nullptr, cfg.backupMinutes, 1, 60);
  number("Snapshots kept", "The oldest are dropped.", cfg.backupKeep, 5, 200);
  ImGui::EndDisabled();
  page.endSection();

  page.section("Chord log", "What the chord suggestions learn from: the chords of the songs you save.");
  toggle("Log a song's chords when it is saved", "One small text file per song: its chords, how unexpected each move is, and whether you wrote it, picked it from the suggestions, or it was there when the song was opened. Only what you wrote or picked is learned from.", cfg.chordLog);
  {
    const char* word = "Choose...";
    page.row("Folder", "To keep the log in a repo, choose a folder inside a git checkout. Wax writes the files; committing them is up to you.", ImGui::CalcTextSize(word).x);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
    if (app::textButton(word, false, true)) gRequest = DialogRequest::ChordLogFolder;
    page.endRow();
  }
  page.note(app::chordLogFolder().c_str());
  page.endSection();

  if (app::fileAssociationSupported()) {
    page.section("Files", "Double-clicking a .wax file in the file manager.");
    static std::string associationNote;   // what the last press of the button did
    if (app::isOpenerOfWaxFiles()) page.note(".wax files open in this Wax when double-clicked.");
    else {
      const char* word = "Use this Wax";
      page.row("Open .wax files", nullptr, ImGui::CalcTextSize(word).x);
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
      if (app::textButton(word, false, true)) associationNote = app::registerAsOpenerOfWaxFiles();
      page.endRow();
    }
    if (!associationNote.empty()) page.note(associationNote.c_str());
    page.endSection();
  }

  page.section("Settings file", "Kept on this computer: config.json in the preferences folder.");
  {
    const char* word = "Reset to defaults";
    page.row("Put every setting back to its default", nullptr, ImGui::CalcTextSize(word).x);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
    if (app::textButton(word, false, true)) { app::resetSettings(); follow = cfg.follow; changed = true; }
    page.endRow();
  }
  page.endSection();
  page.finish();

  if (changed) app::saveSettings();
}

}  // namespace wax::tool
