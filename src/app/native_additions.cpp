#include "app/native_additions.h"

#include <vector>

#include "core/node_registry.h"

namespace wax::app {
namespace {

// A parameter hint (shown in the parameter panel and the node help).
struct ParamNote { const char* type; const char* param; const char* text; };

const std::vector<ParamNote> kParamNotes = {
  {"convolver", "room",
   "0 uses the sample as the response. 1 to 4 are built-in rooms made from room physics (no recording): 1 studio (0.45 s), 2 chamber (1.1 s), 3 hall (2 s), 4 church (4.6 s). Size and decay shape them like any response."},
  {"piano", "realism",
   "0: every note takes a voice. 1: a key struck again while it still rings hits the same strings (one string, one voice), which also saves voices."},
  {"pianosim", "gain", "The overall level of the piano."},
  {"pianosim", "vel", "How much each note's velocity sets the hammer's speed. 1: soft notes are quiet and mellow, hard ones loud and bright. 0: every note is struck at full speed."},
  {"pianosim", "hard", "The hammer's felt: soft is mellow, hard is bright and percussive. The felt is a nonlinear spring, so every hammer also gets brighter the harder it is struck."},
  {"pianosim", "pos", "Where the hammer strikes, as a fraction of the string from the agraffe. About 12% is a real piano; the harmonics with a node there are missing."},
  {"pianosim", "decay", "Seconds for the ringing part to fall 60 dB at middle C; bass notes ring longer, treble notes shorter."},
  {"pianosim", "bright", "The loss FIR in each string: how long the high partials last against the low ones."},
  {"pianosim", "inharm", "The strings' stiffness: how far the upper partials run sharp (an allpass chain in each string). 50% is a real piano; 0 is a perfectly harmonic string."},
  {"pianosim", "detune", "Cents between the two or three strings of a key: they beat, and the sound breathes."},
  {"pianosim", "long", "The longitudinal part: the string's tension follows its swing, and rings at its own, higher modes. The metallic bite of the low notes; stronger the harder they are struck."},
  {"pianosim", "release", "Milliseconds for the damper to still a released key. The top keys have no dampers, as on a real piano."},
  {"pianosim", "pedal", "The sustain pedal: above half, the dampers stay off the strings."},
  {"pianosim", "width", "The keys spread from left (bass) to right (treble), as heard from the player's seat."},
  {"pianosim", "quality", "Standard, or eco: one string fewer per key and a shorter dispersion chain."},
  {"pianosim", "ovlfo", "The overtone LFO: an amplitude LFO on each overtone (not the fundamental). Each overtone swells up and down smoothly at a rate in proportion to its own frequency, so the higher ones pulse faster. It comes in after the strike; the transient stays clean."},
  {"pianosim", "ovamt", "How deep the overtone LFO goes: at 1 an overtone falls to silence between its pulses."},
  {"pianosim", "ovratio", "The LFO's rate as a share of each overtone's frequency, from 0.0005 (an overtone at 1 kHz pulses every 2 s) to 0.05 (50 times a second)."},
  {"pianosim", "ovevery", "The overtone sounds on every cycle of its LFO (1), or only every 2nd, 3rd, 4th or 5th, silent in between."},
  {"pianosim", "ovspread", "How far apart the overtones' cycles start: 0 all swell together, 1 each starts at its own point, as a real string's overtones trade energy at their own times."},
  {"pianosim", "ovonset", "Milliseconds the overtone LFO takes to come in after the strike."},
  {"pianosim", "knock", "The hammer hitting the strings: one short click (shorter the harder the blow) that rings the plate briefly; strongest in the treble. It goes into the soundboard with the strings."},
  {"pianosim", "thump", "The key hitting the keybed: a dull wooden knock. At about mezzo forte it lands with the strike; the harder the blow, the later it comes (up to 15 ms)."},
  {"pianosim", "sparkle", "A burst of brightness just after the strike: after the first 1.5 ms (the hammer's own transient, untouched) the highs are pushed up and slightly saturated, then fall back smoothly. Louder notes sparkle more."},
  {"pianosim", "sparklen", "How long the sparkle lasts, times the length the note's pitch gives it: about 60 ms at middle C, 180 ms at the bottom, 15 ms at the top."},
  {"pianosim", "bloom", "How much each note swells over its first few milliseconds (5 ms at middle C, slower in the bass) instead of starting at full level, as a recorded piano does while the strings hand their energy to the board. 0 starts at full level: plucked."},
  {"pianosim", "dense", "The soundboard's dense part (thousands of overlapping resonances, the highs dying first) against its eighteen clear modes. It gives the onset the board and frame's thickness."},
  {"pianosim", "plate", "Up the keyboard (from middle C) the soundboard's modes ring less and less long and the ring moves towards a short, bright, plate-like diffuse one, as a piano's treble leans on the frame and case. 0 treats every note alike."},
  {"pianosim", "board", "The soundboard of each voice: 0 the bare strings on the bridge, 1 all body. For one soundboard shared by every note, use pianostring and a soundboard node after the voices."},
  {"soundboard", "mix", "The body against the bare bridge signal."},
  {"soundboard", "length", "Milliseconds of body response: longer is a bigger, more resonant case."},
  {"soundboard", "tone", "Dark to bright wood."},
};

// A node put on a wire of a new machine's graph: the wire `from` -> `to` goes through it instead.
struct WireInsert {
  const char* kind;     // the machine kind (machine_table.inc)
  const char* node;     // the node, as JSON
  const char* from;     // "node.port" the wire leaves
  const char* to;       // "node.port" the wire arrives at
};

const std::vector<WireInsert> kWireInserts = {
  // a new piano stands in a hall: one convolution for all the notes, after the voices
  {"piano", R"({"id":"room","type":"convolver","params":{"room":3,"mix":0.2}})", "poly.out", "out.in"},
};

const std::vector<NativeMachine> kNativeMachines = {
  {"synths/physical", "pianosim", "PianoSim",
   R"({"graph":{"nodes":[{"id":"piano","type":"pianosim","x":60,"y":80},{"id":"poly","type":"voices","x":260,"y":80},{"id":"out","type":"out","x":440,"y":80,"params":{"gain":0.5}}],"connections":[["piano.out","poly.in"],["poly.out","out.in"]],"voices":16},"noteColumns":6,"exposed":[{"node":"piano","param":"pedal","label":"Ped"},{"node":"piano","param":"hard","label":"Hrd"},{"node":"piano","param":"decay","label":"Dec"},{"node":"piano","param":"long","label":"Lng"}],"commands":[{"id":1,"node":"piano","param":"pedal"},{"id":2,"node":"piano","param":"hard"},{"id":3,"node":"piano","param":"decay"},{"id":4,"node":"piano","param":"long"},{"id":5,"node":"piano","param":"board"},{"id":6,"node":"piano","param":"bright"},{"id":7,"node":"piano","param":"gain"}]})"},
  {"synths/physical", "pianosimboard", "PianoSim, shared soundboard",
   R"({"graph":{"nodes":[{"id":"strings","type":"pianostring","x":60,"y":80},{"id":"poly","type":"voices","x":260,"y":80},{"id":"board","type":"soundboard","x":440,"y":80},{"id":"out","type":"out","x":620,"y":80,"params":{"gain":0.5}}],"connections":[["strings.out","poly.in"],["poly.out","board.in"],["board.out","out.in"]],"voices":16},"noteColumns":6,"exposed":[{"node":"strings","param":"pedal","label":"Ped"},{"node":"strings","param":"hard","label":"Hrd"},{"node":"strings","param":"decay","label":"Dec"},{"node":"board","param":"mix","label":"Brd"}],"commands":[{"id":1,"node":"strings","param":"pedal"},{"id":2,"node":"strings","param":"hard"},{"id":3,"node":"strings","param":"decay"},{"id":4,"node":"strings","param":"long"},{"id":5,"node":"board","param":"mix"},{"id":6,"node":"strings","param":"bright"},{"id":7,"node":"strings","param":"gain"}]})"},
};

const std::vector<NativeMenuNode> kNativeMenuNodes = {
  {"pianosim", "Sources", "Synths", "rounded", "piano2"},       // the keys with a string swinging over them
  {"pianostring", "Sources", "Synths", "rounded", "string"},     // the string on its own
  {"soundboard", "Effects", "Space", "box", "plate"},            // a board that rings
};

}  // namespace

const std::vector<NativeMachine>& nativeMachines() { return kNativeMachines; }
const std::vector<NativeMenuNode>& nativeMenuNodes() { return kNativeMenuNodes; }

std::string nativeParamHint(const std::string& type, const std::string& param) {
  const std::string& as = type == "pianostring" ? std::string("pianosim") : type;   // the strings without a body share the piano's hints
  for (const ParamNote& note : kParamNotes) if (as == note.type && param == note.param) return note.text;
  return std::string();
}

void applyNativeMachineAdditions(const std::string& kind, Json& instrument) {
  for (const WireInsert& insert : kWireInserts) {
    if (kind != insert.kind) continue;
    Json node = Json::parse(insert.node);
    const NodeType* type = builtinNodes().find(node.value("type", std::string()));
    if (!type || type->inputs.empty() || type->outputs.empty()) continue;   // (a node this engine does not have is left out)
    const std::string id = node.value("id", std::string());
    Json& graph = instrument["graph"];
    bool found = false;
    for (Json& wire : graph["connections"]) {
      if (wire[0] != insert.from || wire[1] != insert.to) continue;
      wire[1] = id + "." + type->inputs.front();
      found = true;
    }
    if (!found) continue;
    graph["connections"].push_back(Json::array({id + "." + type->outputs.front(), insert.to}));
    Json& nodes = graph["nodes"];
    nodes.insert(nodes.end() - 1, node);   // (before the out node, which is last)
  }
}

}  // namespace wax::app
