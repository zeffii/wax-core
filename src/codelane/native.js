// The native app's door into the web app's code lanes (webtracker src/live/): the same pattern language, run by QuickJS
// (src/codelane/live_js.cpp). Each function takes and returns JSON text, so the C++ side needs no JS objects.
import { livePayload, paramResolver, compiled, starterCode } from './live/lanes.js';
import { LIBRARY } from './live/compile.js';
import { timeline, describe } from './live/timeline.js';

const lastGood = new Map();   // "lane/clip" -> the last code of a clip that worked (a mistake keeps it playing, as in the web app)
let tableKey = null, table = null;

// o: { songLength, barTicks, instruments: { id: { live, graph: { nodes: [{ id }] } } }, slots: [[address, slot]], meta: [[slot, min, max]], epoch }
function resolverOf(o) {
  if (tableKey !== o.epoch || !table) {
    const meta = [];
    for (const [slot, min, max] of o.meta) meta[slot] = { min, max };
    table = { slots: new Map(o.slots), meta };
    tableKey = o.epoch;
  }
  return paramResolver(o.instruments, table.slots, table.meta);
}

// lane: { id, placements: [{ puid, start, length }], patterns: { puid: { code, rows: { length } } } }
globalThis.waxLivePayload = (laneText, optionsText) => {
  const lane = JSON.parse(laneText), o = JSON.parse(optionsText);
  for (const [puid, clip] of Object.entries(lane.patterns)) { const k = `${lane.id}/${puid}`; if (lastGood.has(k)) clip.lastGood = lastGood.get(k); }
  const p = livePayload(lane, { songLength: o.songLength, barTicks: o.barTicks, instruments: o.instruments, resolve: resolverOf(o), epoch: o.epoch });
  for (const [puid, clip] of Object.entries(lane.patterns)) if (clip.lastGood !== undefined) lastGood.set(`${lane.id}/${puid}`, clip.lastGood);
  return JSON.stringify({ targets: p.targets, at: [...p.at], type: [...p.type], target: [...p.target], note: [...p.note], vel: [...p.vel], track: [...p.track], slot: [...p.slot], value: [...p.value], start: [...p.start] });
};

// What a clip's code makes, for the editor: { steps, tracks, error, problems, rows (its timeline) }. o as above, with `ticks` (the clip's length), `beatTicks` and
// `lane`, `clip` (so the last code that worked can stand in for a mistake's colours).
globalThis.waxCompileClip = (code, optionsText) => {
  const o = JSON.parse(optionsText);
  const machines = new Set(Object.keys(o.instruments).filter(id => id !== 'master' && !o.instruments[id].live));
  const r = compiled(code, { ticks: o.ticks, barTicks: o.barTicks, machines, resolve: resolverOf(o), epoch: o.epoch });
  const good = lastGood.get(`${o.lane}/${o.clip}`);
  const shown = r.error && good !== undefined ? compiled(good, { ticks: o.ticks, barTicks: o.barTicks, machines, resolve: resolverOf(o), epoch: o.epoch }) : r;
  const size = { barTicks: o.barTicks, beatTicks: o.beatTicks };
  const rows = timeline(shown).rows.map(row => ({ ...row, blocks: row.blocks.map(b => ({ ...b, say: describe(row, b, size) })) }));
  return JSON.stringify({ rows, steps: r.steps, error: r.error, problems: r.problems, tracks: r.tracks, shownTracks: shown.tracks, lastGood: good ?? null });
};

// A new clip's code, for the machines of the song (a JSON list of their ids).
globalThis.waxStarterCode = machinesText => starterCode(JSON.parse(machinesText));
// The names the pattern language gives a script (the editor shows them bold).
globalThis.waxLibraryNames = () => JSON.stringify(Object.keys(LIBRARY));
