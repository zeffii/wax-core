// The native app's door into the web app's code lanes (webtracker src/live/): the same pattern language, run by QuickJS
// (src/codelane/live_js.cpp). Each function takes and returns JSON text, so the C++ side needs no JS objects.
import { livePayload, paramResolver, isPlainName, compiled, starterCode } from './live/lanes.js';
import { LIBRARY } from './live/compile.js';
import { timeline, describe, curveLine, tidyValue } from './live/timeline.js';
import { codeFromPattern } from './live/frompattern.js';
import { compileExample, exampleRows, readShow, BAR_TICKS, BEAT_TICKS } from './live/example.js';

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

// The timeline's rows with what the native app draws and says: a curve's corners and range, a block in words.
const drawnRows = (rows, ticks, size) => rows.map(row => (row.points
  ? { ...row, line: curveLine(row, ticks), range: `${tidyValue(row.lo)}-${tidyValue(row.hi)}`, points: row.points.map(([at, v]) => [at, tidyValue(v)]) }
  : { ...row, blocks: row.blocks.map(b => ({ ...b, say: describe(row, b, size) })) }));

// What a clip's code makes, for the editor: { steps, tracks, error, problems, rows (its timeline) }. o as above, with `ticks` (the clip's length), `beatTicks` and
// `lane`, `clip` (so the last code that worked can stand in for a mistake's colours).
globalThis.waxCompileClip = (code, optionsText) => {
  const o = JSON.parse(optionsText);
  const machines = new Set(Object.keys(o.instruments).filter(id => id !== 'master' && !o.instruments[id].live));
  const r = compiled(code, { ticks: o.ticks, barTicks: o.barTicks, machines, resolve: resolverOf(o), epoch: o.epoch });
  const good = lastGood.get(`${o.lane}/${o.clip}`);
  const shown = r.error && good !== undefined ? compiled(good, { ticks: o.ticks, barTicks: o.barTicks, machines, resolve: resolverOf(o), epoch: o.epoch }) : r;
  const size = { barTicks: o.barTicks, beatTicks: o.beatTicks };
  const rows = drawnRows(timeline(shown).rows, o.ticks, size);
  return JSON.stringify({ rows, steps: r.steps, error: r.error, problems: r.problems, tracks: r.tracks, shownTracks: shown.tracks, lastGood: good ?? null });
};

// A pattern's columns as code (frompattern.js): what codeFromPattern takes, the columns without `plain`; { code, remarks }. o as above.
globalThis.waxPatternCode = (patternText, optionsText) => {
  const pattern = JSON.parse(patternText), o = JSON.parse(optionsText);
  resolverOf(o);
  for (const c of pattern.columns) c.plain = c.kind === 'param' && isPlainName(o.instruments, table.slots, c.machine, c.node, c.param);
  return JSON.stringify(codeFromPattern({ ...pattern, barTicks: o.barTicks }));
};
// The tutorial's pictures (example.js): the rows of `bars` bars of an example's code. For a "::show ...::" line, also what it says.
const drawnExample = (code, bars) => ({ rows: drawnRows(exampleRows(compileExample(code, bars)), bars * BAR_TICKS, { barTicks: BAR_TICKS, beatTicks: BEAT_TICKS }), ticks: bars * BAR_TICKS, barTicks: BAR_TICKS, beatTicks: BEAT_TICKS });
globalThis.waxExample = (code, bars) => JSON.stringify(drawnExample(code, Number(bars)));
globalThis.waxShow = args => { const show = readShow(args); return JSON.stringify({ ...show, ...drawnExample(show.whole, show.bars) }); };

// A new clip's code, for the machines of the song (a JSON list of their ids).
globalThis.waxStarterCode = machinesText => starterCode(JSON.parse(machinesText));
// The names the pattern language gives a script (the editor shows them bold).
globalThis.waxLibraryNames = () => JSON.stringify(Object.keys(LIBRARY));
