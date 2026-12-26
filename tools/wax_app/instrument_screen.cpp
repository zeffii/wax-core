// The Instrument screen.
#include "wax_app/app_state.h"
#include "app/master_waterfall.h"
#include "app/node_trail.h"
#include "app/sample_strip.h"
#include "app/pattern_backdrop.h"
#include "app/meta_editor.h"
#include "app/machines.h"

namespace wax::tool {

// The Instrument screen: the graph of the machine picked, its node strip and the parameter dock.
void drawInstrumentScreen(FrameContext& f) {
  [[maybe_unused]] Session* session = f.session;
  [[maybe_unused]] Player& player = f.player;
  [[maybe_unused]] Document& doc = f.doc;
  [[maybe_unused]] CellEditor& editor = f.editor;
  [[maybe_unused]] const Song& song = f.song;
  [[maybe_unused]] std::string& selectedLane = f.selectedLane;
  [[maybe_unused]] std::string& laneInstrument = f.laneInstrument;
  [[maybe_unused]] const bool playing = f.playing;
  [[maybe_unused]] const int tick = f.tick;
  [[maybe_unused]] bool& follow = f.follow;
  [[maybe_unused]] int& playFromRequest = f.playFromRequest;
  [[maybe_unused]] const float scale = f.scale;
  [[maybe_unused]] const Options& options = f.options;
  [[maybe_unused]] std::map<ImGuiKey, int>& held = f.held;
  [[maybe_unused]] int& octave = f.octave;
  [[maybe_unused]] const int perBeat = f.perBeat;
  [[maybe_unused]] const int perBar = f.perBar;
  [[maybe_unused]] const float statusH = f.statusH;
  [[maybe_unused]] const bool mixerShown = f.mixerShown;
  // the instruments as flat text on the left, the graph in the middle, the parameter dock at the right
  if (session->instrument.empty()) session->instrument = !laneInstrument.empty() ? laneInstrument : session->playable.empty() ? std::string(kMaster) : session->playable.front();
  laneInstrument = session->instrument;
  const float sheetW = session->showKeys ? 270 * scale : 0;   // the shortcut sheet, when shown, beside the graph
  if (const Instrument* shown = doc.project().findInstrument(laneInstrument); shown && shown->isMeta) {   // a meta machine has no graph to patch: its Selections editor stands there
    ImGui::BeginChild("instmeta", ImVec2(0, 0), false);
    const app::MetaEditorResult edited = app::drawMetaEditor(session->metaEditor, doc, player.engine(), laneInstrument, scale);
    ImGui::EndChild();
    if (!edited.bound.empty()) {   // a machine a meta machine plays for the first time has no use for an empty lane of its own (one that holds patterns stays)
      std::vector<std::string> empty;
      for (const Lane& l : doc.project().lanes) if (l.instrument == edited.bound && l.placements.empty()) empty.push_back(l.id);
      for (const std::string& id : empty) doc.apply(std::make_unique<RemoveLane>(id, false));
      if (!empty.empty()) session->metaEditor.note = "Added. The empty lane of " + edited.bound + " is gone from the arrangement: the meta machine plays it now.";
    }
    if (edited.addLane) {
      std::vector<std::string> laneIds;
      for (const Lane& l : doc.project().lanes) laneIds.push_back(l.id);
      doc.apply(std::make_unique<AddLane>(laneInstrument, app::uniqueName(laneInstrument, laneIds)));
    }
    if (edited.changed || edited.addLane || !edited.bound.empty()) {
      const std::vector<std::string> problems = syncLanes(doc, player.engine());
      session->editStatus = problems.empty() ? std::string() : problems.front();
    }
    return;
  }
  ImGui::BeginChild("instmain", ImVec2(session->showKeys ? ImGui::GetContentRegionAvail().x - sheetW - 8 * scale : 0, 0), false);
  if (session->panel.instrument != laneInstrument) { session->panel.instrument = laneInstrument; session->panel.node.clear(); }
  session->graphView.bottomInset = app::nodeStripHeight(doc, laneInstrument, ImGui::GetContentRegionAvail().y);
  session->graphView.dockMin = session->panel.dock.min; session->graphView.dockMax = session->panel.dock.max;
  session->graphView.probeOf = [&](const std::string& instrument, const std::string& node) { return session->player->engine().runtime().probe(instrument, node); };
  // behind the graph, faintly: the pattern rows this machine is playing (read only)
  // (the Master instrument plays no rows: behind it, the output's spectrum as it plays)
  session->graphView.backdrop = [&](ImDrawList* dl, ImVec2 min, ImVec2 max) {
    if (laneInstrument == "master") app::drawMasterWaterfall(dl, min, max, session->player->outputTap(), session->player->rate(), playing);
    else {
      float rowTop = 0;
      const float rowsEnd = app::drawPatternBackdrop(dl, min, max, doc.project(), laneInstrument, tick, playing, &rowTop);
      // beside the rows, small: the spectrum of this instrument's own output, as the Master's
      if (OutputTap* tap = session->player->engine().instrumentTap(laneInstrument); tap && rowsEnd > min.x) {
        const float x = rowsEnd + 28 * scale, w = std::min(600 * scale, max.x - x - 8 * scale), h = w * 0.55f;   // (as big as fits, up to 600 wide)
        if (w >= 200 * scale) app::drawInstrumentWaterfall(dl, ImVec2(x, rowTop - h * 0.62f), ImVec2(x + w, rowTop + h * 0.38f), laneInstrument, *tap, session->player->rate(), playing);
      }
      // along the bottom: a small picture of each sample its sampler or IT/XM channels play, with the playheads of the voices sounding from them
      const app::NodeTrailState& bank = session->graphView.trail;   // (left of the column of node tiles, and of the bank when it is open)
      const float right = std::min(max.x - (app::kTrailWidth + 6) * scale, bank.bankOpen ? bank.bankMin.x - 6 * scale : max.x);
      app::drawSampleStrip(dl, min, ImVec2(right, max.y), doc.project(), laneInstrument, session->player->engine());
    }
  };
  app::drawGraphView(session->graphView, doc, laneInstrument, session->panel.node, 0);
  session->graphView.backdrop = nullptr;
  if (session->graphView.tileDoubleClicked) {   // a double-click on a node shows its parameters (a single click only selects it); on a bild node, its patch
    const Instrument* shown = doc.project().findInstrument(laneInstrument);
    const auto hit = shown ? std::find_if(shown->graph.nodes.begin(), shown->graph.nodes.end(), [&](const GraphNode& n) { return n.id == session->panel.node; }) : std::vector<GraphNode>::const_iterator();
    if (shown && hit != shown->graph.nodes.end() && hit->type == "bild") app::openBildPopup(session->bildPopup, laneInstrument, hit->id);
    else session->panel.open = true;
  }
  if (!session->graphView.openDrawings.empty()) session->panel.drawNode = std::exchange(session->graphView.openDrawings, std::string());
  const ImVec2 graphMin = ImGui::GetWindowPos();
  ImVec2 graphMax(graphMin.x + ImGui::GetWindowWidth(), graphMin.y + ImGui::GetWindowHeight());
  const ImVec2 fullMax = graphMax;   // (the node strip spans the whole window: the node bank above it never takes its width)
  const app::NodeTrailState& trail = session->graphView.trail;
  if (trail.bankOpen) graphMax.x -= trail.bankMax.x - trail.bankMin.x;   // the parameters sit left of the open bank
  ImGui::EndChild();
  if (session->showKeys) { ImGui::SameLine(0, 8 * scale); app::drawShortcutSheet("instkeys", app::instrumentShortcuts(), 0, 0); }
  const bool panelChanged = app::drawParamPanel(session->panel, doc, player.engine(), laneInstrument, graphMin, graphMax);   // the parameters float over the graph
  const bool dockChanged = app::drawExposedDock(session->panel, doc, player.engine(), laneInstrument, graphMin, graphMax);   // the exposed ones at its left
  const app::NodeStripResult stripResult = app::drawNodeStrip(session->strip, session->panel, doc, player.engine(), player.ring(), playing, laneInstrument, graphMin, fullMax, session->graphView.probeOf);   // the node UIs along its bottom
  if (stripResult.dataChanged) syncData(doc, player.engine());
  const bool pictureChanged = std::exchange(session->graphView.paramEdited, false);   // a dot dragged in a response picture
  if (panelChanged || dockChanged || pictureChanged || stripResult.paramsChanged) {
    syncParams(doc, player.engine());
    const std::vector<std::string> graphProblems = syncGraphs(doc, player.engine()), laneProblems = syncLanes(doc, player.engine());
    session->editStatus = !graphProblems.empty() ? graphProblems.front() : !laneProblems.empty() ? laneProblems.front() : std::string();
  }
  if (!session->panel.presets.status.empty()) session->editStatus = std::exchange(session->panel.presets.status, std::string());   // the song preset row's last word
  if (!session->panel.bildNode.empty()) app::openBildPopup(session->bildPopup, laneInstrument, std::exchange(session->panel.bildNode, std::string()));   // "edit patch"
  if (app::drawBildPopup(session->bildPopup, doc, player.engine())) syncParams(doc, player.engine());
}

}  // namespace wax::tool
