#include "app/native_additions.h"

#include <vector>

#include "core/node_registry.h"

namespace wax::app {
namespace {

// A parameter hint (shown in the parameter panel and the node help).
struct ParamNote { const char* type; const char* param; const char* text; };

const std::vector<ParamNote> kParamNotes = {
  {"convolver", "room",
   "0 uses the sample as the response. 1 to 5 are built-in rooms made from room physics (no recording): 1 studio (0.45 s), 2 chamber (1.1 s), 3 hall (2 s), 4 church (4.6 s), 5 the centre of Stonehenge (0.6 s). Size and decay shape them like any response."},
  {"convolver", "truestereo",
   "off: the left input is heard on the left and the right on the right. on: each side is heard by both ears, as in a real room, so panned sounds sit in the space; the built-in rooms have a real left and right source, a stereo sample gets its right one from its left one. pair: the sample is the left source's response and the next sample in the list the right one's. Costs more CPU than off."},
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
  {"orrery", "speed", "How fast waves run round the ring, in Hz. When an orbiter goes round at about this rate, the ring swells."},
  {"orrery", "stiff", "How much faster the high harmonics move than the low ones. Higher: a push fans out as it travels."},
  {"orrery", "ring", "Seconds the ring keeps swaying after it was struck or pushed."},
  {"orrery", "tilt", "The tone of the ring at rest: how fast the harmonics fall, in dB per octave. Lower is brighter."},
  {"orrery", "odd", "Takes the even harmonics out of the ring at rest: hollow, like a square wave."},
  {"orrery", "stretch", "Spreads the partials apart: 0 is in tune, then a stiff string, then a bell."},
  {"orrery", "strike", "How hard a note hits the ring."},
  {"orrery", "strikepos", "Where on the ring a note hits it."},
  {"orrery", "strikesoft", "A soft blow is broad and mellow, a hard one narrow and bright."},
  {"orrery", "phaseall", "A pattern write puts all four orbiters at their own start, this much further on. The same value written again does it again."},
  {"orrery", "restart", "On: a note also puts the ring and the partials back to rest when it takes over a voice that still sounds, so every note begins the same."},
  {"orrery", "width", "How far the partials spread to the sides as the ring moves. Left plus right is always the plain partial, so mono loses nothing."},
  {"orrery", "focus", "Below about this frequency the sound stays in the centre."},
  {"orrery", "glide", "Milliseconds to slide from the last note, when the voice is still sounding."},
  {"orrery", "atime", "How long the volume drawing takes. The part after the sustain knot is the release."},
  {"orrery", "vel", "How much the velocity scales the level and the strike."},
  {"orrery", "rate#", "Times round the ring per second. Below 0 it goes the other way."},
  {"orrery", "amt#", "How hard the orbiter presses. 0 takes it off the ring."},
  {"orrery", "soft#", "How broad the dent is: hard is bright, soft is mellow."},
  {"orrery", "start#", "Where a note puts the orbiter (reset: note), or where it stands at the song's first tick (reset: song)."},
  {"orrery", "phase#", "A pattern write puts the orbiter here at that tick, also when the value is the same as before. Not used with reset: song."},
  {"orrery", "reset#", "free: runs on through the notes. note: every note puts it at start. song: its place follows from the song position, so a bar sounds the same from wherever Play starts."},
  {"orrery", "filter#", "Off, low, high, band, notch, comb (teeth at every multiple of the cutoff) or vowel. Each partial gets its own gain, so nothing rings or breaks up. Filter 2 comes after filter 1."},
  {"orrery", "cut#", "The cutoff. For comb it is the pitch of the teeth; for vowel it slides the formants, and 1 kHz is the natural place."},
  {"orrery", "slope#", "How steeply it cuts, in dB per octave: 3 is a gentle tilt, 96 a wall. Not used by comb and vowel."},
  {"orrery", "res#", "Low, high, band: a hump at the cutoff, up to 18 dB. Comb: how deep the gaps are (0 does nothing). Vowel: how narrow the formants are."},
  {"orrery", "track#", "How far the cutoff follows the note. 100%: the same colour all over the keyboard. Middle C stays where it is."},
  {"orrery", "split#", "Octaves between the ears: above 0 the right side is cut higher and the left lower. Opens the sound up wide; with it, mono is no longer exactly the plain sound."},
  {"orrery", "vowel#", "For the vowel filter: 0 a, 1 e, 2 i, 3 o, 4 u, and the values between blend."},
  {"orrery", "modtime", "How long the drawing of the matrix's envelope takes."},
  {"orrery", "mod#", "The amount of this route of the matrix (edit matrix): how far, and which way, it moves its parameter. 100% is the parameter's whole range."},
  {"piano3", "level", "The overall level."},
  {"piano3", "vel", "How much each note's velocity sets the hammer's speed. 0: every note at full speed."},
  {"piano3", "hard", "The hammers' felt: soft is mellow, hard is bright. In the middle it is as measured."},
  {"piano3", "decay", "How long the strings ring, times the real piano. Heard from the next note on."},
  {"piano3", "bright", "How long the high partials last against the low ones."},
  {"piano3", "detune", "How far apart the strings of a key are tuned, times the real piano. High up: honky-tonk."},
  {"piano3", "tune", "Semitones, from the next note on."},
  {"piano3", "release", "Milliseconds for the dampers to still a string. The top keys have none."},
  {"piano3", "pedal", "The sustain pedal. From a quarter to three quarters the dampers only brush the strings (half pedalling)."},
  {"piano3", "soft", "The soft pedal: the hammers miss one string of each key."},
  {"piano3", "clip", "How much the bass strings' peaks are rounded off when they are hit hard. Fades out towards A3."},
  {"piano3", "sparkle", "Brightness put back into the bass after the clip, strongest just after the strike."},
  {"piano3", "bloom", "How far the strings hold back behind the knock: higher sets the two further apart."},
  {"piano3", "sympathy", "How much the strings no damper holds (held keys, the top keys, all of them with the pedal down) ring along with the notes played. 1 is the real piano, 0 is off."},
  {"piano3", "air", "The quiet ringing round the strings, from the case and the frame. Not the knock's room."},
  {"piano3", "width", "How wide the strings sound. 0 is mono."},
  {"piano3", "knock", "The level of the hammer action, in dB against the real piano's. All the way down is off."},
  {"piano3", "knocklen", "How long the dry knock is, times the real one."},
  {"piano3", "knockdamp", "Damps the middle of the knock (250 Hz to 4.5 kHz): it dies sooner, and less of it reaches the knock's room. The low thud stays."},
  {"piano3", "knocklowcut", "Takes the low end out of the knock and its room, below this frequency. 20 Hz is off."},
  {"piano3", "knockcutin", "The low cut opens at every blow and closes in over this many milliseconds: the first thump keeps its weight, and only what follows is thinned. 0 cuts from the start."},
  {"piano3", "knockcutcurve", "How the low cut closes in. 0 is even; above, it stays open for a while and then shuts; below, it shuts quickly at first and settles slowly."},
  {"piano3", "knockcomb", "A comb filter tuned to the note: the knock rings briefly at the key's own pitch, so the two belong together. Higher is more pitched and longer; 0 is off."},
  {"piano3", "knockroom", "How loud the knock's own room is. Only the knock goes through it: the strings, their dampers and the pedal have no part in it."},
  {"piano3", "knocktime", "Seconds for the knock's room to die away."},
  {"piano3", "knocktone", "The knock's room, from dark to bright."},
  {"piano3", "knockdelay", "Milliseconds before the knock's room answers."},
  {"piano3", "keyup", "The sound of a key let go: a light lift, then the thud of it coming to rest. In dB against the real piano's; all the way down is off."},
  {"soundboard", "mix", "The body against the bare bridge signal."},
  {"soundboard", "length", "Milliseconds of body response: longer is a bigger, more resonant case."},
  {"soundboard", "tone", "Dark to bright wood."},
};

// Units of the node types only native has ("" is no unit).
struct ParamUnit { const char* type; const char* param; const char* unit; };

const std::vector<ParamUnit> kParamUnits = {
  {"piano3", "vel", "%"}, {"piano3", "hard", "%"}, {"piano3", "bright", "%"}, {"piano3", "tune", "st"}, {"piano3", "release", "ms"}, {"piano3", "pedal", "%"}, {"piano3", "bloom", "%"},
  {"piano3", "width", "%"}, {"piano3", "knock", "dB"}, {"piano3", "knockdamp", "%"}, {"piano3", "knocklowcut", "Hz"}, {"piano3", "knockcutin", "ms"}, {"piano3", "knockcomb", "%"}, {"piano3", "knocktime", "s"}, {"piano3", "knocktone", "%"}, {"piano3", "knockdelay", "ms"}, {"piano3", "keyup", "dB"},
  {"orrery", "tune", "st"}, {"orrery", "fine", "ct"}, {"orrery", "glide", "ms"}, {"orrery", "tilt", "dB/oct"}, {"orrery", "odd", "%"}, {"orrery", "stretch", "%"},
  {"orrery", "speed", "Hz"}, {"orrery", "stiff", "%"}, {"orrery", "ring", "s"}, {"orrery", "strikesoft", "%"}, {"orrery", "width", "%"}, {"orrery", "focus", "Hz"},
  {"orrery", "atime", "ms"}, {"orrery", "vel", "%"}, {"orrery", "rate#", "Hz"}, {"orrery", "soft#", "%"},
  {"orrery", "cut#", "Hz"}, {"orrery", "slope#", "dB/oct"}, {"orrery", "res#", "%"}, {"orrery", "track#", "%"}, {"orrery", "split#", "oct"}, {"orrery", "modtime", "ms"}, {"orrery", "mod#", "%"},
};

// Names for the values of a whole-number parameter.
struct ParamChoices { const char* type; const char* param; std::vector<std::string> names; };

const std::vector<ParamChoices> kParamChoices = {
  {"convolver", "truestereo", {"off", "on", "pair"}},
  {"piano3", "soft", {"up", "down"}}, {"piano3", "quality", {"standard", "eco"}},
  {"orrery", "reset#", {"free", "note", "song"}},
  {"orrery", "filter#", {"off", "low", "high", "band", "notch", "comb", "vowel"}},
};

// True when a parameter of a node is the one named in a table here; a # at the end of the name there stands for any number (rate1, mod16 ...).
bool namesParam(const std::string& pattern, const std::string& param) {
  if (pattern.empty() || pattern.back() != '#') return pattern == param;
  const std::size_t stem = pattern.size() - 1;
  return param.size() > stem && param.compare(0, stem, pattern, 0, stem) == 0 && param.find_first_not_of("0123456789", stem) == std::string::npos;
}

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
  {"synths/physical", "piano3", "Piano 3 (whole grand, knock with its own room)",
   R"({"graph":{"nodes":[{"id":"piano","type":"piano3","x":60,"y":80},{"id":"out","type":"out","x":260,"y":80,"params":{"gain":0.5}}],"connections":[["piano.out","out.in"]]},"noteColumns":6,"exposed":[{"node":"piano","param":"pedal","label":"Ped"},{"node":"piano","param":"knock","label":"Knk"},{"node":"piano","param":"knockroom","label":"Rm"}],"commands":[{"id":1,"node":"piano","param":"pedal"},{"id":2,"node":"piano","param":"soft"},{"id":3,"node":"piano","param":"hard"},{"id":4,"node":"piano","param":"knock"},{"id":5,"node":"piano","param":"knocklen","scale":"log"},{"id":6,"node":"piano","param":"knockroom"},{"id":7,"node":"piano","param":"knocktime","scale":"log"},{"id":8,"node":"piano","param":"knocktone"},{"id":9,"node":"piano","param":"knockdelay"},{"id":10,"node":"piano","param":"bloom"},{"id":11,"node":"piano","param":"air"},{"id":12,"node":"piano","param":"clip"},{"id":13,"node":"piano","param":"sparkle"},{"id":14,"node":"piano","param":"release","scale":"log"},{"id":15,"node":"piano","param":"decay","scale":"log"},{"id":16,"node":"piano","param":"tune"},{"id":17,"node":"piano","param":"knockdamp"},{"id":18,"node":"piano","param":"knocklowcut","scale":"log"},{"id":19,"node":"piano","param":"knockcomb"},{"id":20,"node":"piano","param":"sympathy"},{"id":21,"node":"piano","param":"keyup"},{"id":22,"node":"piano","param":"knockcutin"},{"id":23,"node":"piano","param":"knockcutcurve"}]})"},
  {"synths/physical", "orrery", "Orrery (swaying ring, orbiting LFOs)",
   R"({"graph":{"nodes":[{"id":"synth","type":"orrery","x":60,"y":80,"params":{"filter1":1}},{"id":"poly","type":"voices","x":260,"y":80},{"id":"out","type":"out","x":440,"y":80,"params":{"gain":0.5}}],"connections":[["synth.out","poly.in"],["poly.out","out.in"]],"voices":8},"noteColumns":1,"exposed":[{"node":"synth","param":"rate1","label":"Rt1"},{"node":"synth","param":"phase1","label":"Ph1"},{"node":"synth","param":"amt1","label":"Am1"},{"node":"synth","param":"tilt","label":"Tlt"},{"node":"synth","param":"cut1","label":"Cut","scale":"log"}],"commands":[{"id":1,"node":"synth","param":"phaseall"},{"id":2,"node":"synth","param":"phase1"},{"id":3,"node":"synth","param":"phase2"},{"id":4,"node":"synth","param":"phase3"},{"id":5,"node":"synth","param":"phase4"},{"id":6,"node":"synth","param":"rate1"},{"id":7,"node":"synth","param":"rate2"},{"id":8,"node":"synth","param":"speed","scale":"log"},{"id":9,"node":"synth","param":"ring","scale":"log"},{"id":10,"node":"synth","param":"stretch"},{"id":11,"node":"synth","param":"width"},{"id":12,"node":"synth","param":"atime","scale":"log"},{"id":13,"node":"synth","param":"cut1","scale":"log"},{"id":14,"node":"synth","param":"res1"},{"id":15,"node":"synth","param":"slope1"},{"id":16,"node":"synth","param":"split1"},{"id":17,"node":"synth","param":"cut2","scale":"log"},{"id":18,"node":"synth","param":"res2"},{"id":19,"node":"synth","param":"vowel1"},{"id":20,"node":"synth","param":"modtime","scale":"log"},{"id":21,"node":"synth","param":"mod1"},{"id":22,"node":"synth","param":"mod2"},{"id":23,"node":"synth","param":"mod3"},{"id":24,"node":"synth","param":"mod4"}]})"},
};

const std::vector<NativeMenuNode> kNativeMenuNodes = {
  {"pianosim", "Sources", "Synths", "rounded", "piano2"},       // the keys with a string swinging over them
  {"pianostring", "Sources", "Synths", "rounded", "string"},     // the string on its own
  {"piano3", "Sources", "Synths", "rounded", "piano2"},
  {"orrery", "Sources", "Synths", "rounded", "padsynth"},        // a ring that sways
  {"soundboard", "Effects", "Space", "box", "plate"},            // a board that rings
};

}  // namespace

const std::vector<NativeMachine>& nativeMachines() { return kNativeMachines; }
const std::vector<NativeMenuNode>& nativeMenuNodes() { return kNativeMenuNodes; }

std::string nativeParamHint(const std::string& type, const std::string& param) {
  const std::string& as = type == "pianostring" ? std::string("pianosim") : type;   // the strings without a body share the piano's hints
  for (const ParamNote& note : kParamNotes) if (as == note.type && namesParam(note.param, param)) return note.text;
  return std::string();
}

std::string nativeParamUnit(const std::string& type, const std::string& param) {
  for (const ParamUnit& unit : kParamUnits) if (type == unit.type && namesParam(unit.param, param)) return unit.unit;
  return std::string();
}

const std::vector<std::string>& nativeParamChoices(const std::string& type, const std::string& param) {
  static const std::vector<std::string> none;
  for (const ParamChoices& choices : kParamChoices) if (type == choices.type && namesParam(choices.param, param)) return choices.names;
  return none;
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
