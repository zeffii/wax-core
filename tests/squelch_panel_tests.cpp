// Tests: squelchpanel (what the squelch node tells its panel's lamps, and that being watched does not change its sound).
#include "tests/support.h"

#include <string>
#include <vector>

#include "live/player.h"

using tests::check;
using namespace wax;

namespace {

// One bar: an accented C-2, a slide up to D#2, a note off.
Project acidBar() {
  return parseProject(R"({"format":"webtracker","version":1,
    "song":{"name":"lamps","bpm":120,"ticksPerBeat":4,"length":16},
    "instruments":{"sq":{"noteColumns":1,"graph":{"voices":1,"nodes":[{"id":"s","type":"squelch"},{"id":"o","type":"out"}],"connections":[["s.out","o.in"]]},
      "exposed":[{"node":"s","param":"acc","label":"Acc","bits":4},{"node":"s","param":"sld","label":"Sld","bits":4}]}},
    "samples":{},
    "lanes":[{"id":"sq","instrument":"sq","patterns":{"a":{"name":"a","index":0,"rows":["C-2 60 1 .","... .. . .","D#2 60 . 1","... .. . .","=== .. . ."]}},"placements":[{"puid":"a","start":0,"length":5}]}]})");
}

}  // namespace

WAX_TEST("squelchpanel", testLampsFollowTheNotes) {
  Player watched(acidBar(), 48000, 1, "sq", true), plain(acidBar(), 48000, 1, "sq", true);
  const auto probe = watched.engine().runtime().playheads("sq", "s");
  probe->watch();
  watched.ring().push({LiveCommand::Play, 0, 0});
  plain.ring().push({LiveCommand::Play, 0, 0});
  bool same = true;
  std::vector<PlayheadVoice> at[3];   // in the first note, after the slide, after the note off (a row is 0.125 s)
  std::vector<float> a(2 * 480), b(2 * 480);
  for (int block = 0; block < 70; block++) {   // 10 ms each
    watched.fill(a.data(), 480);
    plain.fill(b.data(), 480);
    same = same && a == b;
    if (block == 8) at[0] = probe->read();
    if (block == 33) at[1] = probe->read();
    if (block == 65) at[2] = probe->read();
  }
  check(same, "a watched node sounds exactly as one that is not");
  check(at[0].size() == 1 && at[0][0].uid == 36 && at[0][0].slot == 1, "the first note is reported with its accent");
  check(at[1].size() == 1 && at[1][0].uid == 39 && at[1][0].slot == 2, "the second with its slide");
  check(at[2].empty(), "and nothing after the note off");
}
