// wax-app [song.wax] [--rate hz] [--threads n] [--midi n] [--null]
//         [--screenshot out.bmp [--frames n] [--play-from tick]]
// The window: the transport, the lanes of the song as pattern tables that follow the playhead, level meters, and
// keyjazz from the computer keyboard or a MIDI controller. Drop a .wax file on the window to open it.
// Without a sound card (or with --null) it still runs; --screenshot draws some frames, saves the last, and quits,
// which is how the window is looked at on a machine without a screen (SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software).
#include "codelane/live_js.h"
#include "wax_app/app_state.h"
#include "app/shortcut_sheet.h"
#include "build_info.h"   // (generated in the build folder: WAX_BUILD_DATE, WAX_BUILD_HASH)
#include "imgui_internal.h"   // (ConfigNavEnableTabbing)
#include "app/tracker_video.h"
#include "project/instrument_file.h"

namespace wax::tool {

void SDLCALL dialogDone(void* userdata, const char* const* files, int) {
  if (!files || !files[0]) return;   // cancelled or failed
  std::lock_guard<std::mutex> lock(gAnswer.mutex);
  gAnswer.path = files[0];
  gAnswer.kind = userdata ? *static_cast<DialogKind*>(userdata) : DialogKind::Open;
  gAnswer.ready = true;
}

void drawMeter(const char* id, float level, ImVec2 size) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, size);
  const app::ScreenInk ink;
  draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), app::kField, app::cornerRadius(2));
  const float db = level > 1e-5f ? 20.0f * std::log10(level) : -100.0f;
  const float fill = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
  draw->AddRectFilled(origin, ImVec2(origin.x + size.x * fill, origin.y + size.y),
                      db > -0.5f ? IM_COL32(220, 90, 70, 255) : app::kAccent, app::cornerRadius(2));
}

void drawMeterVertical(const char* id, float level, ImVec2 size) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, size);
  const app::ScreenInk ink;
  draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), app::kField, app::cornerRadius(2));
  const float db = level > 1e-5f ? 20.0f * std::log10(level) : -100.0f;
  const float fill = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
  draw->AddRectFilled(ImVec2(origin.x, origin.y + size.y * (1 - fill)), ImVec2(origin.x + size.x, origin.y + size.y),
                      db > -0.5f ? IM_COL32(220, 90, 70, 255) : app::kAccent, app::cornerRadius(2));
}

// Where the automatic backups go: a folder of the user's preferences.
std::filesystem::path backupFolder() {
  char* dir = SDL_GetPrefPath("wax", "wax-app");
  const std::filesystem::path path = dir ? std::filesystem::path(dir) / "backups" : std::filesystem::path();
  if (dir) SDL_free(dir);
  return path;
}

std::filesystem::path demosFolder() {
  namespace fs = std::filesystem;
  std::error_code ignored;
  const std::string chosen = app::settings().demosFolder;
  if (!chosen.empty() && fs::is_directory(pathFromUtf8(chosen), ignored)) return pathFromUtf8(chosen);
  std::vector<fs::path> starts;
  if (const char* base = SDL_GetBasePath()) starts.push_back(pathFromUtf8(base));   // (SDL owns this string)
  starts.push_back(fs::current_path(ignored));
  for (const fs::path& start : starts) {
    fs::path at = start;
    for (int up = 0; up < 6 && !at.empty(); up++) {
      for (const fs::path& candidate : {at / "demos", at / "webtracker" / "src" / "project" / "demos", at / "src" / "project" / "demos"})
        if (fs::is_directory(candidate, ignored)) return candidate;
      if (at == at.parent_path()) break;
      at = at.parent_path();
    }
  }
  return {};
}

// The chosen theme is kept between runs in the user's preferences folder.
std::string themeFile() {
  char* dir = SDL_GetPrefPath("wax", "wax-app");
  const std::string path = dir ? std::string(dir) + "theme.txt" : std::string();
  if (dir) SDL_free(dir);
  return path;
}

void saveTheme() {
  const std::string path = themeFile();
  if (path.empty()) return;
  std::ofstream(path, std::ios::trunc) << app::themeName(app::themeIndex()) << "\n";
}

void loadTheme() {
  const std::string path = themeFile();
  std::ifstream file(path);
  std::string name;
  if (file && std::getline(file, name)) app::setThemeByName(name.c_str());
}

// The first screen: the Wax logo with a thin loader bar along the bottom filling over a moment, then fading away (as the web app's splash).
// `seconds` is the time since the window opened. Drawn over everything; returns false once it is gone.
bool drawSplash(double seconds, const std::string& build) {
  constexpr double kShow = 0.9, kFade = 0.3;
  if (seconds >= kShow + kFade) return false;
  const double fade = seconds <= kShow ? 1.0 : 1.0 - (seconds - kShow) / kFade;
  const int alpha = static_cast<int>(255 * fade);
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImVec2 min = viewport->WorkPos, size = viewport->WorkSize;
  ImDrawList* draw = ImGui::GetForegroundDrawList();
  draw->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y), app::withAlpha(app::kBg, alpha));
  const float scale = ImGui::GetStyle().FontScaleDpi;
  const float width = std::min(size.x * 0.46f, 520.0f * scale), aspect = 820.0f / 2320.0f;
  app::drawIcon("wax-logo", ImVec2(min.x + (size.x - width) / 2, min.y + (size.y - width * aspect) / 2), width, aspect, app::withAlpha(app::kText, alpha));
  const float bar = static_cast<float>(std::min(1.0, seconds / kShow));
  draw->AddRectFilled(ImVec2(min.x, min.y + size.y - 3 * scale), ImVec2(min.x + size.x, min.y + size.y), app::withAlpha(app::kText, static_cast<int>(30 * fade)));
  draw->AddRectFilled(ImVec2(min.x, min.y + size.y - 3 * scale), ImVec2(min.x + size.x * bar, min.y + size.y), app::withAlpha(app::kAccent, alpha));
  if (!build.empty()) {
    const ImVec2 text = ImGui::CalcTextSize(build.c_str());
    draw->AddText(ImVec2(min.x + size.x - text.x - 12 * scale, min.y + size.y - text.y - 10 * scale), app::withAlpha(app::kDimText, static_cast<int>(alpha * 0.7f)), build.c_str());
  }
  return true;
}

// Renders the song as it is now to a WAV file (or, `mp4`, a video for X: the rows scrolling through the playhead, with the piano roll behind)
// on another thread; the answer (a message for the status line) arrives through `exporting`.
void startExport(Session& session, const std::string& path, bool mp4) {
  if (session.exporting.valid() && session.exporting.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { session.editStatus = "an export is already running"; return; }
  session.editStatus = "exporting " + path + " ...";
  // the lanes as the video shows them, taken now (the engine's columns live on this thread)
  std::vector<app::VideoLane> lanes;
  if (mp4) lanes = app::videoLanes(session.doc->project(), [&](const std::string& id) -> const std::vector<Column>& { return session.player->engine().laneColumns(id); });
  session.exporting = std::async(std::launch::async, [project = session.doc->project(), path, mp4, lanes = std::move(lanes), rowStep = app::settings().videoRowStep]() mutable -> std::string {
    try {
      RenderOptions render;
      render.threads = 2;
      render.logTicks = mp4;
      render.recordInstruments = app::sampledInstruments(lanes);
      RenderResult result = renderSong(project, render);
      if (mp4) {
        app::attachWaves(lanes, result.instrumentAudio, render.sampleRate);
        app::TrackerVideo video(project, std::move(lanes), std::move(result.tickSeconds), kMp4Width, kMp4Height, rowStep);
        writeMp4(path, result.audio, [&video](double seconds, std::uint8_t* rgb) { video.draw(seconds, rgb); });
      } else {
        writeWav(path, result.audio);
      }
      std::string note = result.warnings.empty() ? std::string() : "  (" + result.warnings.front() + ")";
      const double seconds = static_cast<double>(result.audio.frames()) / result.audio.sampleRate;
      if (mp4 && seconds > 140) note += "  (" + std::to_string(static_cast<int>(seconds)) + " s: X takes 140 s without a subscription)";
      return "exported " + path + note;
    } catch (const std::exception& e) {
      return std::string("export failed: ") + e.what();
    }
  });
}

// A new song: nothing in it but the master lane (the tempo node and the output). Its master shows four columns: tempo, swing, ticks per beat and
// volume; the limiter's are exposed from the parameter panel when wanted. Eight ticks a beat, sixteen bars. Save asks for a file.
Project blankProject() {
  static const char* const kBlank = R"({
    "format": "webtracker", "version": 1,
    "song": {"name": "untitled", "bpm": 120, "ticksPerBeat": 8, "length": 512},
    "instruments": {"master": {
      "graph": {"nodes": [
        {"id": "m", "type": "tempo", "x": 40, "y": 108, "params": {"bpm": 120, "swing": 50, "tpb": 8, "volume": 1}},
        {"id": "out", "type": "out", "x": 240, "y": 108}], "connections": []},
      "noteColumns": 0,
      "exposed": [
        {"node": "m", "param": "bpm", "label": "BPM", "bits": 16}, {"node": "m", "param": "swing", "label": "Swg"},
        {"node": "m", "param": "tpb", "label": "TPB"}, {"node": "m", "param": "volume", "label": "Vol"}],
      "commands": []}},
    "samples": {},
    "lanes": [{"id": "master", "instrument": "master", "patterns": {}, "placements": []}]
  })";
  return parseProject(kBlank);
}

// The pattern editor's right-click menu (the web's items, with this app's keys). What is not in this app yet is a stub that says so.
void drawPatternMenu(Session* session, Document& doc, Player& player) {
  if (!ImGui::BeginPopup("patternmenu")) return;
  CellEditor& editor = *session->editor;
  const std::vector<Column> columns = player.engine().laneColumns(editor.lane());
  const CellEditor::Selection sel = editor.selection();
  const int from = sel.active ? std::min(sel.cell0, sel.cell1) : editor.cell(), to = sel.active ? std::max(sel.cell0, sel.cell1) : editor.cell();
  bool hasNotes = false;
  for (int c = from; c <= to && c < static_cast<int>(columns.size()); c++) hasNotes |= columns[static_cast<std::size_t>(c)].kind == ColumnKind::Note;
  const char* up = hasNotes ? "Transpose up" : "Values up";
  const char* down = hasNotes ? "Transpose down" : "Values down";
  const float width = app::menuWidth({{"Cut", "Ctrl+X"}, {"Paste", "Ctrl+V"}, {"Transpose down", "Shift+A"}, {"Values down", "Ctrl+,"}, {"Down an octave", "Ctrl+Shift+A"}, {"Interpolate...", "Ctrl+I"}, {"Chord palette...", "Ctrl+Alt+C"}, {"Chord pool...", "Alt+C"}, {"Chord progression...", "Ctrl+Alt+P"}, {"Machine help", "Ctrl+Alt+H"}});
  bool changed = false;
  const auto stub = [&](const char* what) { session->editStatus = std::string(what) + " is not in this app yet."; ImGui::CloseCurrentPopup(); };
  {   // the lane's machine, in the Instrument screen (as a mixer strip's goto does)
    const std::string machine = laneMachine(doc, editor.lane());
    if (!machine.empty() && machine != "master" && app::menuRow("Go to machine", machine.c_str(), width)) { session->mixer.gotoInstrument = machine; ImGui::CloseCurrentPopup(); }
    ImGui::Separator();
  }
  if (app::menuRow("Cut", "Ctrl+X", width)) { ImGui::SetClipboardText(editor.copy().c_str()); changed |= editor.cut(); ImGui::CloseCurrentPopup(); }
  if (app::menuRow("Copy", "Ctrl+C", width)) { ImGui::SetClipboardText(editor.copy().c_str()); ImGui::CloseCurrentPopup(); }
  if (app::menuRow("Paste", "Ctrl+V", width)) {
    const char* text = ImGui::GetClipboardText();
    changed |= (text && *text) ? editor.paste(text) : editor.paste();
    ImGui::CloseCurrentPopup();
  }
  if (app::menuRow("Clear", "Delete", width)) { changed |= editor.clearCell(false); ImGui::CloseCurrentPopup(); }
  ImGui::Separator();
  if (app::menuRow(up, hasNotes ? "Shift+Q" : "Ctrl+.", width)) { changed |= editor.transpose(hasNotes, 1, false); ImGui::CloseCurrentPopup(); }
  if (app::menuRow(down, hasNotes ? "Shift+A" : "Ctrl+,", width)) { changed |= editor.transpose(hasNotes, -1, false); ImGui::CloseCurrentPopup(); }
  if (hasNotes) {
    if (app::menuRow("Up an octave", "Ctrl+Shift+Q", width)) { changed |= editor.transpose(true, 1, true); ImGui::CloseCurrentPopup(); }
    if (app::menuRow("Down an octave", "Ctrl+Shift+A", width)) { changed |= editor.transpose(true, -1, true); ImGui::CloseCurrentPopup(); }
  }
  ImGui::Separator();
  if (app::menuRow("Interpolate...", "Ctrl+I", width)) {
    const std::string problem = app::openInterpolate(session->interpolate, editor);
    if (!problem.empty()) session->editStatus = problem;
    ImGui::CloseCurrentPopup();
  }
  if (app::menuRow("Randomize...", "Ctrl+R", width)) stub("Randomize");
  if (hasNotes && app::menuRow("Chord pool...", "Alt+C", width)) stub("The chord pool");
  if (app::menuRow("Chord palette...", "Ctrl+Alt+C", width)) { session->chordPalette.open = true; ImGui::CloseCurrentPopup(); }
  if (app::menuRow("Chord progression...", "Ctrl+Alt+P", width)) {
    app::showChordBuilder(session->chordBuilder, editor.lane(), editor.tick(), std::max(1, doc.project().song.beatsPerBar) * std::max(1, doc.project().song.ticksPerBeat));
    ImGui::CloseCurrentPopup();
  }
  if (!app::isCodeLane(doc.project(), editor.lane()) && laneMachine(doc, editor.lane()) != "master" && editor.patternHere() && app::menuRow("As code...", "", width)) {
    app::showPatternCode(session->patternCode, editor, from, to);
    ImGui::CloseCurrentPopup();
  }
  ImGui::Separator();
  const int at = editor.cell();
  if (at >= 0 && at < static_cast<int>(columns.size()) && columns[static_cast<std::size_t>(at)].kind == ColumnKind::Cmd && app::menuRow("What does this command do?", "", width)) stub("Command help");
  if (app::menuRow("Machine help", "Ctrl+Alt+H", width)) { session->machineHelp.open = !session->machineHelp.open; ImGui::CloseCurrentPopup(); }
  ImGui::EndPopup();
  if (changed) {
    const std::vector<std::string> problems = syncLanes(doc, player.engine());
    session->editStatus = problems.empty() ? std::string() : problems.front();
  }
}

// The id of the machine a lane plays (empty when there is no such lane).
std::string laneMachine(const Document& doc, const std::string& laneId) {
  for (const Lane& l : doc.project().lanes) if (l.id == laneId) return l.instrument;
  return {};
}

// Ctrl+Alt+Up/Down: one more (+1) or one fewer (-1) Note + Vol pair for a machine (on the Pattern screen the machine of the lane the cursor is in, on
// the Instrument screen the machine on show). The last pair only goes when it is empty everywhere in the machine's lanes: nothing written is ever
// thrown away by a key. Returns the message for the status line.
std::string changeNoteColumns(Session* session, Document& doc, Player& player, const std::string& machineId, int direction) {
  const Instrument* machine = nullptr;
  for (const Instrument& i : doc.project().instruments) if (i.id == machineId) machine = &i;
  std::vector<std::string> laneIds;   // the lanes that play it
  for (const Lane& l : doc.project().lanes) if (l.instrument == machineId) laneIds.push_back(l.id);
  if (!machine || laneIds.empty()) return machineId + " has no lane to hold note columns.";
  const std::vector<Column> columns = player.engine().laneColumns(laneIds.front());
  std::vector<std::size_t> notes;
  for (std::size_t i = 0; i < columns.size(); i++) if (columns[i].kind == ColumnKind::Note) notes.push_back(i);
  if (notes.empty()) return machineId + " has no note columns.";
  if (direction > 0 && machine->noteColumns >= 8) return "A machine has at most eight note columns.";
  if (direction < 0) {
    if (notes.size() < 2) return "A machine keeps at least one note column.";
    const std::size_t last = notes.back();
    const bool hasVel = last + 1 < columns.size() && columns[last + 1].kind == ColumnKind::Vel;
    for (const std::string& laneId : laneIds) {
      for (const std::vector<std::string>& row : session->rows.of(laneId)) {
        for (const std::size_t c : {last, last + 1}) {
          if (c == last + 1 && !hasVel) continue;
          if (c < row.size() && row[c].find_first_not_of('.') != std::string::npos) return "The last note column has notes in it: clear them first.";
        }
      }
    }
  }
  doc.apply(std::make_unique<SetNoteColumns>(machine->id, machine->noteColumns + direction));
  const std::vector<std::string> problems = syncLanes(doc, player.engine());
  return problems.empty() ? machine->id + ": " + std::to_string(machine->noteColumns) + (machine->noteColumns == 1 ? " note column." : " note columns.") : problems.front();
}

void drawFrame(Session* session, const Options& options, const std::string& status, float& meterL, float& meterR, std::map<ImGuiKey, int>& held,
               int& octave, std::string& selectedLane, bool& follow, int& playFromRequest) {
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  ImGui::Begin("wax", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

  if (!session) {
    ImGui::TextUnformatted("Drop a .wax, .xm or .it file on the window to open it.");
    if (!status.empty()) ImGui::TextColored(ImVec4(0.89f, 0.64f, 0.29f, 1), "%s", status.c_str());
    ImGui::End();
    return;
  }
  Player& player = *session->player;
  Document& doc = *session->doc;
  CellEditor& editor = *session->editor;
  const Song& song = doc.project().song;
  session->rows.update(doc);   // the table shows the song as it is edited

  bool requestSave = false;   // the File menu or Ctrl+S

  const HeaderState headerState = drawHeader(session, follow, requestSave);
  const bool playing = headerState.playing;
  const int tick = headerState.tick, perBeat = headerState.perBeat, perBar = headerState.perBar;

  ImGuiIO& io = ImGui::GetIO();
  const bool ctrl = io.KeyCtrl;
  editor.setPastEnd(session->screen == Screen::Song);   // (only the arrangement's caret may go past the song's end; the other screens bring it back)
  KeyboardEnv keyboard{octave, follow, playFromRequest, selectedLane, held, requestSave, playing};
  const bool edited = handleKeyboard(session, keyboard);
  if (edited) {
    syncParams(doc, player.engine());   // (an undo or redo may have put a parameter or a drawing back: the engine has to hear of it)
    syncData(doc, player.engine());
    const std::vector<std::string> problems = syncLanes(doc, player.engine());
    session->editStatus = problems.empty() ? std::string() : problems.front();
  }
  // the cursor's columns follow the lane as it is now (a Note + Vol pair added or taken away, an exposed parameter, an undo): the editor keeps its own copy
  if (!editor.lane().empty()) editor.setLane(editor.lane(), player.engine().laneColumns(editor.lane()));
  const double now = ImGui::GetTime();
  for (auto it = session->releaseAt.begin(); it != session->releaseAt.end();) {   // the notes whose time has come
    if (it->first <= now) { player.ring().push({LiveCommand::NoteOff, it->second, 0}); it = session->releaseAt.erase(it); }
    else ++it;
  }
  for (auto it = held.begin(); it != held.end();) {   // a held key lets go when it is up (or the text box took the keyboard); a note the machine keeps for at least its preview time is released then
    if (!ImGui::IsKeyDown(it->first) || io.WantTextInput) {
      const Session::HeldKey since = session->heldSince[it->first];
      const double due = since.since + since.previewMs / 1000.0;
      if (now < due) session->releaseAt.push_back({due, it->second});
      else player.ring().push({LiveCommand::NoteOff, it->second, 0});
      session->heldSince.erase(it->first);
      it = held.erase(it);
    } else {
      ++it;
    }
  }

  // The screens, as in the web app's rail: Song (the arrangement), Pattern, Instrument, Info, Config. F1, F2, F3, F10 and F11 switch.
  const float scale = ImGui::GetStyle().FontScaleDpi;
  {   // (the F keys work from a text box too, as the web: they type nothing)
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) {
      if (io.KeyShift) {   // Shift+F1: the help of the node picked in the graph
        for (const Instrument& inst : doc.project().instruments) {
          if (inst.id != session->panel.instrument) continue;
          for (const GraphNode& n : inst.graph.nodes) if (n.id == session->panel.node) app::showNodeHelp(session->nodeHelp, n.type);
        }
      } else {
        session->screen = Screen::Song;
      }
    }
    if (!io.WantTextInput && session->screen == Screen::Instrument && ctrl && io.KeyAlt && !io.KeyShift) {   // Ctrl+Alt+Up/Down: a Note + Vol pair more or fewer for the machine on show
      const int direction = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? -1 : 0;
      if (direction != 0) session->editStatus = changeNoteColumns(session, doc, player, session->panel.instrument, direction);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) session->screen = Screen::Pattern;
    if (ImGui::IsKeyPressed(ImGuiKey_F3, false)) session->screen = Screen::Instrument;
    if (ImGui::IsKeyPressed(ImGuiKey_F4, false)) session->screen = Screen::Sample;
    if (ImGui::IsKeyPressed(ImGuiKey_F10, false)) session->screen = Screen::Info;
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) session->screen = Screen::Config;
    if (!io.WantTextInput && io.KeyAlt && !ctrl) {   // Alt+Up / Alt+Down: the tempo a bpm up or down (Alt+Shift: ten), on every screen, as in the web
      const double step = io.KeyShift ? 10 : 1;
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) nudgeTempo(session, step);
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) nudgeTempo(session, -step);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F12, false)) app::drawStatsSet(!app::drawStatsOn());   // (a tool for me: what a frame costs to draw)
  }
  const bool mixerShown = session->showMixer && (session->screen == Screen::Song || session->screen == Screen::Pattern || session->screen == Screen::Instrument);
  const float statusH = ImGui::GetTextLineHeightWithSpacing() + 6 * scale;
  const float below = -(statusH + (mixerShown ? app::mixerHeight() + app::mixerGripHeight() : 0.0f));
  drawRail(session, scale, below, meterL, meterR);
  ImGui::SameLine();
  const float railGap = gFileX > 0 ? std::max(0.0f, gFileX - ImGui::GetCursorScreenPos().x) : 0.0f;   // the browser's tabs start where the File word does
  ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x + railGap, ImGui::GetCursorScreenPos().y));
  // The browser, down the left of every screen as in the web app: tabs for the lists (patterns, machines, samples), and under them
  // the options of the screen being shown (the Song screen's lane tools).
  const Lane* listed = nullptr;
  for (const Lane& l : doc.project().lanes) if (l.id == selectedLane) listed = &l;
  if (!listed) for (const Lane& l : doc.project().lanes) if (l.id != kMaster) { listed = &l; selectedLane = l.id; break; }   // none picked yet: the first lane
  app::PatternListResult listed2;
  std::string laneInstrument;
  FrameContext frame{session, options, player, doc, editor, song, selectedLane, laneInstrument, playing, tick, follow, playFromRequest, held, octave, perBeat, perBar, scale, statusH, mixerShown};
  if (session->sampleView.loadSlot >= 0 && session->screen == Screen::Sample) session->showBrowser = true;   // a sample slot waits for a file from it
  if (session->showBrowser) drawBrowser(frame, listed, listed2, railGap, below);
    bool listEdited = false;
    if (listed) editor.setLane(listed->id, player.engine().laneColumns(listed->id));
    if (listed2.create) listEdited |= editor.createPatternHere();
    if (listed && listed2.length > 0) {   // the length box: the pattern and its placements
      Lane copy = *listed;
      seq::Context context;
      context.length = doc.project().song.length;
      context.blankRow = app::blankRowOf(player.engine(), copy.id);
      if (seq::setPatternLength(copy, context, session->patternList.picked, listed2.length)) {
        doc.apply(std::make_unique<SetLaneSequence>(copy, "pattern length"));
        session->editStatus = "Pattern is " + std::to_string(listed2.length) + " rows, with all its placements.";
        listEdited = true;
      }
    }
    if (listed && !listed2.rename.empty()) { doc.apply(std::make_unique<RenamePattern>(listed->id, session->patternList.picked, listed2.rename)); listEdited = true; }
    if (listed && !listed2.colourFor.empty()) {
      doc.apply(std::make_unique<SetPatternColor>(listed->id, listed2.colourFor, listed2.colour));
      listEdited = true;
    }
    if (listed && listed2.clone) {
      const std::string copyId = "clone-" + std::to_string(static_cast<long long>(ImGui::GetTime() * 1000)) + "-" + std::to_string(doc.revision());
      doc.apply(std::make_unique<ClonePattern>(listed->id, session->patternList.picked, copyId));
      session->patternList.picked = copyId; listEdited = true;
    }
    std::string toPlace = listed2.place;
    if (session->screen == Screen::Song && ImGui::IsKeyPressed(ImGuiKey_Space, false) && !ImGui::GetIO().WantTextInput) toPlace = session->patternList.picked;   // Space: the outlined pattern here
    if (session->screen == Screen::Song && session->edit && !ImGui::GetIO().WantTextInput && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeyShift && listed) {
      // two hex digits: place the lane's pattern with that number here (as the web); Esc, Home and End drop a half-typed number
      for (int d = 0; d < 16; d++) {
        const ImGuiKey key = d < 10 ? static_cast<ImGuiKey>(ImGuiKey_0 + d) : static_cast<ImGuiKey>(ImGuiKey_A + d - 10);
        if (!ImGui::IsKeyPressed(key, false)) continue;
        session->seqTyped += "0123456789ABCDEF"[d];
        if (session->seqTyped.size() == 2) {
          const int number = std::stoi(session->seqTyped, nullptr, 16);
          session->seqTyped.clear();
          bool found = false;
          for (const Pattern& pat : listed->patterns) if (pat.index == number) { toPlace = pat.id; found = true; }
          if (!found) session->editStatus = "No pattern " + std::string(1, "0123456789ABCDEF"[number >> 4]) + "0123456789ABCDEF"[number & 15] + " in this lane.";
        }
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Home, false) || ImGui::IsKeyPressed(ImGuiKey_End, false)) session->seqTyped.clear();
    }
    if (!toPlace.empty()) {
      const int before = editor.tick();
      if (editor.placePatternHere(toPlace)) {
        listEdited = true;
        if (listed) for (const Pattern& pat : listed->patterns) if (pat.id == toPlace) editor.moveTo(std::min(before + static_cast<int>(pat.rows.size()), song.length - 1), editor.cell());   // on to where it ends
      }
    }
    if (session->screen == Screen::Song && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeyShift && !ImGui::GetIO().WantTextInput) {   // Ctrl+Up / Ctrl+Down step through the pattern list (on the Song screen; on the Pattern screen they move two rows)
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) app::stepPatternList(session->patternList, listed, -1);
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) app::stepPatternList(session->patternList, listed, 1);
    }
    if (listEdited) { const std::vector<std::string> problems = syncLanes(doc, player.engine()); session->editStatus = problems.empty() ? std::string() : problems.front(); }
  ImGui::BeginChild("screen", ImVec2(0, below), false);
  for (const Lane& lane : doc.project().lanes) if (lane.id == selectedLane) laneInstrument = lane.instrument;   // (after the browser: it may have picked another lane)
  app::drainRecording(session->sampleView, player.recorder());   // (a recording keeps going on every screen)
  switch (session->screen) {
    case Screen::Song: drawSongScreen(frame); break;
    case Screen::Pattern: drawPatternScreen(frame); break;
    case Screen::Instrument: drawInstrumentScreen(frame); break;
    case Screen::Sample:
      if (session->showKeys) {   // the keys at the right, as on the other screens
        const float sheetW = 300 * scale;
        ImGui::BeginChild("samplescreen", ImVec2(ImGui::GetContentRegionAvail().x - sheetW - 8 * scale, 0), false);
        app::drawSampleScreen(session->sampleView, doc, player.preview(), player.recorder(), player.rate(), scale);
        ImGui::EndChild();
        ImGui::SameLine(0, 8 * scale);
        app::drawShortcutSheet("samplekeys", app::sampleShortcuts(), 0, 0);
      } else app::drawSampleScreen(session->sampleView, doc, player.preview(), player.recorder(), player.rate(), scale);
      break;
    case Screen::Info: drawInfoScreen(frame); break;
    case Screen::Config: drawConfigScreen(frame); break;
  }
  ImGui::EndChild();
  // The keys play the machine being worked on: the lane's machine, or the one picked in the browser. A code lane has no sound of its own: there they
  // stay on the machine they last played, or else the song's first that sounds.
  const auto soundsItself = [&](const std::string& id) {
    const Instrument* machine = doc.project().findInstrument(id);
    return machine && !codelane::isCodeMachine(*machine) && std::find(session->playable.begin(), session->playable.end(), id) != session->playable.end();
  };
  std::string keysPlay = laneInstrument;
  if (!laneInstrument.empty() && !soundsItself(laneInstrument)) {
    keysPlay = session->keyjazzInstrument;
    if (!soundsItself(keysPlay)) { const auto first = std::find_if(session->playable.begin(), session->playable.end(), soundsItself); keysPlay = first == session->playable.end() ? std::string() : *first; }
  }
  if (!keysPlay.empty() && keysPlay != session->keyjazzInstrument && soundsItself(keysPlay)) {
    // Only the keys held down are let go (on the machine they were played on): AllOff would also cut what the song is playing on it.
    for (const auto& [key, note] : held) player.ring().push({LiveCommand::NoteOff, note, 0});
    held.clear();
    session->keyjazzInstrument = keysPlay;
    player.setInstrument(keysPlay);
  }
  if (session->screen == Screen::Song || session->screen == Screen::Pattern) {   // the floating parameter windows: the cursor lane's machine, and the pinned ones
    const ImGuiViewport* view = ImGui::GetMainViewport();
    const ImVec2 areaMin(view->WorkPos.x + 60 * scale, view->WorkPos.y + 40 * scale), areaMax(view->WorkPos.x + view->WorkSize.x, view->WorkPos.y + view->WorkSize.y - 40 * scale);
    if (app::drawFloatPanels(session->panel, doc, player.engine(), laneInstrument, areaMin, areaMax)) {
      syncParams(doc, player.engine());
      const std::vector<std::string> problems = syncLanes(doc, player.engine());
      if (!problems.empty()) session->editStatus = problems.front();
    }
  }
  // The code of a code lane as a floating window over the Song and Instrument screens (the Pattern screen has it beside the grid):
  // the clip under the caret when the caret is in a code lane, otherwise the code lane last shown, at the playhead while playing.
  if (session->codeFloat && (session->screen == Screen::Song || session->screen == Screen::Instrument)) {
    std::string lane = app::isCodeLane(doc.project(), editor.lane()) ? editor.lane() : session->codePanel.lane;
    if (lane.empty() || !app::isCodeLane(doc.project(), lane)) {   // (none shown yet: the song's first code lane)
      lane.clear();
      for (const Lane& l : doc.project().lanes) if (app::isCodeLane(doc.project(), l.id)) { lane = l.id; break; }
    }
    if (lane == editor.lane()) session->codeFloatTick = editor.tick();
    else if (playing) session->codeFloatTick = tick;
    ImGui::SetNextWindowSize(ImVec2(560 * scale, 420 * scale), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkPos.x + ImGui::GetMainViewport()->WorkSize.x - 600 * scale, ImGui::GetMainViewport()->WorkPos.y + 70 * scale), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Code###codefloat", &session->codeFloat, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav)) {
      if (lane.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "No code lane in this song (add a Code lane machine).");
      else if (app::drawCodePanel(session->codePanel, doc, player.engine(), lane, session->codeFloatTick, playing ? tick : -1)) syncLanes(doc, player.engine());
      session->codePanel.leave = false;
    }
    ImGui::End();
  }
  if (!session->panel.drawNode.empty()) { app::showEnvelopes(session->envelopes, laneInstrument, session->panel.drawNode); session->panel.drawNode.clear(); }
  ImGui::Separator();
  {
    const std::vector<std::string> sampleProblems = syncSamples(doc, player.engine());   // (after any edit or undo of a sample)
    if (!sampleProblems.empty()) session->editStatus = sampleProblems.front();
  }
  if (app::drawEnvelopeWindow(session->envelopes, doc, player.engine())) syncData(doc, player.engine());
  app::drawNodeHelp(session->nodeHelp);
  {   // the machine help: the cursor's lane, its columns and commands; a click writes a command into the Cmd cell under the cursor
    const Lane* helpLane = nullptr;
    for (const Lane& l : doc.project().lanes) if (l.id == editor.lane()) helpLane = &l;
    const std::vector<Column> helpColumns = helpLane ? player.engine().laneColumns(helpLane->id) : std::vector<Column>();
    int presetNumber = -1;
    const int command = app::drawMachineHelp(session->machineHelp, doc.project(), helpLane, helpColumns, -1, &presetNumber);
    if (command >= 0) {
      if (editor.writeCommand(command, presetNumber)) { char text[40]; std::snprintf(text, sizeof text, "Command %02X written.", command); session->editStatus = text; syncLanes(doc, player.engine()); }
      else session->editStatus = "Move to the Cmd column first (in a pattern).";
    }
  }
  if (!session->panel.shapeNode.empty()) { app::showShape(session->shape, laneInstrument, session->panel.shapeNode); session->panel.shapeNode.clear(); }
  if (app::drawShapeWindow(session->shape, doc)) syncData(doc, player.engine());
  if (!session->panel.tableNode.empty()) { app::showWavetable(session->table, laneInstrument, session->panel.tableNode); session->panel.tableNode.clear(); }
  if (app::drawWavetableWindow(session->table, doc, player.engine())) syncData(doc, player.engine());
  if (!session->panel.itNode.empty()) { app::showItChan(session->itchan, laneInstrument, session->panel.itNode); session->panel.itNode.clear(); }
  if (app::drawItChanWindow(session->itchan, doc, player.engine())) syncData(doc, player.engine());
  if (!session->panel.chordNode.empty()) { app::showChords(session->chords, laneInstrument, session->panel.chordNode); session->panel.chordNode.clear(); }
  if (app::drawChordWindow(session->chords, doc, player.engine())) syncData(doc, player.engine());
  if (app::drawInterpolateWindow(session->interpolate, *session->editor, doc)) {   // Ctrl+I's popup: the cells change as the curve does
    const std::vector<std::string> problems = syncLanes(doc, player.engine());
    if (!problems.empty()) session->interpolate.message = problems.front();
  }
  if (!session->interpolate.message.empty()) { session->editStatus = session->interpolate.message; session->interpolate.message.clear(); }
  if (app::drawPresetPopup(session->presetPopup, *session->editor, doc, player.engine())) {   // Ctrl+P's popup: a preset written (or saved)
    const std::vector<std::string> problems = syncLanes(doc, player.engine());
    if (!problems.empty()) session->presetPopup.message = problems.front();
  }
  if (!session->presetPopup.message.empty()) session->editStatus = std::exchange(session->presetPopup.message, std::string());
  if (app::drawSquelchWindows(session->strip.squelch, doc, player.engine(), player.ring(), playing, session->screen != Screen::Sample)) {   // squelch panels taken out of the rack
    syncParams(doc, player.engine());
    std::vector<std::string> problems = syncGraphs(doc, player.engine());
    for (const std::string& problem : syncLanes(doc, player.engine())) problems.push_back(problem);
    if (!problems.empty()) session->editStatus = problems.front();
  }
  if (std::exchange(session->strip.squelch.runStop, false)) {   // a squelch panel's RUN / STOP: the song's
    if (playing) pauseSong(session);
    else playSong(session, std::max(0, session->pausedAt));
  }
  app::drawTutorialWindow(session->tutorial);
  {
    const app::DrumWindowResult wanted = app::drawDrumWindow(gDrums);
    if (wanted.chooseLoops) gRequest = DialogRequest::DrumLoops;
    if (wanted.chooseStore) gRequest = DialogRequest::DrumStore;
    if (!wanted.show.empty()) { app::showSampleFolder(session->sampleBrowser, wanted.show); session->screen = Screen::Sample; }
  }
  app::drawPatternCodeWindow(session->patternCode, doc, player.engine());
  {   // the Chord Palette (native only): Ctrl+Alt+C opens and closes it over the Pattern screen
    app::ChordPalette& palette = session->chordPalette;
    const bool here = session->screen == Screen::Pattern;
    if (here && io.KeyCtrl && io.KeyAlt && !io.KeyShift && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_C, false)) palette.open = !palette.open;
    if (app::drawChordPalette(palette, here, app::settings().patternAll && !session->solo.on, doc, editor, player)) {
      std::vector<std::string> problems = syncGraphs(doc, player.engine());   // (the machine may have more voices)
      for (const std::string& problem : syncLanes(doc, player.engine())) problems.push_back(problem);
      if (!problems.empty()) palette.message = problems.front();
    }
    if (!palette.message.empty()) session->editStatus = std::exchange(palette.message, std::string());
  }
  {   // the chord progression builder (native only): Ctrl+Alt+P opens it on the cursor's lane
    if (io.KeyCtrl && io.KeyAlt && !io.KeyShift && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
      const Song& current = doc.project().song;
      app::showChordBuilder(session->chordBuilder, session->editor->lane(), session->editor->tick(), std::max(1, current.beatsPerBar) * std::max(1, current.ticksPerBeat));
    }
    if (app::drawChordBuilder(session->chordBuilder, doc, player.engine(), player.ring())) {
      const std::vector<std::string> problems = syncLanes(doc, player.engine());
      if (!problems.empty()) session->editStatus = problems.front();
    }
    if (std::exchange(session->chordBuilder.learnSong, false)) learnOpenedChords(*session);
  }
  if (!session->panel.gateNode.empty()) { app::showGate(session->gate, laneInstrument, session->panel.gateNode); session->panel.gateNode.clear(); }
  if (app::drawGateWindow(session->gate, doc, player.engine())) syncData(doc, player.engine());
  if (!session->panel.matrixNode.empty()) { app::showMatrix(session->matrix, laneInstrument, session->panel.matrixNode); session->panel.matrixNode.clear(); }
  if (app::drawMatrixWindow(session->matrix, doc, player.engine())) { syncData(doc, player.engine()); syncParams(doc, player.engine()); }
  if (!session->panel.vectorNode.empty()) { app::showVector(session->vector, laneInstrument, session->panel.vectorNode); session->panel.vectorNode.clear(); }
  if (!session->graphView.editCode.empty()) { session->panel.genexprNode = session->graphView.editCode; session->graphView.editCode.clear(); }   // a node's right-click "edit code"
  if (!session->panel.genexprNode.empty()) { app::showGenExpr(session->genexpr, laneInstrument, session->panel.genexprNode); session->panel.genexprNode.clear(); }
  if (app::drawGenExprWindow(session->genexpr, doc, player.engine())) syncData(doc, player.engine());
  if (app::drawVectorWindow(session->vector, doc, player.engine())) { syncData(doc, player.engine()); syncParams(doc, player.engine()); }
  if (!session->panel.dxNode.empty()) { app::showDx(session->dx, laneInstrument, session->panel.dxNode); session->panel.dxNode.clear(); }
  if (app::drawDxWindow(session->dx, doc, player.engine())) { syncData(doc, player.engine()); syncParams(doc, player.engine()); }
  if (session->mixer.hide) { session->showMixer = false; session->mixer.hide = false; }   // (the grip was pulled right down)
  session->mixer.covered = session->bildPopup.open;
  if (mixerShown && app::drawMixer(session->mixer, doc, player.engine(), selectedLane)) {
    syncParams(doc, player.engine());
    const std::vector<std::string> problems = syncLanes(doc, player.engine());
    if (!problems.empty()) session->editStatus = problems.front();
  }
  if (!session->mixer.gotoInstrument.empty()) {   // a strip's goto button: that instrument in the instrument editor
    session->instrument = session->mixer.gotoInstrument;
    session->screen = Screen::Instrument;
    session->mixer.gotoInstrument.clear();
  }
  // the delay compensation switched (Config or the status bar): every machine is compiled again, with or without the lining up (as the web)
  if (app::settings().delayComp != player.engine().delayComp()) {
    player.engine().setDelayComp(app::settings().delayComp);
    for (const Instrument& instrument : doc.project().instruments) session->recompile.insert(instrument.id);
  }
  if (!session->recompile.empty()) {   // as many as the engine takes this frame; the rest next frame
    player.engine().collectRetired();
    for (auto it = session->recompile.begin(); it != session->recompile.end();) {
      if (player.engine().sendGraph(doc.project(), *it) == "busy, try again") break;
      it = session->recompile.erase(it);
    }
  }
  {   // the wiring changed (an edit, undo or redo): the engine takes the new graph; when it cannot be compiled the change is taken back
    const std::vector<std::string> wiring = syncGraphs(doc, player.engine());
    if (!wiring.empty()) {
      session->editStatus = wiring.front();
      doc.undo();
      syncGraphs(doc, player.engine());
    }
  }
  // An instrument file picked in File > Import instrument: its samples (renamed where the song has one of the name) and the machine,
  // with a blank lane of its own, as the machine tree adds one
  if (!session->importInstrument.empty()) {
    const std::string path = session->importInstrument;
    session->importInstrument.clear();
    try {
      std::ifstream in(pathFromUtf8(path), std::ios::binary);
      if (!in) throw std::runtime_error("Could not read " + path + ".");
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      InstrumentFile file = parseInstrument(text);
      std::vector<std::string> sampleIds, instrumentIds, laneIds;
      if (doc.project().samples.is_object()) for (const auto& [id, sample] : doc.project().samples.items()) sampleIds.push_back(id);
      std::map<std::string, std::string> renamed;
      for (const auto& [sid, sample] : file.samples.items()) {
        const std::string fresh = app::uniqueName(sid, sampleIds);
        sampleIds.push_back(fresh);
        renamed[sid] = fresh;
        doc.apply(std::make_unique<AddSample>(fresh, sample));
      }
      if (file.definition.contains("samples") && file.definition["samples"].is_object()) {
        for (auto& [node, value] : file.definition["samples"].items()) {
          if (value.is_string() && renamed.count(value.get<std::string>())) value = renamed[value.get<std::string>()];
          else if (value.is_array()) for (Json& v : value) if (v.is_string() && renamed.count(v.get<std::string>())) v = renamed[v.get<std::string>()];
        }
      }
      for (const Instrument& i : doc.project().instruments) instrumentIds.push_back(i.id);
      for (const Lane& l : doc.project().lanes) laneIds.push_back(l.id);
      const std::string instrumentId = app::uniqueName(file.name.empty() || file.name == kMaster ? std::string("instrument") : file.name, instrumentIds);
      const std::string laneId = app::uniqueName(instrumentId, laneIds);
      doc.apply(std::make_unique<AddInstrument>(instrumentId, file.definition, laneId));
      if (!renamed.empty()) syncSamples(doc, player.engine());   // (the samples first: the machine plays them)
      std::vector<std::string> problems = syncGraphs(doc, player.engine());
      for (const std::string& p : syncLanes(doc, player.engine())) problems.push_back(p);
      session->editStatus = problems.empty() ? "Imported " + instrumentId + (renamed.empty() ? "." : " and " + std::to_string(renamed.size()) + " sample" + (renamed.size() == 1 ? "." : "s.")) : problems.front();
      const Instrument& added = doc.project().instruments.back();
      if (added.id != kMaster && !added.isMeta) session->playable.push_back(added.id);
      session->handoff.openLane(laneId);
      session->instrument = instrumentId;
    } catch (const std::exception& e) { session->editStatus = e.what(); }
  }

  // The machine tree: a new instrument of the kind picked, with a blank lane of its own
  if (session->wantTree) { session->wantTree = false; app::openMachineTree(); }
  {
    std::vector<std::string> sampleIds;   // the project's own samples (not the tap pool's slots): what a machine that plays samples is given
    if (doc.project().samples.is_object()) for (const auto& [id, sample] : doc.project().samples.items()) if (!isPoolSample(id)) sampleIds.push_back(id);
    const std::string kind = app::drawMachineTree(!sampleIds.empty());
    const Json definition = kind.empty() ? Json() : app::machineJson(kind, app::takesSampleBank(kind) ? std::vector<std::string>{} : sampleIds);
    if (!definition.is_null()) {
      std::vector<std::string> instrumentIds, laneIds;
      for (const Instrument& i : doc.project().instruments) instrumentIds.push_back(i.id);
      for (const Lane& l : doc.project().lanes) laneIds.push_back(l.id);
      const std::string instrumentId = app::uniqueName(kind, instrumentIds);
      std::string laneBase = instrumentId;   // a second lane for 'clap2' is 'clap3', not 'clap22'
      if (std::find(laneIds.begin(), laneIds.end(), laneBase) != laneIds.end()) { while (!laneBase.empty() && std::isdigit(static_cast<unsigned char>(laneBase.back()))) laneBase.pop_back(); if (laneBase.empty()) laneBase = instrumentId; }
      const std::string laneId = app::uniqueName(laneBase, laneIds);
      doc.apply(std::make_unique<AddInstrument>(instrumentId, definition, laneId));
      std::vector<std::string> problems = syncGraphs(doc, player.engine());   // the machine first (it gives its parameters their slots), then its lane
      for (const std::string& p : syncLanes(doc, player.engine())) problems.push_back(p);
      session->editStatus = problems.empty() ? "Added " + instrumentId + "." : problems.front();
      const Instrument& added = doc.project().instruments.back();
      if (added.id != kMaster && !added.isMeta) session->playable.push_back(added.id);
      session->handoff.openLane(laneId);
      session->instrument = instrumentId;
    }
  }

  // The status bar, as the web's footer: what the keyboard is doing, the cursor, the last message, undo and redo; at the right the audio
  // load, the mixer toggle, the limiter, panic and the theme.
  {
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - statusH + 3 * scale);
    ImDrawList* bar = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    bar->AddLine(ImVec2(ImGui::GetWindowPos().x, at.y - 3 * scale), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), at.y - 3 * scale), app::lineAlpha(120));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.85f);   // a smaller face, so more fits along the bar
    // Three columns that never push each other: the left one (cursor, messages) is cut off where the middle one begins, the middle
    // one (the build's date and commit) is centred and shown only when it fits clear of the right-hand group, which ends at the
    // window's edge. The right group's width is last frame's.
    static float rightWidth = 520 * scale;
    const char* build = WAX_BUILD_DATE "  " WAX_BUILD_HASH;
    const float barLeft = ImGui::GetWindowPos().x, barWidth = ImGui::GetWindowWidth(), columnGap = 20 * scale;
    const float rightColumn = barLeft + barWidth - rightWidth - 10 * scale;
    const float buildWidth = ImGui::CalcTextSize(build).x;
    const float buildX = barLeft + (barWidth - buildWidth) * 0.5f;
    const bool showBuild = buildX + buildWidth + columnGap <= rightColumn;
    const float leftColumnEnd = (showBuild ? buildX : rightColumn) - columnGap;
    ImGui::PushClipRect(ImVec2(barLeft, at.y - 3 * scale), ImVec2(std::max(barLeft, leftColumnEnd), at.y + statusH), true);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kText), "%d.%d  %d/%d", tick / perBar + 1, tick % perBar / perBeat + 1, tick, song.length);   // bar.beat  tick/length
    ImGui::SameLine(0, 14 * scale);
    if (session->edit) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kWarm), "EDIT");
    else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "Enter: edit");
    ImGui::SameLine(0, 14 * scale);
    if (session->screen == Screen::Song) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "%s", app::describeSongCursor(doc.project(), selectedLane, editor.tick()).c_str());
    else {
      std::string where;   // which pattern the cursor is in, and which placement of it ("01 pat01 - 2nd of 3 in this lane - row 3/16")
      for (const Lane& l : doc.project().lanes) {
        if (l.id != editor.lane()) continue;
        const Placement* under = seq::placementAt(l, editor.tick());
        const Pattern* pat = under ? seq::patternOf(l, under->pattern) : nullptr;
        if (!pat) { where = "  no pattern"; break; }
        int nth = 0, total = 0;
        for (const Placement& p : l.placements) if (p.pattern == under->pattern) { total++; if (p.start <= under->start) nth++; }
        char text[160];
        std::snprintf(text, sizeof text, "  %02X \"%s\" \xc2\xb7 %d of %d in this lane \xc2\xb7 row %d/%d", pat->index, pat->name.c_str(), nth, total, editor.tick() - under->start + 1, std::min(under->length, static_cast<int>(pat->rows.size())));
        where = text;
        break;
      }
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "%s  tick %d  octave %d%s", selectedLane.c_str(), editor.tick(), octave, where.c_str());
    }
    ImGui::SameLine(0, 14 * scale);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kDimText), "undo: %s  redo: %s", doc.canUndo() ? doc.undoLabel().c_str() : "-", doc.canRedo() ? doc.redoLabel().c_str() : "-");
    if (!session->editStatus.empty()) {
      ImGui::SameLine(0, 14 * scale);
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(app::kWarm), "%s", session->editStatus.c_str());
    }
    ImGui::PopClipRect();
    if (showBuild) ImGui::GetWindowDrawList()->AddText(ImVec2(buildX, ImGui::GetItemRectMin().y), app::kDimText, build);
    ImGui::SameLine(rightColumn - barLeft);   // (the right column always starts in the same place: its last width from the edge)
    const float rightStart = ImGui::GetCursorPosX();
    if (session->audio) {
      const double load = session->audio->load();
      // The numbers are right-aligned in cells as wide as their largest value, so what follows them stays where it is.
      const ImVec4 colour = ImGui::ColorConvertU32ToFloat4(load > 0.7 ? app::kWarm : app::kDimText);
      const auto cell = [&](const char* label, const char* widest, const char* value) {
        const float width = ImGui::CalcTextSize(widest).x;
        ImGui::TextColored(colour, "%s", label);
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + width - ImGui::CalcTextSize(value).x);
        ImGui::TextColored(colour, "%s", value);
      };
      char cpu[16], late[16], cores[24];
      std::snprintf(cpu, sizeof cpu, "%.0f%%", 100 * load);
      std::snprintf(cores, sizeof cores, "%.1f/%d", session->audio->coresBusy(), session->audio->coresAvailable());
      std::snprintf(late, sizeof late, "%ld", session->audio->lateBuffers());
      cell("cpu ", "100%", cpu);
      ImGui::SameLine(0, 0);
      cell("  cores ", "00.0/00", cores);
      ImGui::SameLine(0, 0);
      cell("  late ", "0000", late);
      ImGui::SameLine(0, 14 * scale);
    }
    if (app::iconButton("browser-toggle", "Browser: the patterns and machines, down the left of every screen (Alt+B)", session->showBrowser, 16)) session->showBrowser = !session->showBrowser;
    ImGui::SameLine(0, 10 * scale);
    if (app::iconButton("mixer-toggle", "Mixer: a fader for each lane, along the bottom of the Song, Pattern and Instrument screens", session->showMixer, 16)) session->showMixer = !session->showMixer;
    ImGui::SameLine(0, 10 * scale);
    if (app::textButton("params", session->panel.followOpen)) session->panel.followOpen = !session->panel.followOpen;   // the floating parameter window of the cursor lane's machine (Song and Pattern screens)
    ImGui::SameLine(0, 10 * scale);
    if (app::textButton("code", session->codeFloat)) session->codeFloat = !session->codeFloat;   // the floating code window (Song and Instrument screens)
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The code of a code lane in a floating window over the Song and Instrument screens (Ctrl+Alt+L)");
    ImGui::SameLine(0, 10 * scale);
    if (app::textButton("latency", app::settings().delayComp)) { app::settings().delayComp = !app::settings().delayComp; app::saveSettings(); }   // (taken up below, as from Config)
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Latency compensation. Some nodes (spectral effects, oversampling) work on bigger chunks of audio and so come out a little late. With this on, everything quicker is held back to match the slowest, so all the nodes stay in time with each other. Click to switch it on or off (also in Config).");
    ImGui::SameLine(0, 10 * scale);
    const double limitOn = player.engine().registry().slotOf("master.m.limit") >= 0 ? player.engine().registry().get("master.m.limit") : 0;
    if (app::textButton("Lim", limitOn > 0.5)) { doc.apply(std::make_unique<SetParam>("master", "m", "limit", limitOn > 0.5 ? 0.0 : 1.0)); syncParams(doc, player.engine()); }
    ImGui::SameLine(0, 10 * scale);
    if (app::textButton("panic")) {   // every sounding note on every machine stops, and the keys held are let go (as the web)
      player.ring().push({LiveCommand::Panic, 0, 0});
      held.clear();
      session->heldSince.clear();
      session->releaseAt.clear();
    }
    ImGui::SameLine(0, 14 * scale);
    ImGui::SetNextItemWidth(110 * scale);
    if (ImGui::BeginCombo("##theme", app::themeName(app::themeIndex()), ImGuiComboFlags_HeightLarge)) {
      for (int i = 0; i < app::themeCount(); i++) {
        if (ImGui::Selectable(app::themeName(i), i == app::themeIndex())) { app::setTheme(i); saveTheme(); }
      }
      ImGui::EndCombo();
    }
    rightWidth = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x - rightStart;
    ImGui::PopFont();
  }
  ImGui::End();
}

// "enter,down,ctrl+z,4,7" -> key events, one key every two frames (down, then up).
ImGuiKey keyNamed(const std::string& name) {
  static const std::map<std::string, ImGuiKey> named = {
      {"enter", ImGuiKey_Enter}, {"up", ImGuiKey_UpArrow}, {"down", ImGuiKey_DownArrow}, {"left", ImGuiKey_LeftArrow},
      {"right", ImGuiKey_RightArrow}, {"delete", ImGuiKey_Delete}, {"backspace", ImGuiKey_Backspace}, {"insert", ImGuiKey_Insert},
      {"equal", ImGuiKey_Equal}, {"pagedown", ImGuiKey_PageDown}, {"pageup", ImGuiKey_PageUp}, {"space", ImGuiKey_Space},
      {"tab", ImGuiKey_Tab}, {"period", ImGuiKey_Period}, {"comma", ImGuiKey_Comma}, {"slash", ImGuiKey_Slash}, {"home", ImGuiKey_Home}, {"end", ImGuiKey_End}, {"escape", ImGuiKey_Escape}, {"f1", ImGuiKey_F1}, {"f2", ImGuiKey_F2}, {"f3", ImGuiKey_F3}, {"f4", ImGuiKey_F4},
      {"f5", ImGuiKey_F5}, {"f6", ImGuiKey_F6}, {"f7", ImGuiKey_F7}, {"f8", ImGuiKey_F8}, {"f9", ImGuiKey_F9}, {"insert", ImGuiKey_Insert}};
  const auto found = named.find(name);
  if (found != named.end()) return found->second;
  if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (name[0] - '0'));
  if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') return static_cast<ImGuiKey>(ImGuiKey_A + (name[0] - 'a'));
  return ImGuiKey_None;
}

// "100,200;150,220" -> a click at each place, one every six frames: the pointer moves, goes down two frames later and up two after that.
void feedClicks(const std::string& script, int frame) {
  std::vector<std::pair<float, float>> places;
  std::vector<int> buttons;   // 0 left, 1 right ("r:x,y")
  std::stringstream stream(script);
  for (std::string item; std::getline(stream, item, ';');) {
    float x = 0, y = 0;
    const bool right = item.rfind("r:", 0) == 0;
    if (std::sscanf(item.c_str() + (right ? 2 : 0), "%f,%f", &x, &y) == 2) { places.emplace_back(x, y); buttons.push_back(right ? 1 : 0); }
  }
  const int index = frame / 6, phase = frame % 6;
  if (index < 0 || index >= static_cast<int>(places.size())) return;
  ImGuiIO& io = ImGui::GetIO();
  if (phase == 0) io.AddMousePosEvent(places[static_cast<std::size_t>(index)].first, places[static_cast<std::size_t>(index)].second);
  if (phase == 2) io.AddMouseButtonEvent(buttons[static_cast<std::size_t>(index)], true);
  if (phase == 4) io.AddMouseButtonEvent(buttons[static_cast<std::size_t>(index)], false);
}

// "x1,y1;x2,y2" -> the mouse goes to the first place, presses, moves to the second over six frames and stays pressed (a screenshot then shows
// a drag in progress; with ";release" added the button is let go after it).
void feedDrag(const std::string& script, int frame) {
  float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
  if (std::sscanf(script.c_str(), "%f,%f;%f,%f", &x1, &y1, &x2, &y2) != 4) return;
  const bool release = script.find(";release") != std::string::npos;   // "x1,y1;x2,y2;release": let go at the end
  ImGuiIO& io = ImGui::GetIO();
  if (script.find(";shift") != std::string::npos) io.AddKeyEvent(ImGuiMod_Shift, true);   // (";shift": Shift is held throughout)
  if (frame == 0) io.AddMousePosEvent(x1, y1);
  if (frame == 2) io.AddMouseButtonEvent(0, true);
  if (release && frame == 14) io.AddMouseButtonEvent(0, false);
  if (frame >= 4 && frame <= 10) { const float t = std::min(1.0f, (frame - 4) / 6.0f); io.AddMousePosEvent(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t); }
}

void feedKeys(const std::string& script, int frame) {
  std::vector<std::string> keys;
  std::stringstream stream(script);
  for (std::string item; std::getline(stream, item, ',');) keys.push_back(item);
  ImGuiIO& io = ImGui::GetIO();
  const int index = frame / 2;
  if (index < 0 || index >= static_cast<int>(keys.size())) return;
  std::string name = keys[static_cast<std::size_t>(index)];
  bool ctrl = false, shift = false, alt = false;
  for (;;) {
    if (name.rfind("alt+", 0) == 0) { alt = true; name = name.substr(4); }
    else if (name.rfind("ctrl+", 0) == 0) { ctrl = true; name = name.substr(5); }
    else if (name.rfind("shift+", 0) == 0) { shift = true; name = name.substr(6); }
    else break;
  }
  const bool down = frame % 2 == 0;
  io.AddKeyEvent(ImGuiMod_Ctrl, ctrl && down);
  io.AddKeyEvent(ImGuiMod_Shift, shift && down);
  io.AddKeyEvent(ImGuiMod_Alt, alt && down);
  io.AddKeyEvent(keyNamed(name), down);
  if (down && name.size() == 1 && !ctrl && !alt) io.AddInputCharacter(static_cast<unsigned>(name[0]));   // (a text box that has the keyboard takes it as typing)
}

bool parse(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--rate" && more) o.rate = std::atof(argv[++i]);
    else if (a == "--threads" && more) o.threads = std::max(1, std::atoi(argv[++i]));
    else if (a == "--buffer" && more) o.buffer = std::max(0, std::atoi(argv[++i]));
    else if (a == "--midi" && more) o.midiPort = std::atoi(argv[++i]);
    else if (a == "--screenshot" && more) o.screenshot = argv[++i];
    else if (a == "--press" && more) o.press = argv[++i];
    else if (a == "--clicks" && more) o.clicks = argv[++i];
    else if (a == "--drag" && more) o.drag = argv[++i];
    else if (a == "--envelope" && more) o.envelope = argv[++i];
    else if (a == "--dx" && more) o.dxnode = argv[++i];
    else if (a == "--vector" && more) o.vectornode = argv[++i];
    else if (a == "--matrix" && more) o.matrixnode = argv[++i];
    else if (a == "--genexpr" && more) o.genexprnode = argv[++i];
    else if (a == "--itchan" && more) o.itnode = argv[++i];
    else if (a == "--machine-help") o.machineHelp = true;
    else if (a == "--screen" && more) o.screen = argv[++i];
    else if (a == "--stats") o.stats = true;
    else if (a == "--theme" && more) o.theme = argv[++i];
    else if (a == "--frames" && more) o.frames = std::max(1, std::atoi(argv[++i]));
    else if (a == "--play-from" && more) o.playFrom = std::atoi(argv[++i]);
    else if (a == "--null") o.useNull = true;
    else if (a == "--all-lanes") o.allLanes = true;
    else if (a == "--splash") { o.splash = true; o.splashForced = true; }
    else if (a == "--no-splash") o.splash = false;
    else if (a == "--no-play") o.noPlay = true;
    else if (!a.empty() && a[0] != '-' && o.path.empty()) o.path = a;
    else return false;
  }
  return true;
}

}  // namespace wax::tool

using namespace wax::tool;
using namespace wax;

int main(int argc, char** argv) {
  Options options;
  std::vector<std::string> utf8Args = app::commandLineUtf8();   // (Windows: a double-clicked file's path, with its accents)
  std::vector<char*> utf8Pointers;
  if (!utf8Args.empty()) {
    for (std::string& arg : utf8Args) utf8Pointers.push_back(arg.data());
    argc = static_cast<int>(utf8Pointers.size());
    argv = utf8Pointers.data();
  }
  if (!parse(argc, argv, options)) {
    std::printf("usage: wax-app [song.wax] [--rate hz] [--threads n] [--midi n] [--null] [--screenshot out.bmp [--frames n] [--play-from tick]]\n");
    return 1;
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::printf("SDL: %s\n", SDL_GetError());
    return 2;
  }
  app::loadSettings();   // (before the window: it opens at the size it had when it was last closed)
  // Where it opens: on the screen it was last on when that screen is still there (a second screen may be switched off), else on the
  // main one. Its size is kept inside that screen's usable area (the taskbar left out, room for the title bar): a size saved on a
  // bigger screen, or while being maximised or snapped, would put the title bar and the edges off the screen.
  const auto usableOf = [](SDL_DisplayID display, SDL_Rect& area) { return display && SDL_GetDisplayUsableBounds(display, &area) && area.w >= 640 && area.h >= 400; };
  const auto fitsIn = [](const SDL_Rect& area, int w, int h) { return w <= area.w - 40 && h <= area.h - 60; };
  app::Settings& startup = app::settings();
  SDL_Rect area{0, 0, 0, 0};
  SDL_DisplayID home = 0;
  if (startup.windowX > -100000) {
    const SDL_Point corner{startup.windowX + 40, startup.windowY + 40};
    const SDL_DisplayID last = SDL_GetDisplayForPoint(&corner);
    SDL_Rect bounds;
    if (last && SDL_GetDisplayBounds(last, &bounds) && SDL_PointInRect(&corner, &bounds)) home = last;   // (the nearest screen is not the same screen)
  }
  const bool onLast = home != 0 && usableOf(home, area);
  if (!onLast) { home = SDL_GetPrimaryDisplay(); if (!usableOf(home, area)) area = SDL_Rect{0, 0, 0, 0}; }
  const int openW = area.w ? std::min(startup.windowWidth, area.w - 40) : startup.windowWidth, openH = area.h ? std::min(startup.windowHeight, area.h - 60) : startup.windowHeight;
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Wax");
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, openW);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, openH);
  const bool keepPlace = onLast && startup.windowX >= area.x && startup.windowY >= area.y && startup.windowX + openW <= area.x + area.w && startup.windowY + openH <= area.y + area.h;
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, keepPlace ? startup.windowX : static_cast<Sint64>(SDL_WINDOWPOS_CENTERED_DISPLAY(home)));
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, keepPlace ? startup.windowY : static_cast<Sint64>(SDL_WINDOWPOS_CENTERED_DISPLAY(home)));
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_MAXIMIZED_BOOLEAN, startup.windowMaximised);
  SDL_Window* window = SDL_CreateWindowWithProperties(props);
  SDL_DestroyProperties(props);
  SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
  if (renderer) { app::iconsInit(renderer); app::setWindowIcon(window, "wax-icon"); }
  if (!renderer) {
    std::printf("SDL: %s\n", SDL_GetError());
    return 2;
  }
  SDL_SetRenderVSync(renderer, 1);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  if (!options.screenshot.empty()) ImGui::GetIO().MouseDoubleClickTime = 5.0f;   // (the headless harness clicks slowly: two of its clicks still make a double-click)
  ImGui::GetIO().IniFilename = nullptr;
  float scale = SDL_GetWindowDisplayScale(window);
  if (scale <= 0) scale = 1;
  app::loadFonts();
  app::applyTheme(scale);
  loadTheme();
  if (!options.theme.empty()) app::setThemeByName(options.theme.c_str());
  if (options.allLanes) app::settings().patternAll = true;
  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);

  std::unique_ptr<Session> session;
  std::string status;
  const auto showScreenOption = [&] {   // --screen: the screen a headless run starts on
    if (options.screen == "song") session->screen = Screen::Song;
    else if (options.screen == "instrument") session->screen = Screen::Instrument;
    else if (options.screen == "sample") session->screen = Screen::Sample;
    else if (options.screen == "info") session->screen = Screen::Info;
    else if (options.screen == "config") session->screen = Screen::Config;
  };
  const auto open = [&](const std::string& path) {
    session.reset();   // the old sound stops before the new song is built
    try {
      const auto endsWith = [&](const char* suffix, const char* upper) { const std::size_t n = std::char_traits<char>::length(suffix); return path.size() > n && (path.compare(path.size() - n, n, suffix) == 0 || path.compare(path.size() - n, n, upper) == 0); };
      if (endsWith(".xm", ".XM")) session = std::make_unique<Session>(app::projectFromXmFile(path), std::string(), options);   // a tracker module opens as a new song
      else if (endsWith(".it", ".IT")) session = std::make_unique<Session>(app::projectFromItFile(path), std::string(), options);
      else session = std::make_unique<Session>(path, options);
      showScreenOption();
      std::string title = "Wax - " + session->project.song.name;
      SDL_SetWindowTitle(window, title.c_str());
      status.clear();
      app::rememberRecent(path);
    } catch (const std::exception& e) {
      status = std::string("Could not open ") + path + ": " + e.what();
      SDL_SetWindowTitle(window, "Wax");
    }
  };
  if (!options.path.empty()) open(options.path);
  else {   // no file given: a new, empty song (File > Open, or a file dropped on the window, replaces it)
    try { session = std::make_unique<Session>(blankProject(), std::string(), options); SDL_SetWindowTitle(window, "Wax - untitled"); showScreenOption(); }
    catch (const std::exception& e) { status = std::string("Could not start a new song: ") + e.what(); }
  }

  float meterL = 0, meterR = 0;
  std::map<ImGuiKey, int> held;
  int octave = 3, playFromRequest = -1, frame = 0;
  std::string selectedLane;
  bool follow = app::settings().follow, running = true;
  app::drawStatsSet(options.stats);
  bool showSplash = options.splash && (options.splashForced || (options.screenshot.empty() && !options.useNull));
  if (options.noPlay) {}
  else if (session && !options.screenshot.empty() && options.playFrom >= 0)
    session->player->ring().push({LiveCommand::Play, options.playFrom, 1});
  else if (session && !options.screenshot.empty())
    session->player->ring().push({LiveCommand::Play, 0, 1});

  while (running) {
    for (SDL_Event event; SDL_PollEvent(&event);) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_QUIT) running = false;
      if (event.type == SDL_EVENT_WINDOW_MOVED && !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN))) {   // where it is (and so which screen)
        app::settings().windowX = event.window.data1;
        app::settings().windowY = event.window.data2;
      }
      if (event.type == SDL_EVENT_WINDOW_RESIZED || event.type == SDL_EVENT_WINDOW_MAXIMIZED || event.type == SDL_EVENT_WINDOW_RESTORED) {   // remembered (saved when the app closes)
        app::Settings& cfg = app::settings();
        cfg.windowMaximised = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
        int w = 0, h = 0;
        const bool whole = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
        // (a size as big as the screen it is on is a maximise or a snap on its way, not a size to open at)
        SDL_Rect here;
        if (!cfg.windowMaximised && !whole && SDL_GetWindowSize(window, &w, &h) && w >= 640 && h >= 400 && (!usableOf(SDL_GetDisplayForWindow(window), here) || fitsIn(here, w, h))) { cfg.windowWidth = w; cfg.windowHeight = h; }
      }
      if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) open(event.drop.data);
    }
    app::drawStatsFrameStart();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    if (!options.clicks.empty() && frame >= 4) feedClicks(options.clicks, frame - 4);
    if (!options.drag.empty() && frame >= 4) feedDrag(options.drag, frame - 4);
    if (!options.dxnode.empty() && frame == 3 && session) {
      const std::size_t dot = options.dxnode.find('.');
      app::showDx(session->dx, options.dxnode.substr(0, dot), options.dxnode.substr(dot + 1));
    }
    if (options.machineHelp && frame == 3 && session) session->machineHelp.open = true;
    if (!options.itnode.empty() && frame == 3 && session) {
      const std::size_t dot = options.itnode.find('.');
      app::showItChan(session->itchan, options.itnode.substr(0, dot), options.itnode.substr(dot + 1));
    }
    if (!options.genexprnode.empty() && frame == 3 && session) {
      const std::size_t dot = options.genexprnode.find('.');
      app::showGenExpr(session->genexpr, options.genexprnode.substr(0, dot), options.genexprnode.substr(dot + 1));
    }
    if (!options.matrixnode.empty() && frame == 3 && session) {
      const std::size_t dot = options.matrixnode.find('.');
      app::showMatrix(session->matrix, options.matrixnode.substr(0, dot), options.matrixnode.substr(dot + 1));
    }
    if (!options.vectornode.empty() && frame == 3 && session) {
      const std::size_t dot = options.vectornode.find('.');
      app::showVector(session->vector, options.vectornode.substr(0, dot), options.vectornode.substr(dot + 1));
    }
    if (!options.envelope.empty() && frame == 3 && session) {
      const std::size_t dot = options.envelope.find('.');
      app::showEnvelopes(session->envelopes, options.envelope.substr(0, dot), options.envelope.substr(dot + 1));
    }
    if (!options.press.empty() && frame >= 4) feedKeys(options.press, frame - 4);   // (the first frames let the window settle)
    ImGui::GetCurrentContext()->ConfigNavEnableTabbing = !(session && session->screen == Screen::Sample);   // Tab on the Sample screen goes round its own places
    app::applyFont();   // (the face chosen in Config, at its size)
    ImGui::NewFrame();
    app::drawStatsOverlay();
    drawFrame(session.get(), options, status, meterL, meterR, held, octave, selectedLane, follow, playFromRequest);
    if (showSplash) showSplash = drawSplash(SDL_GetTicks() / 1000.0, "native");
    if (!gOpenBackup.empty()) {   // a snapshot from the File menu: opened as an untitled song, so Save cannot overwrite the snapshot
      const std::string file = gOpenBackup;
      gOpenBackup.clear();
      open(file);
      if (session) { session->path.clear(); SDL_SetWindowTitle(window, ("Wax - " + session->project.song.name + " (backup)").c_str()); }
    }
    if (!gOpenRecent.empty()) {   // a song from the recent list: if it has moved since it was saved that is a warning, not an error
      const std::string file = gOpenRecent;
      gOpenRecent.clear();
      std::error_code ignored;
      if (!std::filesystem::exists(pathFromUtf8(file), ignored)) {
        const std::string warning = "Warning: " + file + " is not there any more (moved, renamed or deleted since it was last saved). Use File > Open to find it";
        if (session) session->editStatus = warning; else status = warning;
      }
      else open(file);
    }
    if (gRequest == DialogRequest::ClearArrangement || gRequest == DialogRequest::ClearPatterns) {   // New From Existing: the instruments and samples stay
      const bool patterns = gRequest == DialogRequest::ClearPatterns;
      gRequest = DialogRequest::None;
      if (session) {
        try {
          Project kept = parseProject(serializeProject(session->doc->project()));   // (a copy, as the web app does: it is not an undo step)
          if (!backupFolder().empty()) writeBackup(backupFolder(), kept.song.name, serializeProject(kept), app::settings().backupKeep, std::time(nullptr));   // (the web app snapshots 'before clear')
          for (Lane& lane : kept.lanes) { lane.placements.clear(); if (patterns) lane.patterns.clear(); }
          const std::string keptPath = session->path;
          session.reset();
          session = std::make_unique<Session>(std::move(kept), keptPath, options);
          session->editStatus = patterns ? "Cleared every pattern and the arrangement." : "Cleared the arrangement.";
        } catch (const std::exception& e) { status = std::string("Could not clear: ") + e.what(); }
      }
    }
    if (gRequest == DialogRequest::New) {   // start over with an empty song (the old one is replaced: unsaved changes are lost)
      gRequest = DialogRequest::None;
      {
        session.reset();
        try { session = std::make_unique<Session>(blankProject(), std::string(), options); status.clear(); SDL_SetWindowTitle(window, "Wax - untitled"); }
        catch (const std::exception& e) { status = std::string("Could not start a new song: ") + e.what(); }
      }
    }
    if (gRequest != DialogRequest::None) {
      static const SDL_DialogFileFilter filters[] = {{"Wax songs", "wax"}, {"All files", "*"}};
      static const SDL_DialogFileFilter openFilters[] = {{"Wax songs and tracker modules", "wax;xm;it"}, {"All files", "*"}};
      static const SDL_DialogFileFilter wavFilter[] = {{"WAV audio", "wav"}};
      static DialogKind saveKind = DialogKind::Save, exportKind = DialogKind::Export, mp4Kind = DialogKind::ExportMp4;
      static const SDL_DialogFileFilter mp4Filter[] = {{"MP4 video", "mp4"}};
      static DialogKind demosKind = DialogKind::DemosFolder, chordLogKind = DialogKind::ChordLogFolder, drumLoopsKind = DialogKind::DrumLoops, drumStoreKind = DialogKind::DrumStore;
      static DialogKind instExportKind = DialogKind::InstrumentExport, instImportKind = DialogKind::InstrumentImport;
      static const SDL_DialogFileFilter instFilter[] = {{"Wax instruments", "waxi"}, {"All files", "*"}};
      if (gRequest == DialogRequest::Open) SDL_ShowOpenFileDialog(dialogDone, nullptr, window, openFilters, 2, nullptr, false);
      else if (gRequest == DialogRequest::DemosFolder) {
        static std::string startIn;   // (kept alive while the dialog is open)
        startIn = demosFolder().generic_string();
        SDL_ShowOpenFolderDialog(dialogDone, &demosKind, window, startIn.empty() ? nullptr : startIn.c_str(), false);
      }
      else if (gRequest == DialogRequest::ChordLogFolder) {
        static std::string startIn;   // (kept alive while the dialog is open)
        startIn = app::chordLogFolder();
        SDL_ShowOpenFolderDialog(dialogDone, &chordLogKind, window, startIn.empty() ? nullptr : startIn.c_str(), false);
      }
      else if (gRequest == DialogRequest::DrumLoops || gRequest == DialogRequest::DrumStore) {
        static std::string startIn;   // (kept alive while the dialog is open)
        const bool loops = gRequest == DialogRequest::DrumLoops;
        const std::u8string from = (loops ? gDrums.loops : app::drumStore().parent_path()).u8string();
        startIn.assign(from.begin(), from.end());
        SDL_ShowOpenFolderDialog(dialogDone, loops ? &drumLoopsKind : &drumStoreKind, window, startIn.empty() ? nullptr : startIn.c_str(), false);
      }
      else if (session && gRequest == DialogRequest::InstrumentExport) {
        static std::string suggestion;   // (kept alive while the dialog is open)
        const std::string id = session->instrument.empty() ? std::string() : session->instrument;
        if (id.empty() || id == kMaster) session->editStatus = "Show a machine on the Instrument screen first: that is the one exported.";
        else {
          const std::filesystem::path folder = session->path.empty() ? std::filesystem::path() : pathFromUtf8(session->path).parent_path();
          { const std::u8string u = (folder / pathFromUtf8(id + kInstrumentExt)).u8string(); suggestion.assign(u.begin(), u.end()); }
          SDL_ShowSaveFileDialog(dialogDone, &instExportKind, window, instFilter, 2, suggestion.c_str());
        }
      }
      else if (session && gRequest == DialogRequest::InstrumentImport) SDL_ShowOpenFileDialog(dialogDone, &instImportKind, window, instFilter, 2, nullptr, false);
      else if (session && gRequest == DialogRequest::Export) {
        std::string suggestion = session->path.empty() ? session->project.song.name + ".wav" : session->path;
        if (suggestion.size() > 4 && suggestion.substr(suggestion.size() - 4) == ".wax") suggestion = suggestion.substr(0, suggestion.size() - 4) + ".wav";
        SDL_ShowSaveFileDialog(dialogDone, &exportKind, window, wavFilter, 1, suggestion.c_str());
      } else if (session && gRequest == DialogRequest::ExportMp4) {
        static std::string suggestion;   // (kept alive while the dialog is open)
        suggestion = session->path.empty() ? session->project.song.name + ".mp4" : session->path;
        if (suggestion.size() > 4 && suggestion.substr(suggestion.size() - 4) == ".wax") suggestion = suggestion.substr(0, suggestion.size() - 4) + ".mp4";
        SDL_ShowSaveFileDialog(dialogDone, &mp4Kind, window, mp4Filter, 1, suggestion.c_str());
      } else if (session) SDL_ShowSaveFileDialog(dialogDone, &saveKind, window, filters, 2, session->path.c_str());
      gRequest = DialogRequest::None;
    }
    {
      std::string chosen;
      DialogKind kind = DialogKind::Open;
      {
        std::lock_guard<std::mutex> lock(gAnswer.mutex);
        if (gAnswer.ready) { chosen = gAnswer.path; kind = gAnswer.kind; gAnswer.ready = false; }
      }
      if (!chosen.empty()) {
        if (kind == DialogKind::Open) open(chosen);
        else if (kind == DialogKind::DemosFolder) {
          app::settings().demosFolder = chosen;
          app::saveSettings();
          if (session) session->editStatus = "Demos folder: " + chosen;
        }
        else if (kind == DialogKind::DrumLoops) { gDrums.loops = pathFromUtf8(chosen); gDrums.done = false; }
        else if (kind == DialogKind::DrumStore) { app::settings().drumStore = chosen; app::saveSettings(); }
        else if (kind == DialogKind::ChordLogFolder) {
          app::settings().chordLogFolder = chosen;
          app::saveSettings();
          if (session) { session->chordBuilder.habitsStale = true; session->editStatus = "Chord log folder: " + chosen; }
        }
        else if (kind == DialogKind::InstrumentExport && session) {
          if (chosen.size() < 5 || chosen.substr(chosen.size() - 5) != kInstrumentExt) chosen += kInstrumentExt;
          try {
            const std::string text = serializeInstrument(session->doc->project(), session->instrument);
            std::ofstream file(pathFromUtf8(chosen), std::ios::binary | std::ios::trunc);
            file << text;
            if (!file) throw std::runtime_error("Could not write " + chosen + ".");
            session->editStatus = "Saved " + chosen + ".";
          } catch (const std::exception& e) { session->editStatus = e.what(); }
        }
        else if (kind == DialogKind::InstrumentImport && session) session->importInstrument = chosen;
        else if (kind == DialogKind::Export && session) {
          if (chosen.size() < 4 || chosen.substr(chosen.size() - 4) != ".wav") chosen += ".wav";
          startExport(*session, chosen);
        } else if (kind == DialogKind::ExportMp4 && session) {
          if (chosen.size() < 4 || chosen.substr(chosen.size() - 4) != ".mp4") chosen += ".mp4";
          startExport(*session, chosen, true);
        } else if (session) {
          if (chosen.size() < 4 || chosen.substr(chosen.size() - 4) != ".wax") chosen += ".wax";
          try {
            keepCode(session.get());
            saveProject(session->doc->project(), chosen);
            session->path = chosen;
            session->doc->markSaved();
            app::rememberRecent(chosen);
            session->editStatus = "saved " + chosen;
            logSavedChords(*session);
          } catch (const std::exception& e) {
            session->editStatus = e.what();
          }
        }
      }
    }
    if (session && session->exporting.valid() && session->exporting.wait_for(std::chrono::seconds(0)) == std::future_status::ready) session->editStatus = session->exporting.get();
    if (session) {   // the song's name in the title (it follows the name box as it is typed), an asterisk while there are unsaved changes
      static std::string shownTitle;
      const std::string title = "Wax - " + session->doc->project().song.name + (session->doc->modified() ? " *" : "");
      if (title != shownTitle) { shownTitle = title; SDL_SetWindowTitle(window, title.c_str()); }
    }
    if (session && playFromRequest >= 0) {
      playSong(session.get(), playFromRequest);
      playFromRequest = -1;
    }
    ImGui::Render();
    SDL_SetRenderDrawColor(renderer, 22, 27, 32, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    app::drawStatsFrameEnd(ImGui::GetDrawData());

    frame++;
    if (!options.screenshot.empty() && frame >= options.frames) {
      SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
      if (shot) {
        SDL_SaveBMP(shot, options.screenshot.c_str());
        SDL_DestroySurface(shot);
        std::printf("saved %s\n", options.screenshot.c_str());
      if (options.stats) std::printf("%s\n", app::drawStatsLine());
      } else {
        std::printf("SDL: %s\n", SDL_GetError());
      }
      running = false;
    }
    SDL_RenderPresent(renderer);
    if (!options.screenshot.empty()) SDL_Delay(120);   // lets the audio thread play some blocks between frames
  }

  session.reset();
  app::saveSettings();   // (the window size is kept in the settings)
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  app::iconsShutdown();
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
