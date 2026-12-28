// The computer keyboard.
#include "wax_app/app_state.h"
#include "app/sample_browser.h"

namespace wax::tool {

void keepCode(Session* session) {
  if (!app::keepTypedCode(session->codePanel, *session->doc)) return;
  const std::vector<std::string> problems = syncLanes(*session->doc, session->player->engine());
  if (!problems.empty()) session->editStatus = problems.front();
}

void playSong(Session* session, int from) {
  keepCode(session);
  session->player->ring().push({LiveCommand::Play, from, 1});
  session->pausedAt = -1;
}

void pauseSong(Session* session) {
  session->pausedAt = session->player->tick();
  session->player->ring().push({LiveCommand::Stop, 0, 1});
}

KeyFocus keyFocusOf(const Session& session) {
  KeyFocus focus;
  focus.sequenceCaret = session.edit && session.screen == Screen::Song;
  focus.gridCaret = session.edit && session.screen == Screen::Pattern && !session.interpolate.hasKeys() && !session.presetPopup.hasKeys();   // (the Interpolate and preset popups have the keys while they are open)
  focus.gridEditing = focus.gridCaret && !session.envelopes.wantsKeys();
  focus.pianoKeys = session.screen != Screen::Sample && !focus.sequenceCaret && !session.presetPopup.hasKeys();
  return focus;
}

// Enter on the Song screen (and a double-click on a pattern there): into the pattern under the caret, a new one where none is. The Pattern
// screen then shows that pattern whole. Returns true when a pattern was made (the song changed).
bool enterPatternUnderCaret(Session* session, std::string& selectedLane) {
  Document& doc = *session->doc;
  CellEditor& editor = *session->editor;
  bool edited = false;
  if (!editor.patternHere()) edited |= editor.createPatternHere();
  if (!editor.patternHere()) { session->editStatus = "No pattern here, and one cannot start here."; return edited; }
  selectedLane = editor.lane();
  session->screen = Screen::Pattern;
  session->handoff.forgetReveal();
  for (const Lane& lane : doc.project().lanes) {   // the pattern under the caret: its rows are what the Pattern screen shows
    if (lane.id != editor.lane()) continue;
    if (const Placement* p = seq::placementAt(lane, editor.tick())) {
      const Pattern* pat = seq::patternOf(lane, p->pattern);
      session->handoff.revealRows(p->start, p->start + std::min(p->length, pat ? static_cast<int>(pat->rows.size()) : p->length));
    }
  }
  session->handoff.openLane(selectedLane, editor.tick());
  return edited;
}

// Starts solo-edit on the pattern under the caret (its rows alone can be changed). False where no pattern plays at the caret.
static bool beginSoloUnderCaret(Session* session, int songLength) {
  const Project& project = session->doc->project();
  CellEditor& editor = *session->editor;
  const Lane* lane = nullptr;
  for (const Lane& l : project.lanes) if (l.id == editor.lane()) lane = &l;
  const Placement* at = lane ? seq::placementAt(*lane, editor.tick()) : nullptr;
  const Pattern* pattern = at ? seq::patternOf(*lane, at->pattern) : nullptr;
  if (!at || !pattern) return false;
  const int lo = at->start, hi = std::min(songLength, at->start + std::min(at->length, static_cast<int>(pattern->rows.size())));
  session->solo.begin(editor, lane->id, lo, hi);
  return true;
}

// The least time a note played from the keys sounds on the machine they play (Instrument::previewMs; 0: it stops with the key).
static int previewMsOf(const Session& session) {
  std::string machine = session.screen == Screen::Instrument ? session.instrument : std::string();
  if (machine.empty()) for (const Lane& lane : session.doc->project().lanes) if (lane.id == session.editor->lane()) machine = lane.instrument;
  for (const Instrument& instrument : session.doc->project().instruments) if (instrument.id == machine) return instrument.previewMs;
  return 0;
}

// The computer keyboard: the transport keys, Enter and the caret, the editing keys of the Song and Pattern screens, and the piano keys.
// Returns true when the song was changed (the engine is brought up to date afterwards).
bool handleKeyboard(Session* session, KeyboardEnv& env) {
  Player& player = *session->player;
  Document& doc = *session->doc;
  CellEditor& editor = *session->editor;
  const Song& song = doc.project().song;
  int& octave = env.octave;
  bool& follow = env.follow;
  int& playFromRequest = env.playFromRequest;
  std::string& selectedLane = env.selectedLane;
  std::map<ImGuiKey, int>& held = env.held;
  bool& requestSave = env.requestSave;
  // The computer keyboard plays notes unless a text box has it. With Enter pressed it also types into the cell under the cursor.
  ImGuiIO& io = ImGui::GetIO();
  if (session->screen == Screen::Song || session->screen == Screen::Pattern) session->edit = true;   // the caret is always there to move, on both editors (Esc only clears a selection or goes back)
  editor.setStep(app::settings().editStep);   // (rows down after a value is entered)
  bool edited = false;
  const auto focusNow = [&] { return keyFocusOf(*session); };   // (asked at each key, as Enter and the arrow keys change it within the frame)
  const bool ctrl = io.KeyCtrl;
  const bool menuOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);   // a menu has the keys while it is open
  if ((io.WantTextInput || menuOpen) && (session->screen == Screen::Song || session->screen == Screen::Pattern) && !io.InputQueueCharacters.empty() && !ctrl)
    session->editStatus = menuOpen ? "A menu has the keyboard: Esc closes it." : "A text box has the keyboard: click in the grid, or Esc, to type here.";   // (never a silent refusal)
  if (!io.WantTextInput && !menuOpen && session->screen == Screen::Song) {   // a selected curve anchor or segment takes its keys first (as the web)
    const app::CurveView::Targets targetsOf = [&](const Lane& lane) { return curveTargets(player.engine().laneColumns(lane.id), lane.instrument, player.engine().registry()); };
    const app::CurveView::KeyResult curveKeys = session->curveView.keys(targetsOf);
    if (curveKeys.edit.any) {
      doc.apply(std::make_unique<SetCurves>(curveKeys.edit.lane, curveKeys.edit.curves, curveKeys.edit.label), curveKeys.edit.fold);
      const std::vector<std::string> problems = syncLanes(doc, player.engine());
      if (!problems.empty()) session->editStatus = problems.front();
    }
    if (!curveKeys.say.empty()) session->editStatus = curveKeys.say;
    if (curveKeys.used) return false;   // (the curve edit is applied and synced already)
  }
  if (!menuOpen) {   // the transport's keys work from a text box too (the code of a code lane, as the web): they type nothing
    if (ImGui::IsKeyPressed(ImGuiKey_Pause, false)) {   // pause, or carry on from the pause
      if (player.playing()) pauseSong(session);
      else if (session->pausedAt >= 0) playSong(session, session->pausedAt);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) playSong(session, std::max(0, session->pausedAt));
    if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) { playFromRequest = editor.tick(); session->pausedAt = -1; }   // from the cursor
    if (ImGui::IsKeyPressed(ImGuiKey_F7, false)) keepCode(session), player.ring().push({LiveCommand::Row, editor.tick(), 1});   // the row under the cursor, once, all lanes together
    if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) { player.ring().push({LiveCommand::Stop, 0, 1}); session->pausedAt = -1; }
    if (ImGui::IsKeyPressed(ImGuiKey_F9, false)) follow = !follow;
  }
  // Saving, from anywhere (as the web).
  if (ctrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false)) gRequest = DialogRequest::SaveAs;
  else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) requestSave = true;
  if (requestSave) {
    requestSave = false;
    keepCode(session);
    if (session->path.empty()) gRequest = DialogRequest::SaveAs;   // a new song has no file yet
    else try {
      saveProject(doc.project(), session->path);
      doc.markSaved();
      app::rememberRecent(session->path);
      session->editStatus = "saved " + session->path;
      logSavedChords(*session);
    } catch (const std::exception& e) {
      session->editStatus = e.what();
    }
  }
  if (!io.WantTextInput && !menuOpen) {
    if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) octave = std::max(0, octave - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) octave = std::min(9, octave + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
      if (ctrl && !io.KeyShift && !io.KeyAlt) {   // Ctrl+Enter in the sequence: the pattern under the cursor on its own (solo-edit); where none is: "No pattern here."
        if (session->screen == Screen::Song) {
          if (!beginSoloUnderCaret(session, song.length)) session->editStatus = "No pattern here.";
          else {
            selectedLane = editor.lane(); session->handoff.openLane(selectedLane, std::clamp(editor.tick(), session->solo.lo, session->solo.hi - 1));
            session->screen = Screen::Pattern;
            session->edit = true;
            session->editStatus = "Solo-edit: only this pattern can be changed. Tab: whole song or just the pattern. Esc leaves.";
          }
        }
      } else if (io.KeyAlt && !ctrl && !io.KeyShift && session->screen == Screen::Pattern) {   // Alt+Enter on the Pattern screen: solo-edit the pattern under the caret, or leave it (as the web)
        if (session->solo.on) { session->solo.end(editor); session->editStatus = "Solo-edit ended."; }
        else if (beginSoloUnderCaret(session, song.length)) session->editStatus = "Solo-edit: only this pattern can be changed. Tab: whole song or just the pattern. Esc leaves.";
        else session->editStatus = "No pattern here to solo-edit.";
      } else if (focusNow().sequenceCaret) {   // in the sequence, Enter goes into the pattern under the cursor (a new one where none is)
        edited |= enterPatternUnderCaret(session, selectedLane);
      } else if (session->screen == Screen::Pattern && !session->solo.on && app::isCodeLane(doc.project(), editor.lane())) {   // a code lane: edit the clip under the caret (a clip of four bars is put there first when there is none)
        if (!editor.patternHere()) {
          edited |= editor.createPatternHere(4 * codelane::barTicks(doc.project()), codelane::starterCode(doc.project()));
          session->editStatus = editor.patternHere() ? "New clip here." : "No clip here, and one cannot start here.";
        }
        if (editor.patternHere()) session->codePanel.wantFocus = true;
      } else if (session->screen == Screen::Pattern && !session->solo.on && !editor.patternHere()) {   // Enter on the Pattern screen where no pattern plays: a new one (as the web), at the caret's block of 16 rows or the nearest free one
        edited |= editor.createPatternHere();
        session->edit = true;
        session->editStatus = editor.patternHere() ? "New pattern here." : "No pattern here, and one cannot start here.";
      } else if (session->screen == Screen::Pattern) {   // Enter where a pattern already is does nothing (as the web)
        if (!session->solo.on) session->editStatus = "A pattern is already here.";
      } else session->edit = !session->edit;
    }
    if (session->solo.on && session->screen != Screen::Pattern) { session->solo.end(editor); }   // (leaving the Pattern screen ends solo-edit)
    app::SongKeysEnv songEnv{doc, editor, player.engine(), selectedLane, session->editStatus, session->handoff, edited, session->edit};
    if (session->screen == Screen::Song && !session->edit && !io.WantTextInput && !ctrl && !io.KeyAlt &&   // an arrow key in the sequence puts the caret in play, and moves it
        (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow))) session->edit = true;
    if (focusNow().sequenceCaret) app::songCursorKeys(session->song, songEnv);   // the Song screen cursor, selection and edits
    if (!session->song.pickPattern.empty()) {   // N made a pattern: the list picks it
      session->patternList.picked = std::exchange(session->song.pickPattern, std::string());
      session->patternList.scrollToPicked = true;
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z)) { if (io.KeyShift) doc.redo(); else doc.undo(); edited = true; }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y)) { doc.redo(); edited = true; }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) gRequest = DialogRequest::Open;
    if (session->screen == Screen::Song || session->screen == Screen::Pattern) app::laneSoloKeys(songEnv);   // Alt+S solo, Alt+M silence the cursor lane
    if (io.KeyAlt && !ctrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_B, false)) session->showBrowser = !session->showBrowser;   // the browser
    if (io.KeyAlt && ctrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_H, false)) session->machineHelp.open = !session->machineHelp.open;   // Ctrl+Alt+H: the machine help
    if (io.KeyAlt && ctrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_L, false)) session->codeFloat = !session->codeFloat;   // Ctrl+Alt+L: the floating code window
    if (session->screen == Screen::Song && ctrl && io.KeyShift && !io.KeyAlt && !selectedLane.empty()) {   // Ctrl+Shift+Left/Right: the lane (and its machine) one place left or right, as the web
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) { doc.apply(std::make_unique<MoveLane>(selectedLane, -1)); edited = true; }
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) { doc.apply(std::make_unique<MoveLane>(selectedLane, 1)); edited = true; }
    }
    if (io.KeyShift && !ctrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_I, false)) session->wantTree = true;   // the machine tree
    if (ctrl && !io.KeyShift && !io.KeyAlt && (session->screen == Screen::Pattern || session->screen == Screen::Song)) {   // the song loop: start and end at the cursor row, switch
      const auto setPoint = [&](const char* which, int at) {
        std::string message;
        Song reaching = song;   // a point past the song's end takes the song out to it (in the same undo step)
        const bool start = std::string(which) == "start";
        reaching.length = songLengthFor(song.length, start ? at : at - 1);
        Json loop = loopWithPoint(reaching, which, at, message);
        if (reaching.length > song.length) doc.apply(std::make_unique<GrowSongThen>(reaching.length, std::make_unique<SetLoop>(std::move(loop), message)));
        else doc.apply(std::make_unique<SetLoop>(std::move(loop), message));
        syncLoop(doc, player.engine());
        session->editStatus = message;
      };
      const int rowTicks = session->screen == Screen::Song ? app::sequenceRowTicks(song) : 1;   // (on the Song screen a row is a stretch of ticks: the loop starts where it starts, ends where it starts)
      const int rowStart = editor.tick() / rowTicks * rowTicks;
      if (ImGui::IsKeyPressed(ImGuiKey_B, false)) setPoint("start", rowStart);
      if (ImGui::IsKeyPressed(ImGuiKey_E, false)) setPoint("end", session->screen == Screen::Song ? rowStart : editor.tick() + 1);
      if (ImGui::IsKeyPressed(ImGuiKey_L, false)) {
        Json loop = loopToggled(song);
        if (loop.is_null()) session->editStatus = "No loop to switch: Ctrl+B and Ctrl+E set one.";
        else {
          const bool off = loop.value("off", false);
          doc.apply(std::make_unique<SetLoop>(std::move(loop), off ? "Loop off" : "Loop on"));
          syncLoop(doc, player.engine());
          session->editStatus = off ? "Loop off (its points are kept)." : "Loop on.";
        }
      }
    }
    if (focusNow().sequenceCaret) app::songBlockKeys(session->song, songEnv);   // Ctrl+C, X, V, D on blocks of the sequence
    if (ctrl && !io.KeyAlt && session->screen == Screen::Pattern && ImGui::IsKeyPressed(ImGuiKey_K, false)) {   // Ctrl+K: the next colour for the pattern under the cursor; Ctrl+Shift+K the previous one (as the web)
      const Lane* current = nullptr;
      for (const Lane& l : doc.project().lanes) if (l.id == selectedLane) current = &l;
      Lane copy = current ? *current : Lane{};
      if (current && seq::colourPattern(copy, session->solo.on ? session->solo.lo : editor.tick(), io.KeyShift ? -1 : 1)) {
        doc.apply(std::make_unique<SetLaneSequence>(copy, "change the colour"));
        edited = true;
        session->editStatus = "Pattern colour changed.";
      } else session->editStatus = "No pattern here.";
    }
    if (ctrl && !io.KeyAlt && !io.KeyShift && session->screen == Screen::Pattern && ImGui::IsKeyPressed(ImGuiKey_G, false)) {   // Ctrl+G: this placement gets its own copy of its pattern, so editing it no longer changes the others (as the web)
      const Lane* current = nullptr;
      for (const Lane& l : doc.project().lanes) if (l.id == selectedLane) current = &l;
      Lane copy = current ? *current : Lane{};
      if (current && seq::clonePlacement(copy, session->solo.on ? session->solo.lo : editor.tick())) {
        doc.apply(std::make_unique<SetLaneSequence>(copy, "clone pattern"));
        edited = true;
        editor.clearSelection();
        session->editStatus = "Cloned: this placement now has its own copy.";
      } else session->editStatus = "No pattern here.";
    }
    if (ctrl && io.KeyShift && !io.KeyAlt && session->screen == Screen::Pattern && focusNow().gridCaret && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {   // Ctrl+Shift+Delete: the pattern under the cursor leaves the arrangement (it stays in the list), as the web
      const Lane* current = nullptr;
      for (const Lane& l : doc.project().lanes) if (l.id == selectedLane) current = &l;
      Lane copy = current ? *current : Lane{};
      if (session->solo.on) session->editStatus = "Not in solo-edit: Esc first.";
      else if (current && seq::removePlacement(copy, editor.tick())) {
        doc.apply(std::make_unique<SetLaneSequence>(copy, "remove the pattern"));
        edited = true;
        session->editStatus = "Pattern removed from the arrangement. It stays in the list.";
      } else session->editStatus = "No pattern here.";
    }
    if (session->screen == Screen::Pattern && io.KeyAlt && !ctrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_T, false)) {   // Alt+T: tint the patterns by colour, or not (as the web)
      app::settings().tintPatterns = !app::settings().tintPatterns;
      app::saveSettings();
      session->editStatus = app::settings().tintPatterns ? "Pattern tint on." : "Pattern tint off.";
    }
    if (session->screen == Screen::Pattern && ctrl && !io.KeyAlt && !io.WantTextInput) {   // Ctrl + / - / 0: the grid's text size (as the web; not while typing, e.g. in the code window)
      float& size = app::settings().patternText;
      const float before = size;
      if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) size = std::min(2.0f, size + 0.1f);
      if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) size = std::max(0.6f, size - 0.1f);
      if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) size = 1.0f;
      if (size != before) { app::saveSettings(); session->editStatus = "Text size " + std::to_string(static_cast<int>(std::lround(size * 100))) + "%."; }
    }
    // the next or previous lane in the Pattern screen, the cursor on the same row (Tab, Shift+Tab, Ctrl+Shift+Left/Right, as the web)
    const auto switchLane = [&](int d) {
      std::vector<std::string> order;
      for (const Lane& l : doc.project().lanes) if (l.id != kMaster) order.push_back(l.id);
      const auto at = std::find(order.begin(), order.end(), editor.lane());
      if (at == order.end() || order.empty()) return;
      const std::ptrdiff_t next = std::clamp<std::ptrdiff_t>((at - order.begin()) + d, 0, static_cast<std::ptrdiff_t>(order.size()) - 1);
      const std::string lane = order[static_cast<std::size_t>(next)];
      if (lane == editor.lane()) return;
      const int rowTick = editor.tick();
      selectedLane = lane;
      editor.setLane(lane, player.engine().laneColumns(lane));
      editor.moveTo(rowTick, 0);
      editor.move(0, 1), editor.move(0, -1);   // (the first cell that is not a spacer)
      session->handoff.openLane(lane);
    };
    if (session->screen == Screen::Pattern && focusNow().gridCaret && ctrl && io.KeyShift && !io.KeyAlt) {
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) switchLane(-1);
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) switchLane(1);
    }
    bool gluedHere = false;   // (G was this command: it is not also the piano key)
    if (!ctrl && !io.KeyAlt && !io.KeyShift && session->screen == Screen::Pattern && focusNow().gridEditing && !session->solo.on && !editor.patternHere() && ImGui::IsKeyPressed(ImGuiKey_G, false)) {
      // G where no pattern plays (as in the sequence): the selected rows become a new pattern there; with nothing selected, a new pattern of the usual length as Enter makes one
      gluedHere = true;
      const CellEditor::Selection range = editor.selection();
      if (!range.active) edited |= editor.createPatternHere();
      else {
        app::SequenceBlock block;
        for (std::size_t i = 0; i < doc.project().lanes.size(); i++) if (doc.project().lanes[i].id == editor.lane()) block.first = block.last = static_cast<int>(i);
        block.from = range.tick0; block.to = range.tick1 + 1;
        if (block.first >= 0 && app::glueBlock(doc, player.engine(), block, true) > 0) { edited = true; editor.clearSelection(); }
      }
      session->editStatus = editor.patternHere() ? "New pattern here." : "No pattern here, and one cannot start here.";
    }
    if (ctrl && focusNow().gridCaret && !io.KeyAlt) {   // block editing: copy, cut, paste, select all
      if (ImGui::IsKeyPressed(ImGuiKey_C, false)) ImGui::SetClipboardText(editor.copy().c_str());
      if (ImGui::IsKeyPressed(ImGuiKey_X, false)) { ImGui::SetClipboardText(editor.copy().c_str()); edited |= editor.cut(); }
      if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
        const char* text = ImGui::GetClipboardText();
        edited |= (text && *text) ? editor.paste(text) : editor.paste();
      }
      if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_A, false)) editor.selectAll();   // (Ctrl+Shift+A transposes)
      if (session->screen == Screen::Pattern && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_P, false)) {   // Ctrl+P: the lane's song presets, in a Cmd cell
        const std::string problem = app::openPresetPopup(session->presetPopup, editor, doc, player.engine());
        if (!problem.empty()) session->editStatus = problem;
      }
      if (session->screen == Screen::Pattern && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_I, false)) {   // Ctrl+I: the Interpolate popup on the selection
        const std::string problem = app::openInterpolate(session->interpolate, editor);
        if (!problem.empty()) session->editStatus = problem;
      }
      if (session->screen == Screen::Pattern && ImGui::IsKeyPressed(ImGuiKey_D)) {   // Ctrl+D (Shift may still be held from selecting): the selection repeated below it, held or pressed again: on down
        const CellEditor::Selection block = editor.selection();
        if (!block.active) session->editStatus = "Ctrl+D repeats a selection: select rows first (Shift+arrows or a drag).";
        else if (editor.repeatSelectionDown()) {
          edited = true;
          session->handoff.scrollToCursor();
          session->editStatus = "Repeated " + std::to_string(block.tick1 - block.tick0 + 1) + " rows down.";
        } else session->editStatus = "No room below the selection.";
      }
    }
    const bool typing = focusNow().gridEditing && !ctrl && !io.KeyAlt;   // (only the pattern editor types into the grid: on the Instrument, Info and Config screens the keys only play; the sequence has its own keys, above)
    if (session->screen == Screen::Pattern && !ctrl && !session->interpolate.hasKeys() && !session->presetPopup.hasKeys() && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !editor.selection().active && !session->envelopes.wantsKeys()) {   // Esc with nothing selected: back to the sequence (as the web)
      if (session->solo.on) { session->solo.end(editor); session->editStatus = "Solo-edit ended."; }
      else { session->screen = Screen::Song; session->handoff.scrollToCursor(); }
    }
    const bool editing = focusNow().gridEditing;   // (typing, and the Ctrl keys that edit)
      editor.setWrapRows(app::settings().rowWrap);
      const auto step = [&](int rows, int cells) {
        if (io.KeyShift) { editor.extend(rows, cells); return; }
        const int cellBefore = editor.cell();
        editor.move(rows, cells);
        if (!cells || editor.cell() != cellBefore || session->screen != Screen::Pattern || !app::settings().patternAll) return;
        // Left or Right at the first or last column of a lane: on into the next lane (when all lanes are shown), the cursor at the same row.
        // Every lane shown counts, the master lane and lanes without a pattern included: the caret goes wherever the grid shows a lane.
        std::vector<std::string> order;
        for (const Lane& l : doc.project().lanes) order.push_back(l.id);
        const auto at = std::find(order.begin(), order.end(), editor.lane());
        if (at == order.end() || order.size() < 2) return;
        std::ptrdiff_t next = (at - order.begin()) + cells;
        if (next < 0 || next >= static_cast<std::ptrdiff_t>(order.size())) {
          if (!app::settings().laneWrap) return;   // the caret stops at the first and last column
          next = (next + static_cast<std::ptrdiff_t>(order.size())) % static_cast<std::ptrdiff_t>(order.size());
        }
        const std::string lane = order[static_cast<std::size_t>(next)];
        const int rowTick = editor.tick();
        selectedLane = lane;
        editor.setLane(lane, player.engine().laneColumns(lane));
        const int columns = static_cast<int>(player.engine().laneColumns(lane).size());
        editor.moveTo(rowTick, cells > 0 ? 0 : std::max(0, columns - 1));
        if (cells < 0) editor.lastCharacter();
        if (cells > 0) editor.move(0, 1), editor.move(0, -1);   // (the first cell that is not a spacer)
        else editor.move(0, -1), editor.move(0, 1);              // (the last one)
        session->handoff.openLane(lane);
      };
    if (editing && ctrl) {   // the Ctrl keys of the pattern editor (the web's): by column, transposing, pulling rows up, pushing them down, rotating
      const int before = editor.tick() * 4096 + editor.cell();
      if (!io.KeyAlt && !io.KeyShift && session->screen == Screen::Pattern && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {   // Ctrl+Space: the live values of every parameter column of the row (as the web)
        std::string instrumentId;
        for (const Lane& l : doc.project().lanes) if (l.id == editor.lane()) instrumentId = l.instrument;
        const bool wrote = editor.writeLive([&](const Column& column) -> std::optional<double> {
          const std::string owner = column.target.empty() ? instrumentId : column.target;   // a meta machine's column reads the machine it drives
          const std::string address = owner + "." + column.node + "." + column.param;
          if (player.engine().registry().slotOf(address) < 0) return std::nullopt;
          return player.engine().registry().get(address);
        }, true);
        edited |= wrote;
        session->editStatus = wrote ? std::string() : "This lane has no parameter columns with a live value.";
      }
      if (!io.KeyAlt && !io.KeyShift) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(0, -1);    // Ctrl+Left/Right: the first character of the next or previous column
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(0, 1);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete)) edited |= editor.shiftSelection(CellEditor::Shift::PullUp);   // the selection goes, the rows below move up
        if (ImGui::IsKeyPressed(ImGuiKey_Insert)) edited |= editor.shiftSelection(CellEditor::Shift::PushDown);   // the rows from the selection down move down
      }
      if (!io.KeyAlt) {   // (Shift: an octave for notes, a digit for values)
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) step(-2, 0);   // Ctrl+Up/Down: two rows at a time (Shift: the selection grows by two)
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) step(2, 0);
        if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Q)) edited |= editor.transpose(true, 1, true);    // Ctrl+Shift+Q/A: the notes an octave up or down
        if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_A)) edited |= editor.transpose(true, -1, true);
        if (ImGui::IsKeyPressed(ImGuiKey_Period)) edited |= editor.transpose(false, 1, io.KeyShift);
        if (ImGui::IsKeyPressed(ImGuiKey_Comma)) edited |= editor.transpose(false, -1, io.KeyShift);
      } else if (editor.selection().active) {   // Ctrl+Alt+Up/Down: the selected rows rotate
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) edited |= editor.shiftSelection(CellEditor::Shift::RotateUp);
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) edited |= editor.shiftSelection(CellEditor::Shift::RotateDown);
      } else {   // Ctrl+Alt+Up/Down with nothing selected: one more or one fewer Note + Vol pair for the machine of this lane (as the web)
        const int direction = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? -1 : 0;
        if (direction != 0) session->editStatus = changeNoteColumns(session, doc, player, laneMachine(doc, editor.lane()), direction);
      }
      if (before != editor.tick() * 4096 + editor.cell() || edited) session->handoff.scrollToCursor();
    }
    if (typing) {
      const int before = editor.tick() * 4096 + editor.cell();
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) step(-1, 0);
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) step(1, 0);
      // Left and Right step one character, on into the next cell and column at the ends (and the next lane at the lane's ends); Shift extends a selection by cells.
      const auto sideways = [&](int d) {
        if (!io.KeyShift && editor.moveChar(d)) return;
        step(0, d);
      };
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) sideways(-1);
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) sideways(1);
      if (io.KeyShift && session->screen == Screen::Pattern) {   // Shift+Q/A: the notes under the cursor or in the selection a semitone up or down
        if (ImGui::IsKeyPressed(ImGuiKey_Q)) edited |= editor.transpose(true, 1, false);
        if (ImGui::IsKeyPressed(ImGuiKey_A)) edited |= editor.transpose(true, -1, false);
      }
      // Shift+< and Shift+>: the running sample index, down and up, in a lane with a sample index column (IT and XM channels): new
      // notes write it beside them, from 00 (the first sample, as the channels count them); down past 00 turns it off
      if (io.KeyShift && session->screen == Screen::Pattern && editor.hasSampleIndexColumn() && (ImGui::IsKeyPressed(ImGuiKey_Comma) || ImGui::IsKeyPressed(ImGuiKey_Period))) {
        editor.setSampleIndex(editor.sampleIndex() + (ImGui::IsKeyPressed(ImGuiKey_Period) ? 1 : -1));
        char line[96];
        if (editor.sampleIndex() >= 0) std::snprintf(line, sizeof line, "Sample %02X: new notes write it (Shift+< >; down past 00 turns it off).", editor.sampleIndex());
        else std::snprintf(line, sizeof line, "Sample index off: new notes leave the column alone.");
        session->editStatus = line;
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {   // Esc: drops a selection; then leaves solo-edit; then goes back to the sequence, as in the web
        if (editor.selection().active) editor.clearSelection();
        else if (session->solo.on) { session->solo.end(editor); session->editStatus = "Solo-edit ended."; }   // (the web: solo first, then back)
        else if (session->screen == Screen::Pattern) { session->screen = Screen::Song; session->handoff.scrollToCursor(); }
      }
      if (!session->solo.on && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) switchLane(io.KeyShift ? -1 : 1);   // Tab, Shift+Tab: the next or previous lane (as the web)
      if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) { if (io.KeyShift) editor.selectTo(0, editor.cell()); else editor.moveTo(0, editor.cell()); }   // Home / End: the first or last row (Shift: select to it), as the web
      if (ImGui::IsKeyPressed(ImGuiKey_End, false)) { if (io.KeyShift) editor.selectTo(song.length - 1, editor.cell()); else editor.moveTo(song.length - 1, editor.cell()); }
      if (session->solo.on && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {   // Tab: the pattern on its own, or the whole song with the rest locked
        app::settings().soloHatch = !app::settings().soloHatch;
        app::saveSettings();
        session->handoff.scrollToCursor();
        session->editStatus = app::settings().soloHatch ? "Solo-edit: the song, with the rest locked." : "Solo-edit: the pattern on its own.";
      }
      if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) step(-16, 0);   // sixteen rows, as the web (Shift: select)
      if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) step(16, 0);
      // Delete, Backspace, . (the . > key alone) and > (Shift+.) clear the cell (or the selection); the cursor stays, as the web. (In a lane
      // with a sample index column Shift+. steps the sample index instead, see above.)
      const bool periodClears = !ctrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Period) && (!io.KeyShift || !(session->screen == Screen::Pattern && editor.hasSampleIndexColumn()));
      if (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace) || periodClears) {
        if (editor.selection().active) edited |= editor.blankSelection();
        else edited |= editor.clearCell(false);
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Backslash, false)) {   // \: note preview on or off, as the web
        app::settings().notePreview = !app::settings().notePreview;
        app::saveSettings();
        session->editStatus = app::settings().notePreview ? "Note preview on: typed notes sound." : "Note preview off.";
      }
      if (session->screen == Screen::Pattern && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {   // the live value of a parameter column (Ctrl+Space: the whole row's) into the grid
        std::string instrumentId;
        for (const Lane& l : doc.project().lanes) if (l.id == editor.lane()) instrumentId = l.instrument;
        const bool whole = false;   // (Ctrl+Space, above: the whole row)
        const bool wrote = editor.writeLive([&](const Column& column) -> std::optional<double> {
          const std::string owner = column.target.empty() ? instrumentId : column.target;   // a meta machine's column reads the machine it drives
          const std::string address = owner + "." + column.node + "." + column.param;
          if (player.engine().registry().slotOf(address) < 0) return std::nullopt;
          return player.engine().registry().get(address);
        }, whole);
        edited |= wrote;
        session->editStatus = wrote ? std::string() : whole ? "This lane has no parameter columns with a live value." : "Only parameter columns have a live value; move to one.";
      }
      if (ImGui::IsKeyPressed(ImGuiKey_1, false) && !io.KeyShift && !ctrl && !io.KeyAlt && editor.character() == 0) edited |= editor.typeNoteOff();   // 1: a note off in this cell (as the web; Shift+1 is the whole row, below)
      if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_1, false)) {   // Shift+1 (!): a note off in every note column of this row (as the web)
        if (editor.typeNoteOffRow()) { edited = true; session->editStatus = "Note off in " + std::to_string(editor.noteOffColumns()) + (editor.noteOffColumns() == 1 ? " note column." : " note columns."); }
        else session->editStatus = "This lane has no note columns, or no pattern could be made here.";
      }
      if (ImGui::IsKeyPressed(ImGuiKey_GraveAccent, false)) edited |= editor.typeNoteCut();
      if (editor.onHexCell() || editor.character() >= 1) {   // typing changes the character the cursor is on (a note's first character takes whole notes, below)
        // The characters the window was sent; when it was sent none (no text box has the keyboard, so the platform may not send text at all), the keys themselves.
        std::string typed;
        for (int i = 0; i < io.InputQueueCharacters.Size; i++) if (io.InputQueueCharacters[i] < 128) typed += static_cast<char>(io.InputQueueCharacters[i]);
        if (io.InputQueueCharacters.Size == 0) {
          for (int d = 0; d < 10 && !io.KeyShift; d++)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + d), false) || ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + d), false)) typed += static_cast<char>('0' + d);
          for (int d = 0; d < 6; d++)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_A + d), false)) typed += static_cast<char>('A' + d);
          if (ImGui::IsKeyPressed(ImGuiKey_Minus, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false)) typed += '-';
          if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_3, false)) typed += '#';   // (Shift+3; \\ is the note preview switch, as the web)
        }
        for (const char c : typed) edited |= editor.typeCharacter(c);
      }
      if (before != editor.tick() * 4096 + editor.cell() || edited) session->handoff.scrollToCursor();
    }
    const bool hexKeys = typing && (editor.onHexCell() || (editor.onNoteCell() && editor.character() >= 1));   // there the keys are characters, not piano keys
    if (!hexKeys && focusNow().pianoKeys) {   // (on the Sample screen the keys play the sample)
      for (int i = 0; i < static_cast<int>(sizeof kPianoKeys / sizeof kPianoKeys[0]); i++) {
        const ImGuiKey key = kPianoKeys[i];
        if (key == ImGuiKey_B && app::sampleBrowserWantsB()) continue;   // B over a bookmark button marks the folder: it is not a note then
        if (ImGui::IsKeyPressed(key, false) && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift && !(gluedHere && key == ImGuiKey_G)) {   // (Shift+letter is a command, e.g. Shift+I: the machine menu)
          const int note = 12 * (octave + 1) + i;
          if (note > 127) { session->editStatus = "Note out of range."; continue; }   // (as the web: nothing is entered)
          const bool entering = typing && editor.onNoteCell();   // the key puts a note in the grid
          held[key] = note;
          session->releaseAt.erase(std::remove_if(session->releaseAt.begin(), session->releaseAt.end(), [&](const std::pair<double, int>& due) { return due.second == note; }), session->releaseAt.end());   // (a note struck again keeps its new life)
          session->heldSince[key] = {ImGui::GetTime(), previewMsOf(*session)};
          if (!entering || app::settings().notePreview) player.ring().push({LiveCommand::NoteOn, note, 0.8});   // (Note preview off: entering is silent)
          if (entering) edited |= editor.typeNote(note);
        }
      }
    }
  }
  return edited;
}

}  // namespace wax::tool
