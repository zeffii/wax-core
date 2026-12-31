# The plan

Agreed on 2026-11-14. The web app (webtracker) is the reference and stays as it is; this repo is the native engine,
built engine first, with the window last. Tick a step when it is done.

- [x] **1. Reference renderer** (in webtracker, build 772). `node tools/render-ref.mjs song.wax` writes a repeatable
      32-bit float render and a `.json` of facts; every later step is checked against it.
- [x] **2. Skeleton.** CMake, C++20, the `.wax` reader, the parameter block, the node interface, the first node (gain),
      `wax-info`, `wax-compare`, tests, and a build on Windows and Linux for every push.
- [x] **3. Sequencer and graph runtime**, on one thread: the graph compiler (`graph/compile.cpp`), the runtime
      (`engine/runtime.cpp`: voices, sleep, kill, delay compensation), the pattern reader (`seq/`), the sequencer
      (`engine/sequencer.cpp`), the limiter, and the master machine every project gets when it is loaded.
- [x] **4. First song: `concrete.wax`.** Its nodes: osc, env, gain, clap, combperc, hat808, out, bus-in, tempo and
      the hidden sum, fold and delay nodes. `wax-render song.wax out.wav` renders it, and the result is the same as
      the reference to the last bit (on Linux with GCC; other compilers' maths may differ in the last digits).
- [x] **5. The other demos, smallest first.** (all 15 done)
      Done, each within -140 dB of the reference or closer: acid, progression, chords, westcoast (which brought squelch,
      subsynth, duette, chord, chorus, hall, plate, pluckgate, wavefolder, westcoast, random, times).
      nodes and voicing, which brought the Node Sequencer (`src/nodeseq/`), are identical to the reference.
      weights and vocoder followed (prismacanyon, lfo, delay, sidechain, vocoder), within -140 dB and identical.
      mosh.wax is now sample for sample the same as well (see "Where the maths libraries matter").
      original, phase, suite and interstellar-nodes followed (19 more nodes: filter, noise, crusher, gater, multitap,
      freqshift, phaser, shimmer, shiva, woodblock, specpan, blur, addsynth, arp, tape, string, wavetable, fmsynth, piano),
      all identical to the reference. bugsong, the last, needed lane automation curves (`seq/automation.cpp`), samples sent to
      nodes (`project/samples.cpp`, `GraphRuntime::sendSample`) and nine more nodes: distortion, dcblock, mix,
      compressor, flanger, filterpro, oberheim, fourpole and the sampler. It is identical to the reference too, and so
      are variants of it that switch on the sampler's repeats, grains, filters, vibrato and slides.
- [x] **6. Threads.** A pool of workers renders the instruments of a block side by side. Sidechain, listen and meta
      machines make one instrument wait for another, so those are put in order and the rest run together. The check:
      the render is the same as on one thread.
      Done: `GraphRuntime::setThreads(n)` / `wax-render --threads n` (`engine/task_pool.cpp`). Each block, every instrument
      but the master is a task that waits for the instruments it hears through sidechains (and for a meta machine's
      machines); the mix is added up afterwards in the order of the file, and the master runs last on the sum. Byte for
      byte the same output on 1, 2, 4 and 8 threads (tests/tests.cpp, testThreads). A sidechain on an instrument that
      runs later hears nothing, as on one thread. The one thing the order of threads could still touch is a loop of
      sidechains between meta machines (the sound of a meta machine is made once a block, by whoever asks first).
- [x] **7. Live sound and MIDI**: miniaudio and RtMidi (vendored in third_party), `wax-play`: a player without a window, keyjazz from a MIDI controller. The set-up shared with the offline renderer is now `engine::Engine`. Tested here on miniaudio's null device and with `--dry` (the audio callback run by hand in odd block sizes: bit-identical to `wax-render`); real sound and real MIDI are for a Windows ear. `-DWAX_LIVE=OFF` skips it.
- [ ] **8. The window**: Dear ImGui on SDL3. The pattern editor first, then the sequence view, the mixer, parameter
      panels, and the drawn views (Bezier envelopes, the DX loader) last.
      First slice done (`wax-app`): transport, a pattern table per lane that follows the playhead, level meters, keyjazz from the
      computer keyboard and MIDI, drop a .wax on the window to open it. See docs/BUILDING.md.
      Editing cells: `edit/` has the Document (every change is an undoable Edit), the cell editor (cursor, notes, hex digits, clear,
      insert and delete row) and the sync that sends an edited lane to the playing engine (checked: an edit made while playing sounds
      exactly like the edited song from the start). In the window, Enter turns editing on; arrows, PageUp/PageDown, piano keys or
      hex digits, = for note off, ` for note cut, Delete/Backspace, Insert and Shift+Delete for rows, Ctrl+Z/Ctrl+Y.
      `wax-app --press "enter,pagedown,z,ctrl+z"` drives the window from a script for screenshots. 
      Saving: `project/save.cpp` writes the file as it was read with the lanes as edited (nothing else in it changes); Ctrl+S saves,
      Ctrl+Shift+S saves as, Ctrl+O opens, and the title shows * while there are unsaved changes. Next: panels.
- [x] **9. The long tail**: the nodes no demo uses, the genexpr node (its compiler has to be ported) and the glsl node.
      So far: cloves.wax (a user's song: 136 bpm, 1552 ticks, 7 instruments) is sample for sample identical to the web render. It
      needed 12 more nodes: haas, env2, hat2, drumsynth2, clang, urugraVerb, sympathy, kaleidoscope, pogue and lone (shared code:
      `bezier`, `spacecore`, `kalcore`). Pogue's onset detector and step pattern, and the lone's sync, fold, sub-sine and
      slide, are ported but not yet exercised by a song. Then islands, gate, ladder, eq, comb, ringmod, transient, waveshaper, saturator, drumsynth, bongo, membrane, cardinal, exciter, sweep, pulsar, pulsetrain, ensemble, reflect, split, mbsat, headpan, pan, follower, range, envfx, notetrig, ctrl, notepan, hpss, bodyblur, mbcomp, specdyn, xsynth, rotary, jawharp, khufu, granular, groove, snarl, dvii, specsynth, modchan, xmchan, itchan, waveseq, vecmix, vecpath, compass, convolver, amp, route, add, genexpr and tap (tests/songs). Every node type is ported. The tap node sends its takes out through NodeContext::emit and GraphRuntime::drainTakes(); engine/takes.h assembles them (faded, into tap01 to tap16 and an optional copy), and the app layer still has to put the result in the project and call sendSample for the samplers that play it (
      genexpr ...); `wax-info song.wax` lists what a song is missing.

## Parts of the engine still to come

Each is named in a comment where it will go, and `wax-render` says so when a song needs one of them:

- the Node Sequencer's `script` node (it runs JavaScript typed into the song; no demo uses it)
- lane curves, the automation (`seq/automation.js`, `Sequencer.applyCurves`), with `bugsong.wax`
- node messages: samples, drawn waves and curves, and the data a preset sends (`runtime.message`)
- ~~the mixer's carve stage~~: ported (`engine/carve.cpp`, render test `carve`)
- the arp's note input and the sidechain's tap (the hooks are in `core/node.h` and the run order already honours sidechains)

## What counts as ported

A node is ported when the songs that use it render within -90 dB of the reference (`wax-compare`). Most of the demos
render byte for byte the same as the web app. Reverbs and the nodes that roll dice are the ones to watch if one drifts.
The dice themselves are the same on both sides (`core/random.h`).

## Where the maths libraries matter

The system maths library gives a last digit that differs from the JS engine's in 1 to 40 of every 100 calls (measured:
sin 3%, exp 10%, atan2 18%, cbrt 40%). Most nodes stay 140 dB below the sound anyway, but mosh and the other spectral
nodes make yes-or-no decisions from those numbers, so one decision falls the other way and the renders part company.

So every node calls `js::sin`, `js::pow` and the rest (`core/js_math.h`), which run a copy of the JS engine's own maths
(V8's fdlibm port, `third_party/v8-ieee754`, with its licence). It is the version in Node 22, the engine that makes the
reference renders. It checks out bit for bit against Node on 400,000 random inputs for each of 18 functions, and it makes
Windows and Linux agree exactly. Never call `std::sin`, `std::pow` and friends in a node. The build turns off fused
multiply-add (`-ffp-contract=off`) so a compiler can't change a last digit either.

A browser's own V8 may differ from Node 22's in some functions (newer V8 moved some maths to a different library), so
the browser and a render can part by a last digit in rare cases; `.wax` files are unaffected.

## Rules for a ported node

- One file in `src/nodes/`, named after the JS file, with the JS file named in its first comment.
- The same ports and the same parameters in the same order as the JS node, so `.wax` files mean the same thing.
- A translation, not a rewrite: same variables, same order of operations. JS numbers are doubles, so state that is a
  plain JS number is a `double` here, and what the JS keeps in a `Float32Array` is a `float`.
- All memory is taken when the node is made; `process()` never allocates.
- No brand or model names, in node names, labels or comments.

## UI: the parameter panel is a test panel for now

The current panel (flat node names, a row of sliders) exists to try sounds. The target is the web app's parameter view
(webtracker `src/graph/paramview.js`, styles `.pv-*` in index.html), to be ported when the UI is tweaked:
- a docked vertical list at the right, width dragged by a grip on its left edge (default 210, 90 to 520);
- an inverted title strip with the node name (and a pin that keeps a node's rows when another is selected);
- one 16-px row per parameter: name (9 characters, wider panels show more), then a bar with the value written inside it,
  a faint fill to the value, one thin accent mark; exposed parameters get a dot and their hex cell value at the bar's right;
  a parameter driven by a wire is dimmed; time parameters show song ticks and snap to tick lines (Alt drags freely);
- keys: Up/Down choose a row, Left/Right change it (Shift more, Ctrl less), Home/End, PageUp/PageDown, Enter opens the
  row menu (type a value, reset, expose as pattern column with 1/2/4 hex width, add a port); the keyjazz keys keep playing;
- values shown in real units (ms/s, Hz/kHz, %, st, dB, on/off, named choices).

## UI: envelopes

Drawn envelopes (env2, drumsynth2, hat2, compass, khufu, pulsar) open from "draw envelopes" next to the node names, in a floating window:
the canvas of webtracker's bezier editor (anchors, handles, point types, insert on curve, snap, log time, sustain knot) and its tool row.
Edits are `SetDrawing` (a drag is one undo) and reach a playing song through `Node::data` (queued, taken at the start of a block).
Single letters are not used on the canvas (they are piano keys): types and the knot are buttons; Delete and the arrows work while the
canvas has been clicked. Still to do: drawings of the other nodes (see drawings.cpp), a larger/undocked layout, the web's per-node views.
Test helpers: `wax-app song.wax --null --envelope inst.node --clicks "x,y;x,y" --press "..." --screenshot out.bmp`.

- DX loader window (`app/dx_window`): one screen (algorithm and thumbnails, operator envelope, operator + scaling sliders, LFO, pitch envelope), opened from "edit voice" on a dvii node (`--dx inst.node` headless). Edits repack the voice into data.bank (SetBank, live). Still to do: bank tab (load/save .syx, names, search, swap, compare), voice names.

- Graph view (`app/graph_view`): tiles + wires of the lane's instrument above the param panel; click picks the node, drag moves it (MoveNode, saved as x/y). Wiring: pull from a tile's right dot to another tile to connect (first free ports), click the dot on a wire to cut it, right-click a tile to delete it; all undoable and sent live (Connect/Disconnect/DeleteNode, `Engine::sendGraph`: the instrument is recompiled on the window thread and swapped in at a block start; notes sounding in it are cut). Add node: right-click empty space in the graph for a filtered list of types (AddNode, live: its parameter slots are allocated when the instrument is recompiled). Still to do: choosing ports on multi-port nodes, tile shapes by role from the web, zoom/pan.

- Parameter view (`app/param_panel`, `app/units`): the web's docked list at the right of the lanes: inverted title strip, a row per parameter (name, bar with the value inside in real units from the generated units table), grip to resize (double-click resets), drag/wheel/double-click-reset, right-click menu to type a value (`2.5k`, `40%`) or reset; wired parameters are dimmed. Now a floating window over the graph (small font), with expose as pattern column (+ width) and add a port in the row menu, saved. Still to do: keys, pin, tick snapping for time parameters, tooltips.

## Web app parity map (read from webtracker master, build 774, 2026-11-15)

The web app is built as screens behind a left rail, a header, and docks. The native window follows the same shape. State of each:

- **Rail** (icons in the web, words here): Song F1, Pattern F2, Instrument F3, Sample F4, Script, Shader, DSP, Node Sequencer, Info F10, Config F11, plus Shortcuts, Manual, About.
  Native: Song, Pattern, Instrument, Info (placeholder), Config (placeholder) with the F keys. Missing: Sample (piano roll/spectrogram/slicer), Script, Shader, DSP view, Node Sequencer, Manual/About.
- **Header**: File menu (Open, Open from link, New, New keeping instruments, Save, Export WAV/MP4, Backups, save folder), play, pause, rec, follow, loop (Ctrl+B/E/L), then the LCD: len, bpm, swing, ticks per beat, beats per bar, time; project name.
  Native: Play/Stop, Follow, File menu (Open, Save, Save as), the LCD's bpm / swing / tpb / bar as spin boxes (undoable, live, saved with the song; len and time read out), loop button, Ctrl+O/S. Missing: pause, rec, editable len, project name, New, export, backups.
- **Song screen** (arrangement): vertical sequence with a pattern list at the side (width grip), lane rename/move buttons, pattern options. Native: the vertical sequence, and the pattern list at the side (the lane's patterns with rows and use count, a width grip, click outlines one, double-click / Place / Space while editing puts it at the cursor row and moves on to its end, New makes a blank one, Ctrl+Up/Down step the list; placing is one undo step). Missing: lane rename/move/duplicate/remove, pattern options (rename, colour, clone), insert silence, loop markers.
- **Pattern screen**: the grid with the shortcut sheet beside it (move, select, copy/paste, loop, Space writes the live value, etc.). Native: lane tabs and grid, typing and keyjazz; Shift+arrows selects a block, Ctrl+C/X/V copy, cut and paste (one undo step; the system clipboard carries tab/newline text), Ctrl+A selects the lane, Esc drops it. Ctrl+B / Ctrl+E / Ctrl+L set the loop start, end and switch (live in the engine, undoable, saved as song.loop, marked beside the row numbers; the header loop icon toggles it). The shortcut sheet sits beside the grid (status-bar keys toggle; lists only the keys the native app has). Space, editing, on a parameter column writes the parameter's live value (the engine's current value) into the cell and moves down; Shift+Space writes every parameter column of the row, one undo step. Missing: loop markers on the Song screen.
- **Instrument screen**: instrument list on the left (voices, tracks), the graph in the middle, parameter dock at the right, node help (Shift+F1), exposed-parameter dock. Native: list, graph (tiles, wires, add/cut/delete live), param dock. Missing: voices/tracks fields, node help, exposed dock, instrument add/remove. Meta machines: the Selections editor stands where the graph would (src/app/meta_editor.cpp, as the web's metaeditor.js), columns edited as one undo step (SetMetaColumns), headers n1 v1 t1 p1 as the web.
- **Mixer dock**: native mixer under Song and Pattern.
- **Sample screen** (F4): done in part, see "Sample screen" below. Still to do: piano roll, chord detection, record.
- **Docks and floats** to match later: scope rail, meters, perf meter, command bar (`|`), bounce dialog, console.

What the user will most likely ask for next, in order: (1) the header's File menu and LCD fields, (2) the pattern screen's side shortcut sheet and selection/copy/paste, (3) the Song screen's pattern list at the side, (4) instrument list fields and node help, (5) the Sample screen, (6) look and feel tweaks towards the web (spacing, thin lines, flat text, no frames).

- Icons (`app/icons`): the web's rail/header icons live in `art/icons/*.svg` (white, extracted from index.html), rasterised at run time with nanosvg (`third_party/nanosvg`) at the pixel size shown and cached per size, drawn tinted (dim / lit on hover or `on`), no frames: `iconButton(name, tip, on, size)`. The rail uses them. Still to do: use them in the header (play, pause, rec, follow, loop), the Instrument screen and docks.

- Themes and status bar: the web's eight colour themes (generated into `app/themes_table.inc` from themes.css) plus the native `slate`, chosen from the status bar's dropdown (kept in the user's preferences folder; `--theme name` for headless). Views read runtime colour variables (`kText`, `kAccent`, `textAlpha(n)`, ...). Status bar (bottom): edit state, lane and tick, octave, undo/redo, last message; at the right cpu, mixer toggle, limiter, panic, theme. Still to do from the web footer: copy load line, streams, live picture, latency, meters, cut, build number, the parameter float; the web's per-theme details (glow, radius, pattern hue) are not carried over.
- Skins (native only): `khaki` and `cobalt`, in the same theme list: light brown or steel blue bevelled panels with black screens set into them and a DOS typeface. The skins are in `app/theme.cpp` (`kSkins`: a second table of colours for the screens, bevels, square corners); a view draws what stands on a dark ground inside a `ScreenInk`, and edges with `raisedEdge` / `sunkenEdge`, all of which do nothing on the plain themes. The face is unscii-16 (public domain), traced into outlines by `tools/make_pixel_font.py`; Config can turn it off.

### Graph tiles (as the web's compact look)
Shapes (rounded sources, boxes, circle for voices, speaker for out, route dot), sizes (compactLayout in src/app/node_look.cpp, a port of
tilelayout.js), glyphs and per-type shapes come from the web app: `node tools/gen-node-looks.mjs /path/to/webtracker > src/app/node_looks_table.inc`
records each glyph by running the web's own drawing code. Ports sit on the tile edge (the real port, so wiring picks the port; parameter
ports hang in a strip of dots under the tile), wires are coloured by kind (dashed for control/param), nodes snap to the 24px dot grid
(Ctrl for free). Not yet: node faces (the arpeggiator's step mask).

### Add-node menu
The graph's right-click menu is the web's cascading insert menu (src/app/insert_menu.cpp, a port of graph/menu.js): categories, groups, nodes in
columns, Up/Down/Left/Right/Enter, underlined hotkeys, "/" or Tab for a flat search (best match first). The grouping table is generated:
`node tools/gen-insert-menu.mjs /path/to/webtracker > src/app/insert_menu_table.inc`. Not yet: replacing a node or inserting into a wire from the
menu, and the Shift+I machine tree for adding an instrument with its own lane. `--clicks "r:x,y"` right-clicks in the headless harness.

### Adding an instrument (machine tree)
Shift+I, or "+ add" above the Instrument screen's list, opens the web's machine tree (src/app/machine_tree.cpp: groups fold open and shut, thin
guide lines, arrows/Enter/letters). A pick adds a fresh instrument of that kind and a blank lane of its own, live: AddInstrument (one undo
step), then the machine compiles into the running engine and its lane follows. The kinds and their fresh instruments are generated from the web app:
`node tools/gen-machines.mjs /path/to/webtracker > src/app/machine_table.inc`. A machine whose nodes the native engine lacks, or that needs a
sample, is greyed. Undo replaces the lane in the engine by an empty one (the idle instrument stays loaded). Samplers are offered once the song has a sample (see the Samples tab).

- Song screen lane tools: rename, move earlier/later, duplicate, remove, remove with machine (undoable, saved). Still missing: pattern colour (done), (loop markers now drawn on the Song screen).
- Song screen: an overview strip at the right edge when the song is taller than the view (patterns in their colours, loop band, the part on show, cursor and playhead; click or drag to scroll). The lane's shown curve is drawn over it and edited with the mouse (src/app/curve_view.cpp): drag an anchor (snaps to pattern edges, which pins it, and to rows; Alt is free), double-click the line to add one, right-click for delete/pin/segment kind (curve, straight, gap)/extend over the next pattern/skip a pattern, right-click the lane to add a curve for a parameter, show another, switch off, change its destination (native only so far: the line stays, another parameter follows it), delete. Mouse only (the web's E/B/[/] keys are not ported: the sequence never takes the keyboard). The editing maths is src/seq/curve_edit.cpp (a port of automation.js's editing half, tested); a drag is one undo step (SetCurves folds); pinned anchors follow their pattern when an edit moves it (Document::apply adds the follow-up as part of the same undo step, FollowedEdit). Not yet: the curve's rest value, section add/remove from the UI, the value box beside the cursor.
- Song screen: insert silence (whole song, patterns crossing the row stay whole; the web's 'cut' option not ported).

- Pattern screen: "Pattern view" options in the browser (also Hide empty columns, Follow the playing row, Note preview, Text size; still missing: Pattern window, Pattern roll): all lanes side by side (lane names over their columns, click a cell to move the cursor into any lane) or one lane per tab; patterns tinted by colour.
- Pattern columns: headers are the short names (Cut -> ct, as the web), and a small line under the grid says what the caret column is, its range and the cell in real units (describeColumn)..
- Samples tab (browser panel): the samples in the song, then a folder browser of the computer (src/app/sample_browser.cpp, a port of the web's sample browser): click a .wav to hear it (src/live/preview.h mixes it over the song; waveform with a playhead), double-click a folder to open it, "Load as a new sample" or double-click a file adds it to the project (AddSample, undoable; id as the web names it; kept as 16-bit PCM in the file, rate as the file's, not resampled). Machines that play samples (Sampler, Granular, Spectral, MOD channel) are offered in Shift+I once the song has a sample and are given it (first one, or all as slots) as in the web's addSynthInstrument; the engine sends a new machine's samples live (GraphRuntime::queueSample). Only .wav (16/24/32-bit float) is read: no decoder for flac/mp3/ogg; no files over 10 MB without asking is wired but the limit is not in Config yet. Not ported: Record, replace, rename/delete sample, keys in the file list, remembered folder.
- Browser: a panel down the left of every screen (Alt+B or the status bar toggle), tabs Patterns / Machines / Samples (samples not ported), width draggable (all the way left closes it), and under the lists the options of the screen shown (the Song screen's lane tools and insert silence), split by a drag bar. Still missing: the options of the Instrument (voices, presets), Pattern and Sample screens.
- Header: pause (Pause key), editable len (a row per click, undoable, trims placements), project name box (saved). Rec (MIDI record into patterns) not ported.
- File menu: New (an empty song: the master lane only; Save asks for a file), Export WAV (offline render on a thread, status line says when done). Backups: a snapshot every few minutes while the song changes (src/project/backups.cpp; Config > Backup), File > Backups lists them and opens one as an untitled song. New From Existing (Clear Arrangement, Clear Patterns and Arrangement: keeps instruments and samples, snapshots a backup first, no confirmation prompt yet). The window opens at the size (and maximised state) it had when it was last closed (Config: windowWidth, windowHeight, windowMaximised). Menu rows are full-strength text with dim right-aligned shortcuts; tick boxes and the transport icons are drawn at 75%. Not ported: Open from link, the backup download/folder options, Save folder, Reload app. Splash: the Wax logo and a loader bar at start (--no-splash / --splash).
- Info screen: the song's notes (saved as song.info, one undo step each time the box is left). Config screen: theme, follow, wire colours and dashed control wires, reset; kept in config.json in the preferences folder. Web settings not ported: most of the rest (sample, resynthesis, console, MIDI, backup, export, meters, script, visual, font size, tint, scope...).
- Graph wiring now as the web: drag output to input or free input to output; a port with wires picks up a wire (drop on a port to move, elsewhere unplugs, Esc restores, Shift+drag a new wire); click a wire to select, Delete cuts; loops refused (message under the graph); hover text for ports and wires. Dragging a tile onto an audio wire puts the node into it (InsertOnWire: first input and first output; the wire lights up, the status line says so; one undo step apart from the move); Config > "Graph: dragging a node far out of its chain takes it out" (off by default, as the web) or Shift+drag takes it out, its neighbours joined (PullOut, a dashed line shows the join); Esc during the drag moves the node alone. Tab on a port with several wires lights the next one, and a press on the port picks that one up (Shift+Tab goes back).
- Instrument screen browser options: voices, tracks (a spin box, 1 to 8), sleep when quiet, move earlier/later (undoable, saved). The browser switches to Machines on the Instrument screen and Patterns on Song/Pattern. Also rename (a box), duplicate and remove (refused while a lane plays it or a sidechain/meta machine refers to it). Presets: a list under the machine options (click recalls, Save/Overwrite/Rename/Delete; ids stable for command 00; a preset also keeps the nodes' drawings (node.data): saved with it, put back on recall, one undo step). Missing: new instrument name/kind box, library. Layout rule from the user: the native UI may be cruder at first, but things must sit in roughly the same places as the web app.

- Sample screen (F4, src/app/sample_view.cpp; the audio tools are src/project/sample_edit.cpp, a port of the web's sampleedit.js and the sample parts of ops.js): the samples in a list, the loop and sustain loop (on/off, start, end, crossfade), selection, rate and the three levels as small controls, the edit tools (crop, cut, silence, reverse, normalise, fade in/out, remove DC, bake crossfade, copy, paste) as words and as Shift+C/X/S/R/N/I/O/D/B, Ctrl+C/X/V (Shift+V overwrites), and the waveform with the loops, selection, slice markers (with their Off-cell hex) and playhead: drag selects, Alt+drag makes or moves the loop, Ctrl+drag the sustain loop, a loop edge grabs when the mouse is on it, Alt+click makes a slice marker (Alt+drag moves, Alt+double-click removes), click puts the playhead, double-click clears the selection, Ctrl+wheel zooms, wheel and middle drag move along, Shift+Z/A/W zoom to selection/out/whole, Shift+M/U mark and remove a slice at the selection. Every change is one undoable SetSample edit (the sample as the file keeps it, so it is saved as 16-bit PCM); a slider drag folds into one step; Ctrl+Z is the same global undo as everywhere (the web keeps a separate history per sample). Document::takeChangedSamples + syncSamples give every node that plays the sample the new version live (Engine::sendSample, via the queueSample queue). Piano keys and Space audition the sample through the preview mixer, pitched by resampling (root note C-5), without loops, from the start (Space: from the playhead); the web plays it through the sampler with its loops. Not ported: spectral sharpening of the spectrogram, piano roll (Shift+P), chord detection (Shift+H), hide-switches for the loop/selection display, typing a value in a number field (the arrows and the wheel step it).
- Sample screen, name field (Enter renames; instruments that play it follow: RenameSample), Remove (refused while an instrument plays it: RemoveSample, undoable), and - / + nudge the current slice marker by one frame.
- Sample screen, record what you hear (native only): a button under the list, or Ctrl+R, records the output as it goes to the device (Player::fill: song, keys, preview) through a lock-free ring (src/live/recorder.h) that the window empties every frame on any screen; stopping trims the silence at the ends and adds it as a new sample "rec", "rec2"... (AddSample, undoable). A "from: wax / sound card" choice under the button: sound card records everything the default output device plays, other programs too (src/live/loopback.cpp, WASAPI loopback through miniaudio, converted to Wax's rate; Windows only, elsewhere it says so). Not the sound card's input (mic / line in): a gap.
- Sample screen, keyboard (native only, the web has no such layout yet): three places take the keys, as on Impulse Tracker's sample screen, and Tab / Shift+Tab go round them (Dear ImGui's own tabbing is off on this screen): the numbered list (Up/Down, PgUp/PgDn, Home/End, Enter, Delete removes), the settings as one list of fields (Up/Down pick, Left/Right change with Shift/Ctrl steps, Enter types a value, Space flips a loop), and the waveform (Left/Right the playhead, Ctrl a pixel, Shift grows the selection, Ctrl+A all, L / Shift+L loop or sustain loop on the selection, Delete cuts, Esc drops the selection). The selection's From/To boxes went (the waveform and keys set it); the browser's "samples in this song" list is hidden on this screen (the screen lists them). A shortcut sheet beside it. The web's Sample screen stays as it is (the user is happy with it): not a gap to close.
- Replace: with the Sample screen shown, the Samples tab offers "Replace <sample>" for the picked file (new audio, levels kept, loops/markers dropped; one SetSample edit).
- Spectrogram (src/project/spectrogram.cpp, a port of spectrogram.js, checked against its numbers): the Spectrogram / Waveform word on the Sample screen switches the display; one cell per pixel over the part shown, drawn as a texture (pixelTexture in icons.cpp), with the loops, selection and markers over it.
- Auto-slice (Shift+E or the word beside Spectrogram; src/project/onsets.cpp, a port of onsets.js checked against its frames): a dialog with sensitivity, shortest gap, "replace the markers in range" and "whole sample", a live count of the hits, and faint ghost markers on the waveform; Slice writes the markers (one undo step). The settings live in the screen, not in config.json yet.
- Config: new groups Editing (Up/Down wrap rows, Left/Right wrap lanes) and Sample (auto-slice settings, hide switches for the loop/selection/sustain regions, slice hex mode, ask-before-reading size). In the Pattern screen's All lanes view Left/Right now carry the cursor into the next lane at the first/last column (laneWrap: round the ends), as the web app does. The auto-slice dialog edits the same settings (saved in config.json).

- App start: with no file given the app opens a new empty song (the master lane only; blankProject() in tools/wax_app.cpp) instead of asking for a dropped file. The header begins with the small Wax mark and the File menu, to the right of the rail's thin dividing line.
- Config > Engine: render threads (1 to the cores the machine reports; saved as `threads`, `--threads` still overrides at start). Shows cores available and in use, with the hint that using all cores may not be in your interest. Changing it stops the sound card callback, rebuilds the engine's thread pool and restarts the audio (the sound is the same on any number).
- Graph: right-click a tile > replace... opens the add menu for the type it becomes (ReplaceNode, a port of edit.js replaceNode: wires follow by port name or position, same-range parameters keep their values, a node named for its type gets the new type's name, exposed columns/commands/sample choices follow or go; undo restores the machine exactly). Pattern view (all lanes): lane names are drawn over the cells, not as cell text, so a long name no longer stretches its first column.
- Graph: right-click an audio wire opens the add menu (only types with an audio input and output); the pick is added at the wire and wired into it as one undo step (FollowedEdit of AddNode + InsertOnWire).
- Graph keys and groups (as the web's patcher): drag on empty space to lasso nodes (Shift+click adds or drops one); a group moves together (MoveNodes, one undo), Ctrl+D duplicates the picked node or group with its wires between them (DuplicateNodes), Delete / Backspace / Ctrl+X removes (one undo for a group), Alt+R removes and joins the wires round (JoinAround + DeleteNode), Tab / Shift+Tab step through the nodes left to right, Alt+arrows go to the nearest node that way. Keys act while the mouse is over the graph and no text box has the keyboard. Not yet: Alt+V (keep pictures), arrows into the param panel.
- Node help: Shift+F1 on the Instrument screen opens the picked node's help in a floating window (src/app/node_help.cpp; the written pages of help.js and every parameter hint of hints.js are generated by `node tools/gen-node-help.mjs /path/to/webtracker > src/app/node_help_table.inc`): summary, ways to get the most out of it, limits, links (open in the browser), sections, then ports and each parameter with its hint and range. Nodes without a written page show the ports and parameters. Hovering a parameter's name in the panel shows its hint and range.
- Build note: always check the build's exit status; an earlier run grepped the log for the wrong pattern and tests ran on a stale binary. Fixed: document.cpp helper order, graph_view.cpp include, the node_help.cpp target.

- Pattern editor column widths are fixed from every row (heading or widest cell), so they no longer change while scrolling. A song without a master machine gets BPM/Swg/TPB/Vol columns only; the limiter's and carve stage's columns appear when exposed from the parameter panel (saved masters keep what they saved).

- Exposed-parameter dock (`drawExposedDock`, param_panel.cpp): a window at the graph's left with a row per exposed column of the machine (named by its label, same bars/menus as the parameter panel via the shared `drawRow`); shown only when something is exposed. Still to do: keys into the docks, pin/float copies for other machines.

- Parameter views: a panel wider than ~330 px shows each row's buttons (e: pattern column on/off, p: port on/off, and the column's width 1h/2h/4h, "--" when not a column), as the web does; narrower, only the right-click menu. The parameter panel and the exposed dock are both dragged by their title and resized by their edge; their height follows the rows (what last frame's content needed), at most 2/3 of the graph area, then a scrollbar.

- Equaliser response picture (`app/node_response`): the picked (or Alt+V kept) eq node shows its combined response, each band's thin curve, numbered dots and cut triangles beside it; dragging a dot sets the band's frequency (sideways) and gain (up/down, the dot sits on the combined curve), a triangle sets a cut; one undo step per drag (SetParam merged). Not yet: arrows into the param panel, nudging the graph clear of the exposed dock on load.

- Nudge: the first time an instrument's graph is shown with the exposed dock over some of its nodes, the whole graph moves clear of the dock (down when that fits the view, else right), as one MoveNodes edit (the web's `nudgeClear`).

- Parameter view keys (both panels): while the mouse is over a panel and no text box has the keyboard, Up/Down choose a row (a thin accent mark at its left), PageUp/PageDown jump eight, Left/Right change it by 1% of its range (Shift 5x, Ctrl 0.2x; whole steps for integers), Home/End set the minimum/maximum, Enter opens the row menu. Alt+arrows stay the graph's. Not yet: a pin/float copy of a panel for other machines.

- Floating parameter windows on the Song and Pattern screens (`drawFloatPanels`): the status bar's "params" button shows a window with the exposed sliders of the cursor lane's machine (follows the lane); its "pin" keeps a window for that machine open (several can be pinned; X or "unpin" puts one away). Same rows, keys, buttons and dragging as the exposed dock. Pins are not saved yet; pop-out windows not ported.

- Fix: the floating panels (parameter panel, exposed dock, follow/pinned windows) went behind the main window as soon as the graph was clicked (it took the focus and came to the front); the main window now has NoBringToFrontOnFocus.
- Step levels window (`app/gate_window`, SetNodeData edit): "edit steps" in the parameter panel of a trance gate or arpeggiator opens bars for the node's data.gate (click/drag to draw, presets trance/16ths/8ths/offbeat/gallop/swell/random/open); the arpeggiator reads the first 16 of the 64 levels. First of the web's per-node views; the others (taps, spectrum, canyon, drum, kaleidoscope, ...) are still to do.

- Spectrum bars for the additive synth ("draw spectrum", 32 partials, presets saw/square/triangle/organ/hollow/formant/sine) share the window below.
- Wave and curve drawing window (`app/shape_window`): "draw wave" on an oscillator (one cycle of 128 points, data.wave) and "draw curve" on a waveshaper (129 points, data.curve, optional symmetric): drag on the pad, presets, and for the wave smooth/flip/reverse/mirror/random; one SetNodeData per change, a drag is one undo. Not yet: the FM synth's per-operator waves, westcoast's drawn wave, spectrum (addsynth), taps (delay), chord names, wavetable, genexpr code, and the web's other per-node views.

- Tap view for the delay ("edit taps", `drawTaps` in shape_window.cpp): level stems and pan dots, click empty space to add (up to 16), drag to move, double-click to remove/centre, presets even/ping-pong/accel/random/default; the comb response curve of the web's view is not drawn.

- FM synth: "draw wave" has op 1-4 tabs (data.waves, one 128-point wave per operator), in the same window as the oscillator's wave.

- Chord node: "edit chords" opens the 256-slot window (pages 0x-Fx, a box per slot with the notes it makes, unreadable names marked); data.chords, one undo step per slot.

- Westcoast: "draw wave" shares the oscillator's wave window (data.wave).

- Wavetable: "edit table" opens a window with the table stack (bundled set or cut from a sample, per-frame size), waves A and B cut from any sample (frame box, ±16, snap, click the strip) and the blend at the current mix; data.table/pair as base64, data.meta remembers sources, one undo step each. `SetNodeData::also` sets a second key in the same step; a null value erases a key.

- Parameter-only node pictures (`app/node_pictures`, shown beside the picked node or with Alt+V like the envelopes): prismacanyon (echo bars per delay line against the song's ticks, pan and cutoff per line), ensemble (the three delays' length over 4 s), haas (early/late pulses and the mono comb). Display only: the sliders move them (the web's haas pulse drag is not ported). Still to do: the pictures that need the audio thread to report (notepan, pogue, filterpro, ...), and the other parameter-only ones (granular, membrane, kaleidoscope, drum, sympathy, compass pad and wave sequences, pulsar; reflect, rotary and khufu are done).

- Pictures: reflect (the room from above: drag the sound, the listener and the room's corner; the echoes in time) and rotary (horn and drum turning at the speeds the node's rule gives them, the stop/slow/fast switch is clickable). Picture handles use params starting with '@' (`dragPictureHandle`).
- Pattern view: the gap between two columns is exactly one character (cell padding is half a character each side).

- Pattern view text size: Ctrl + mouse wheel over the pattern grows or shrinks its text (50% to 300%, kept while the app runs; not yet saved in the preferences).

- Khufu picture: two cycles of the low/mid/high registers, each faint and the mix as it is added up.

- Membrane picture: the head with the pattern of the picked mode (filled dot up, hollow down, a cross where it is struck) and every mode as a stem along its pitch; click a stem to see its pattern (kept for the session). Uses `membraneModes` from the node itself so it agrees with the sound.

- Showing or hiding a parameter column now moves the cells of the patterns with it (`SetExposed`: the cell is taken out of, or a blank put into, every row of every lane that plays the instrument; undo restores the rows). Before, the rows kept their old cells and everything after the column slid into the wrong column. Meta lanes are remapped too: `visibleMetaSpecs` (seq/columns) says which of a meta machine's columns show, and `SetExposed` rebuilds the rows of its lanes from the columns before and after. Ctrl + wheel over the pattern changes the saved "Text size" setting; `--all-lanes` shows every lane side by side in screenshots.

- Granular picture: the sample (waveform, position, the spray band, a scan arrow), the grains (shape, density, overlap) and the cloud (pitch, reverse, spread). A node with a picture and envelopes (granular) shows the envelopes under the picture. Still to do among the parameter-only views: kaleidoscope, the drum machines, hat2, sympathy (live), compass pad and wave sequences, pulsar.
- Double-click on empty graph space opens the add-node menu (as the web app).
- File > Recent: the last 10 songs (opened or saved), kept in the settings; one that has moved shows dim and opening it only warns in the status bar. Mixer dB scale: a space before the 0 so first digits align.
- XM files: the xmchan node (one FastTracker 2 channel: instruments with keymaps, volume and panning envelopes, fadeout, auto-vibrato, the volume column, the XM effects, ping-pong loops, linear or Amiga periods) is a bit-exact port of the web's; the `pingpong` sample key is read and kept. File > Open (and dropping a file) reads a .xm as the web does (src/app/xm_import.cpp, port of src/project/xm.js: the order list played out, a lane per channel, every instrument's samples, global volume to the master lane) and opens it as a new untitled song, with no confirmation prompt. tests/songs/xmchan.xm and xmchanamiga.xm (made by the web's test fixture) open and render the same samples as the web's own import (`wax-tests --xm`). The web's MOD and MIDI importers are not ported; the machine's panel has no instrument/envelope picture yet (its keymaps and envelopes live in the node's data).
- Piano: `felt` (a mass on a nonlinear felt spring through the strike comb, calibrated by bisection to the plain pulse's contact time), `board` (32 fixed damped soundboard resonances; `quality` 1 uses 12) and `knock` (damper tick) , `muffle` (a lowpass that opens over 25 ms on the attack) and `scatter` (a correlated-noise wobble on that opening) are bit-exact ports of the web's (tests/songs/pianofelt). The plain hammer pulse is band-limited before it is sampled (a Hann kernel four samples wide, a null at Nyquist, 8x oversampled; the blow is delayed two samples), so the transient of a high note does not alias. `contact` (the hammer's time on the string as a multiple of the natural length; the push stays the same, so the level does; 1 changes nothing) and `strike` (the treble's short hard hammer blow layered under the lower notes, through the same comb and a lowpass that follows the key, fading out up to C7; tests/songs/pianostrike) is a bit-exact port too. All default off, so older songs are unchanged. Not modelled yet: sympathetic resonance inside the node (the follow-mode `sympathy` node after the voices does it), longitudinal and phantom partials, string-to-string coupling beyond the prompt/after split, una corda.
- IT files: the itchan node (one Impulse Tracker channel: volume column, effects D-Z, instruments with keymaps, volume / panning / pitch / filter envelopes, fadeout, New Note Actions with DCT / DCA and S7x, the resonant filter, sustain and ping-pong loops, auto-vibrato, and IT 3 mode with stereo samples and equal-power loop crossfades) is a bit-exact port of the web's (tests/songs/itchan, itchanamiga, itchan3). File > Open and dropping a .it read a module as the web does (src/app/it_import.cpp, port of src/project/it.js, including IT 2.14 / 2.15 decompression); tests/songs/itchan.it and itchanamiga.it open and render the same samples as the web's import (`wax-tests --it`). A sample slot is a proxy of its bank sample (`data.smp[slot].proxy`: a stretch of the sample and loops / sustain loops of its own, which the node applies in buildBank, as the web's buildSlot does; tests/songs/itchanproxy); the node rebuilds its slots when its data changes. The web's panel for it (sample area and instrument envelopes, build 793) is NOT ported: native has no UI for editing proxies, instruments or envelopes yet. The Cmd column carries every row's effect word (`01xxxx`), which is what starts a row. Not done (same as the web): custom MIDI macros, random volume / pan swing, note fade, notes above G-9, old-format instruments, mixing volume. Formulas not checked against Impulse Tracker itself, only against the web: vibrato, tremolo and panbrello shapes and depth shifts, auto-vibrato, arpeggio (linear periods only), fadeout scale, a note off with no envelope and no fadeout cutting the voice.
- Kaleidoscope picture (band with draggable ends and body; output tiles/overtones; no live spectra). File > Recent is now a submenu.
- Drum synth picture: envelopes, click, composed root note and first 25 ms, rendered by the node's own code offline (a click from a sample is not drawn). drum2/hat2 (bezier drawings) still to do.
- Drum synth 2 and hi-hat 2 pictures: the drawings with their lengths and the hit(s) rendered by the node's own code (the drawings are edited in the envelope window).
- Song screen: keyboard cursor (arrows row/lane, Tab, PgUp/PgDn 16 rows, Home/End), Enter opens the pattern under the cursor (creates one on empty space), Esc ends editing, H / Config toggles pattern names (hex number stays; default off as the web), click a tick number plays from there, shortcut sheet for the Song screen. Still to port from the web sequence view: remove, clone, slice, resize, move, push/pull, mute, colour, glue, selection.
- Song screen edits: remove, clone, slice, move, resize, push/pull, mute and note-off marks, colour, insert-over (src/edit/sequence_ops, one undo step each via SetLaneSequence; unit-tested). Pattern editor: thin lines where patterns start and end, the patterns other than the one under the cursor dimmed, status bar says which placement (2 of 8). Still to port: block selection and glue, waypoints.
- Song screen block selection (Shift+arrows, tinted), Delete clears the patterns starting in it, G glues it into one new pattern per lane (a prompt when some lanes play nothing there), W / Shift+W waypoint (restore is one undo step). Multi-lane edits go through SetLaneSequences (unit-tested). Still open: block copy/paste/duplicate (Ctrl+C/X/V/D), loop around pattern (Shift+L).
- Alt+S solo / Alt+M silence the cursor lane (Song and Pattern screens), S button beside M in the mixer; solo is transient (Lane::solo/soloMuted, Document::toggleSolo, mask value 3).
- Song screen blocks: Ctrl+C/X/V/D (capture/placeClip in sequence_ops: same lane = same pattern, other lane with equal columns = copy; duplicate copies below and moves the selection). Fixed MSVC C4996 (u8path).
- Tidy: the Song screen keyboard moved out of tools/wax_app.cpp into src/app/song_keys.{h,cpp} (SongEdit state, songCursorKeys, songBlockKeys, laneSoloKeys, glueBlock); wax_app.cpp is down by ~270 lines. New keyboard features go there.
- Graph view: middle-button drag pans the view (GraphViewState::pan; the tiles stay put). Parameter panel: the active-row marker stands half a character clear of the name, and the pattern-column tag (short name + hex) is no longer drawn, as in the web app.
- Notes: a "note" graph node (data { text, open }), no ports and no sound; Control > note in the add menu, folds with the marker at its left, press the text to type (one undo step on leaving, Esc leaves). Web app needs the same node type to show them.
- Playhead: one thin red line gliding through the playing row (no tint, no marker, no Config choice). The display follows the song as it is HEARD: `AudibleClock` (tools/wax_app.cpp) looks the audio thread's tick up as it was one device latency ago (`AudioOut::latencySeconds`), so the line and the follow scroll no longer run ahead of the sound.
- Notes (graph): the text is UI size (12px), the note sits on an amber tint, the whole strip down its left edge is the drag handle, and the fold marker and a tint tickbox (`data.fill`, on unless false; changes only the background) sit at the top right. Same layout in the web app (build 777).
- Pattern follow: the scroll and the playhead line move by the MEASURED row pitch (rows drawn last frame), not the line height: a table row is 17px here where the line height said 20, which made the scroll run ahead of the playhead. The note node is renamed `msg` (files saved with `note` load as `msg`; matches web build 778).
- Song screen: Shift+L loops round the pattern under the cursor (again removes it; `seq::loopAround`), L switches the loop, Ctrl+B/E/L now work on the Song screen too (a row is a stretch of ticks: the loop starts where the row starts and ends where it starts). Config > Song screen: Song overview on/off (`seqOverview`), and Pattern minimaps (src/app/minimap.cpp, a port of seq/minimap.js: notes by pitch and velocity, note lengths, note off/cut caps, a parameter strip) with the web's three sub-switches. Off by default, like the web.

- Vector window (src/app/vector_window.cpp): compass pad + wave sequences, path and lanes editable, opened from the param panel ("edit pad and waves"). Pulsar and pulse-train tiles draw five periods of the train with masked periods faint (node_pictures.cpp).
- Instrument graph extras: live spectra in the kaleidoscope picture (core/probe.h: the node publishes while its picture is watched); clicking a drawing's title in the drum2/hat2 pictures opens the drawings window; genexpr code window (app/genexpr_window: templates from tools/gen-genexpr-templates.mjs, compiler diagnostics with line/column via checkGenExpr; no syntax colouring or line gutter yet); pinned parameter windows are remembered in the config (pinnedMachines). Not ported: pop-out OS windows (the SDL renderer backend has no multi-viewport). Text: ProggyVector through FreeType (fetched by CMake when not installed).

## Retrofit todo (decisions to settle in both apps)
- (Settled) Song screen: Enter opens the pattern (a new one where none is), Ctrl+Enter solo-edits it ("No pattern here." where none is), as in the web app (its seqview.js). On the Pattern screen Alt+Enter solo-edits the pattern under the caret, or leaves solo-edit (the web's view.js).
- (Settled) Pattern screen Esc, as in the web: drops a selection; then leaves solo-edit; then goes back to the Song screen.
- (Built, to be tested by ear) Twin filter machine (`twin`, `src/nodes/twinfilter.cpp`, picture in `node_pictures.cpp`; spec in `docs/twin-filter.md`): two multimode filters with low/band/high levels, series-to-parallel blend, harmonic lock with detune, follower and LFO, drive/tilt/noise/feedback, first pitch follower; the picture shows both curves, the pair and the overtone lines. Web and native renders are bit-identical. Two drawn Bezier envelopes (the env2 editor; started by the input rising through `trigger`, each filter picks one and has a depth in octaves) are in both apps, bit-identical. Still to do: live (audio-driven) curves, the lock ratio as an interval name, a quality setting if it proves heavy.
- Rule for all of the above: the web app's key handlers are the ground truth for what a key does (src/seq/seqview.js and src/seq/view.js for the Song and Pattern screens, src/main.js for the global keys), not its shortcut lists or ours, which may have drifted. When a key differs, port the handler's behaviour, then fix the sheet.

- Node strip (`app/node_strip`): a narrow band over the bottom of the graph (the web draws these UIs below it), one group per node in graph order for every node with a picture, drawings or an editor window: all its parameter bars (the column scrolls), the response/room/echo picture and the envelope picture fitted to the strip's height (never below 0.3 of their size), one editable Bezier canvas per drawing (env2, twin, drumsynth2, hat2, compass, khufu, pulsar; the tool row stays in the window, "draw envelopes"), and the buttons of the node's editor windows. The grip on its top edge sets the height (saved), pulled all the way down it hides, double-click resets. While it is shown the pictures no longer sit beside the tiles. Space pictures (`app/space_pictures`, shared drawing helpers in `app/picture_canvas.h`): headpan, ringmod, notepan, sympathy, filterpro (live ones read their node's probe; the shared maths is in nodes/specpan_core.h and filterpro_response.h) and specpan, with their drags and buttons (`@sp.`, `@set:`, `@flip:`, `@nudge:` handles). Not hand-verified: the drags and buttons. Parity gaps: cardinal's panels (oscillators, filter, envelopes, LFO) have no native picture yet; spectrum and vecmix's pad are covered by their editor windows (strip buttons). Text in the tall pictures (reflect, drum, twin) gets small at the default height: drag the grip up, or a "show this picture full size" toggle may be needed.
- Pogue picture (`app/pogue_picture`, the web's pogueview.js in five parts side by side, also in the node strip): the voices over the last six seconds (live: the node reports their delays, the detector's fast/slow ratio and which triggers fired through the node's probe while the picture is watched; the detector then also runs with onset at 0, as in the web, without changing the sound), the filters, saturation and bits, feedback, and the pattern's steps. Drag the two edges of the delay band, the onset line and the two filter cut-offs; click a step to turn it on or off. Not checked by hand: the drags and the step clicks (only a headless render of the live part).

- Draggable pictures, second round: handles described by `app/map_handle.h` (`addMapHandle` maps a position in a rectangle onto parameters; no drag function per picture): prismacanyon (each line's first echo for its level, the pan dot, the cutoff text for its damp), ensemble (the first peak: slow and depth), granular (position marker, spray edge, second grain for the density, the pitch/reverse/spread tracks), khufu (a dot per register), pulsar and pulsetrain (formant), specpan (mono edge, each band's bar in the custom shape), notepan (the field's two edges for the range, the rotation ring for amp). Every handle: double-click puts what it edits back to its default, Shift slows the drag to a tenth. Not done: canyon's time and granular's size (the picture rescales with them, so a position cannot name a value), the drum synth's curves and hat2 (their Bezier drawings cover them), sympathy per string (the node has no per-string parameters), headpan's ear bars (derived values, not parameters), ringmod's carrier (already dragged). Not hand-verified: the drags.

- Cardinal picture (app/cardinal_picture): the web's four panels (oscillators, filter, envelopes, LFOs) ported, drawn from the node's own code run offline. Draggable: cutoff dot, the mod-envelope sweep edge (e2cut), each LFO's height (amount). Not drawn by hand-check yet; the picture is tall, so in the strip it is small until the full-size toggle exists.

- Drawn-hit strip (drumsynth2, hat2): a grid of two columns of two cells, each cell a Bezier drawing (in the colours the old small graphs had, with its ms axis from the rate settings) or a hit waveform: pitch over volume, then noise over the hit; a hat has closed over open, then the two hits. The graph tile's picture (`drawDrawnHit`) is unchanged.

- IT channel envelope `rate` (web 802): an envelope's position moves `rate` per song tick (default 1); native follows. The web panel's rulers (ticks and time), the rate slider, the loop slide, the playhead level and the xfade bands are not ported: there is no native itchan panel yet.
- IT 3 sustain loop that follows the pitch (web 803): `proxy.sus.track = { mode: 'center' | 'left' | 'right', amount }`, the width times 2^(amount * octaves above C-5), kept inside the sample; native follows (test song `itchantrack`). Only the sustain loop has it; the same could be given to the main loop. The panel's controls are web only.

- File association (`app/file_association`, Windows only): Config > Files has "Open .wax files with this Wax", which writes `.wax` -> `Wax.Song` (icon and `"wax-app.exe" "%1"` as the open command) under HKEY_CURRENT_USER\Software\Classes, so no administrator rights, then tells the shell. The app opens the path it is given; on Windows the command line is read as UTF-16 and converted, so a path with accents works. NOT compiled or run here (no Windows toolchain in the workspace): check on Windows that the button appears, double-click opens the song, and that a path with an accent works. If the user later moves wax-app.exe the button reappears (the stored command no longer matches) and registers the new place. A second double-click opens a second window; a single running instance that takes the file is not done. The exe has no embedded icon yet (the .wax icon is the exe's first icon resource, so it shows the generic one until one is added).

- Graph wiring, second round: ports are a little larger and swell as the mouse nears them (more while a wire is pulled, when the ports it can land on are larger from the start and the one that will take the drop gets a ring). While a wire is pulled only the side it can land on counts, with a 30 px reach, so a nearer port of the wrong side no longer steals the drop. A faint dashed "desire line" runs from the wire's fixed end to the port a release would use; the wire itself follows the mouse. Not hand-verified: a real drag (the headless harness can click but not hold and drag), so the feel of the reach and swell sizes (`kPortRadius`, `kPortReach`, `kDragReach`, `kNearRange` at the top of graph_view.cpp) wants a try.

## Pad synth (native)
- `padsynth` and `spreadosc` are ported from the web with bit-exact output (tests/songs/padsynth). Both share `padcore` (PADsynth table build); settings changes are heard from the next note.
- `wax-app --drag "x1,y1;x2,y2"` holds a mouse drag for screenshots (graph wiring and tile-onto-wire checks).

## Pattern editor right-click menu (gaps)
The menu has the web's items. Interpolate (Ctrl+I) works as in the web. These are stubs that only say so in the status line: Randomize (Ctrl+R, with Alt+R to roll again), Chord pool (Alt+C, the web's tool that revoices the chord under the caret), "What does XX do?" (command help), Machine help (Ctrl+Alt+H).

- Row remap: adding a note column now pads the placed patterns (SetNoteColumns). Exposing or removing parameters, and trigger columns, likely have the same gap (rows keep the old cell count); check and give them the same treatment.

## App structure (tools/wax_app.cpp and tools/wax_app/)

The web app was split so each concern has one owner; the native app followed, in steps that each kept behaviour identical. Check a step
with `tools/golden.sh save DIR` before and `tools/golden.sh check DIR` after (build the "before" in a second worktree; run both from the same
directory, since the Sample screen shows the folder).

Where things are:
- `tools/wax_app/app_state.h`: `Options`, `Session` (one song, loaded), `Screen`, `KeyFocus`, `KeyboardEnv`, `FrameContext`, the dialog globals, and
  declarations of what the parts call in each other.
- `tools/wax_app.cpp`: the frame (`drawFrame`, which calls the parts), the helpers (theme, export, splash, blank project) and the
  main loop.
- `header.cpp` (`drawHeader`, `drawRail`), `keyboard.cpp` (`handleKeyboard`, `keyFocusOf`), `browser.cpp` (`drawBrowser`), and one file per screen: `song_screen.cpp`,
  `pattern_screen.cpp`, `instrument_screen.cpp`, `info_screen.cpp`, `config_screen.cpp`. The Sample screen is one call into src/app.
- `app::Handoff` (src/app/handoff.h): what the Song screen asks of the Pattern screen (lane tab, cursor tick, scroll, reveal of the pattern
  entered). One-shot messages with one entry point (`openLane`), taken once (`takeScroll`, `landed`).
- `KeyFocus`: who the keyboard goes to (sequence caret, grid caret, grid editing, piano keys), asked at each key because Enter and the arrow
  keys change it within the frame.
- `Session::SoloEdit` begins and ends solo-edit together with the editor (`begin`, `end`).

Left:
- Nothing structural is open. (The text boxes' `infoFocused`, `nameFocused` and `renamingMachine` flags only stop a box's buffer being refilled
  while it is being typed in; the keys themselves are routed by ImGui's `WantTextInput`, so they stay where they are.)

## Graph toolbar (src/app/graph_toolbar.cpp)

A small row of icon switches, centred inside the top edge of the graph window; the node picker (the trail and the bank) stays at the right edge
as its own thing. Each switch is a Config setting too: grid (`graphGrid`, with `graphGridSize`, `graphGridMajor`), snap (`graphSnap`), dashed
wires (`wireDashed`), straight short wires (`wireStraight`, pixels; 0 keeps every wire curved), pull out (`graphPullOut`) and hide command
parameters (`pvHideCc`).

Gaps against the web's graph rail:
- Compact nodes (`nodeLook`): native draws only the compact look, so the web's seventh switch has nothing to switch to until the classic tiles are
  ported.
- Hide command parameters hides the rows a command in the instrument's table writes; the web also hides the sampler's own command parameters
  when the instrument has no table, and has a `cc` button in the parameter panel's title that does the same.

## Mouse selection (drag)
- Pattern screen: a drag from a cell selects a rectangle within that cell's lane; Song screen: a drag from a tile selects a block (lanes x rows), as Shift+arrows do.
- Drag at the edge of the view does not auto-scroll: the web does not either (parity, left as is).
- Pattern screen keys follow the web: Ctrl+Up/Down transpose notes (Shift: an octave), Alt+Up/Down nudge the tempo (Shift: 10 bpm), on every screen; Ctrl+Up/Down steps the pattern list on the Song screen only.
- Gap (parity): typing a note where no pattern plays makes a pattern here (`CellEditor::setCell`); the web says "No pattern here. Press Enter to insert one." Check which is wanted.
- Divergence by request: a new pattern (Enter on the Pattern screen or in the sequence, G on the Pattern screen) starts on a multiple of 16, at the caret's block, or at the nearest free block when that one is taken (the web says "A pattern is already here.").

## Pattern toolbar
- The pattern editor has a toolbar like the graph's (toolbar.{h,cpp} draws both): all lanes, tint, hear notes, hide empty columns, solo-edit shows the song, follow. The same settings are still in the browser's "Pattern view" group; more switches to come.
- The node bank on the Instrument screen stops above the node strip (it scrolls), and the strip spans the whole window.

## Edit step and preview time
- Edit step (Settings.editStep, 0 to 16, default 1; in the browser's Pattern view group): rows the caret moves down after a value is entered. Web: Config > Editing. No key for changing it yet.
- Preview time per machine (Instrument::previewMs, saved as `previewMs`; the browser's instrument group, web: the "ms" field by Tracks): a note played from the keys sounds at least that long; a held key sounds while held. Native keys never repeat (IsKeyPressed without repeat); the web now ignores `e.repeat` for typing keys.
- Preview time is for the computer keys only, as in the web: MIDI-keyboard notes stop with the key (web main.js `midiVoices`), and the web has no hear-on-move preview. Applying it to MIDI would be a change to make in the web first.

- Live notes (`Player`): a MIDI or key note is held until its release; the release goes to the machine the note started on (even after the lane or machine changed), and MIDI all-notes-off (CC 120/123) releases every live note on its machine. The status bar's panic stops every voice of every machine (`GraphRuntime::panic`, as the web's Panic) and lets go the keys held. Gap: the web's Cut (halt all audio computation until Play) has no native button.

## Piano realism
- Piano `realism` (0 off, the default): 1 = one string, one voice. A key struck again while it still rings goes to the voice that holds it (engine: `NodeType::restrikeParam`), and the hammer hits the strings as they are instead of a fresh copy starting from silence. Saves voices and CPU (about 30% on the cloves song).
- Gap (parity): the web piano has no `realism` parameter yet; a .wax file that sets it plays the old way there.

## Built-in rooms (convolver)
- Convolver `room` (0 = the sample, 1 studio, 2 chamber, 3 hall, 4 church, 5 stonehenge): impulse responses built in `nodes/rooms.cpp` from room physics (image-source early reflections, three-band noise tail, energy from the critical distance). Measured RT60 matches the table. A new piano (machine tree) gets a convolver set to the hall at mix 0.2 after its voices. Native-only additions like this live in `app/native_additions.cpp` (a wire-insert table for machines, a hint table for parameters), applied on top of the generated tables; delete an entry there once the web app has it.
- Room 5, the centre of Stonehenge (about 2200 BC), is data (`nodes/stonehenge.cpp`, `stonehenge_data.inc`) simulated by `tools/stonehenge`; its README says what is fitted. Reflections only.
- Convolver `truestereo` (off, on, pair; native only): four responses instead of two, so each input reaches both ears. The rooms are made with a left and a right source (`RoomSource`); a stereo sample's right source is its mirror image, stretched 3% so centred sounds stay wide; pair takes the next sample. Off is sample for sample the web's.
- Gap (parity): the web convolver has no `room` or `truestereo` parameter or help text for it (its hint is in native_additions.cpp until the web has it); web needs the same generator to play files that use it.

## Caret past the song end (web 832, native)

- Only the Song screen's caret may go past the song length (`CellEditor::setPastEnd`); leaving the screen clamps it back.
- Navigation alone never changes the file. The song grows in 64-tick chunks (`songLengthFor`) when something is put there: a pattern created/placed/pasted/duplicated, or a loop point set with Ctrl+B / Ctrl+E.
- Growth and the edit are one undo step (`GrowSongThen`). No auto-shrink; the `len` field still shrinks.
- Web does the same through `growTo` in `createEditor`, with `onLength` resyncing engine and views.

- Piano 2 (`piano2`, web build 834): a bit-exact port (src/nodes/piano2.cpp; tests/songs/piano2 compared to the web render sample for sample): hammer on a nonlinear felt spring with hysteresis acting on struck-point waveguide strings, strings coupled through one bridge that is a passive modal soundboard admittance (40 modes, 16 at eco), phantom partials, sympathetic strings (held still without the pedal), una corda, per-blow variance. The machine (Physical › Piano 2) and the new Piano's start settings come from the generated machine table. The native-only `realism` restrike of the old piano is not in it.
- Piano 2 shaper (`shape`, `shapeat`, `shapedrive`, `shapebias`, `shapems`, `poskey`, web builds 838/839): bit-exact port (tests/songs/piano2shape, -300 dB against the web render). "draw envelopes" on the node opens the curve (level axis, presets line/soft/hard) and the fade (time axis from shapems, presets full/rise/fall).
- Sample browser bookmarks (native only, so far): a bookmark button left of each folder (and one by the current path) marks it; marked folders are listed first under "bookmarks" with a folder icon and a bookmark at the right edge that takes the mark off, then a line and "folders". Kept in config.json (`sampleBookmarks`). The web app does not get them (the user decided: native only).
- Native IT channel panel (web src/graph/itchanview.js): "edit samples" on an IT / IT 3 channel opens a window. Sample side: the slots (pick each slot's sample from the loaded ones, add, remove), the bank sample's waveform with the stretch the slot plays, its loop and sustain loop (drag the dark edges, the markers or the band; drag across to make a loop, Shift for the sustain loop), on / ping-pong, the crossfade and the sustain loop's pitch tracking (IT 3), `bank`. Instrument side: Use instruments, the instrument (+ adds one), fadeout, the sample its keys play, New Note Action / duplicate check / duplicate action, pitch-moves-filter, the volume / panning / pitch envelopes (on, points, loop and sustain marks, Point / Loop / Sust edit, rate) drawn with tick rulers. Model: src/app/itchan_model.cpp (test document/it-chan-model). Playheads: every sounding voice has a playhead on the waveform in its own colour (golden-angle hues by note number), and its marker's height is the volume the voice has from its envelope and fadeout (src/core/probe.h PlayheadProbe, published by the node about every 23 ms while the window is open). Not ported: the time ruler under the ticks, the screen colour swatch, F1-F8 keys, the character-grid layout (it is a plain stacked window), and the keymap / note remap editor (the web has none either: those come from an imported file).
- Sample ranges (web build 843): a sample's `ranges` ([start, end) frame pairs, sorted by start then end) are kept by the sample edits (insert, crop, cut move them), and the sampler's `range` parameter (command F1 xxyy; older songs get the command on loading) plays one from its start to its end without looping, bit-exact with the web (tests/songs/samplerranges). The Sample screen has the range strip under the waveform (drag to make, drag a bar or its ends, click to pick: shaded on the waveform, double-click selects its frames, Delete removes) and the range table (number, start, end, frames, a cross to remove, "+ range from selection"). The screen's long hint line is a (?) with a tooltip (app::helpMark): the UI carries no long descriptions.
- IT channel Off column (web build 847): `offset` (a 4-hex Off column after Vol, a fraction of the slot's sample) and `blockCount` (Cmd FF; below FFFF, Off is an exact frame: blocks of 65536 frames plus Off's four hex digits; F0 back to a fraction), as the sampler's. The effect O wins on its row. Older songs get the column (and FF, F0) on loading, on both sides (project.cpp upgradeItLayout, the web's file.js); the importers write the blank Off cell. Bit-exact (tests/songs/itchanoffset).

- Piano 3 (native first, 2026-12-22): a whole grand in one node, with one simulated soundboard and the knock on its own path with its own room (docs/piano3.md). No web version yet.
- Brass (native first, spec only, 2026-12-27): lips on a tube, one model for trumpet, bugle, trombone and tuba, driven by drawings of breath, lips and tongue. Design, first measurements and open questions in docs/brass.md. Nothing built.
- Orrery (native first, 2026-12-22): a synth whose waveform is a swaying ring pressed by four orbiting LFOs; steps 1 to 3 of docs/orrery.md are built (ring, strike, orbiters and their phase resets, space, two per-partial filters, the modulation matrix and its window). No web version or render reference yet.
- Djembe (web 848): ported bit-exact (tests/songs/djembe.wax). Pitch drawing in the envelope window with flat/drop/rise/wobble presets. Building blocks (goblet body, jingle rattle) not split out as separate nodes yet.

- Multi-track IT3 (wanted eventually, parked 2026-12-01): a Tracks setting adds internal lanes to one IT channel, each its own note/Ins/Vol/Off and its own Cmd (agreed 2026-12-01), the cells grouped per track (`C-5 01 40 0000 010404 · D-5 ...`). Needs the pattern format to group cells per track; to be agreed before any code.

- Node strip as a rack (2026-12-25; design "A: flat panels"): one unit per node in signal order (`signalOrder`), now also for nodes that only have
  parameters. `app/rack_layout` decides which control a parameter gets (dial, toggle, wave shapes, list) and where it sits, with named groups for
  cardinal and twin (a new big node: add it to `groupTable`); `app/rack_controls` only draws; `app/rack_params` is the mouse. The tooltip, the
  right-click menu and the value mapping are shared with the parameter windows (`paramTooltip`, `paramMenu`, `paramToUnit` in param_panel), which keep
  their bars. `app/rack_pictures`: small pictures for saturator, compressor, delay, hall, chorus. The header's light is the effect's bypass; the
  arrow folds a unit (kept while the program runs, not saved). The strip's usual height is 252 (three rows); a taller strip gets more rows.
  Ctrl+Z / Ctrl+Y now also send parameters and drawings to the engine (before, an undone parameter kept sounding until the next edit).
- Param view markers (2026-12-02): native now draws the web's song-tick lines on time/rate sliders (beat stronger, the one under the value lit, drag snaps, Alt frees; settings tickLines/tickSnap), the value in ticks, the Cmd id (blue stripe on the name), the exposed dot and the pattern hex. Log sliders now start at max/min >= 50 as on the web (was 100).

## Rack: nodes without a signal, and helpers (native only)

A unit whose node works on a signal but gets none (nothing wired into it, or only nodes that get none themselves) is greyed, with a tooltip on its
name; it can still be edited. Pitch and mod inputs do not count, nor does the code node. The helpers (arp, chord, listen, notetrig, nsgroups,
bus-in, sidechain, ctrl, oscout, msg, glsl, tempo) have a tinted plate: orange, or blue on a warm theme. Rules: `nodesWithoutSignal` and
`isHelperNode` in src/app/rack_layout.cpp (tests: rack).

## Squelch panel (native only)

The squelch node has a drawn front (`src/app/squelch_panel.*`) in place of dials: its author's own strokes, as fine lines on one flat grey, with the
lettering (`squelch_panel_lines.inc`). Its three kinds of knob are their own strokes too, drawn turned, and used on this panel only. Slide and drive
sit where the drawing has tempo and group; MODE turns `mode` (web build 912: ladder plain and hot, diode stock and mod; tests/songs/squelchmodes); RUN / STOP is the song's; DOWN and UP move the keys by an octave; the other buttons are
only drawn. In the rack it is the knobs alone; the keyboard joins when the strip is tall enough to show it at 0.6 of the drawing's size
(`fitSquelchPanel`). The button by the name moves it to a window (always with the keyboard, any screen but Sample; the unit folds to its spine) and
back; so do the window's X and a click on the spine. Knobs behave as the rack's dials do (`dragDial`), a pattern column's name is orange, and a
knob under the mouse shows its value for its name. Keys play the machine (drag across them); lamps show the note held, its accent and slide, which the
node reports through its PlayheadProbe while somebody looks. Acc and Sld have no knob: their lamps have the right-click menu.

## Presets from the rack (native only)

A right-click on a unit of the rack (its header, pictures, the free plate, or a folded spine; dials and drawings have right-clicks of their own)
opens the node's song presets (`drawNodePresetMenu`, src/app/song_presets.cpp): click one to recall it (the menu stays open), Add saves the node as
it is now, Overwrite and Remove work on the chosen one. The same list as the preset row of the parameter window and Ctrl+P (20xx), for every node.

## Chord Palette (native only, Ctrl+Alt+C)

A small window over the pattern grid with the song's own list of chords (`src/app/chord_palette.*`; the notes, the list and the pasted row are
`src/edit/chord_ops.*`). Not the chord pool (Alt+C), which revoices the one chord under the caret.
- Copy row: the notes on the caret's row, lowest first, each once. With all lanes side by side, the notes of every lane on that row, so a bass
  note in its own lane comes along; a lane that only ever plays one pitch (a drum) is left out unless the caret is in it.
- A line shows the notes, a dot per note over a line at every C, and the name when the notes are exactly a named chord. Pressing anywhere on the
  line plays it, for as long as the mouse is held, on the lane chosen under "Play in" (`LiveCommand::machine`).
- Paste, or a double-click: one note per note column at the caret, velocities kept; a machine with too few note columns gets more (and as many
  voices) in the same undo step.
- Saved as `song.chords`: a list of texts like `"A#1 F-3 G#3 C-4"`. The web app keeps the field (build 911) but does not show it.

## Chord progression builder (native only, Ctrl+Alt+P)

src/app/chord_fitness.{h,cpp} (logic, tested) and src/app/chord_builder.{h,cpp} (window). Slots on a strip of bars; a slot is set
(typed chord), or open with optional notes it should hold. Suggestions are every root x 20 chord kinds, scored as a weighted sum of
20 features (root motion, shared notes, smooth voices, key fit, hint fit, lead into the next chord, chord kind, repeat, one note moves, dissonant colour; a wildcard slot keeps one clashing chord in the list). Keep / no
nudges the weights (perceptron step against the mean of what was shown); the taste is one per user, in settings `chordTaste`.
Write to lane: one pattern per chord, cut where chords start, reused when identical; one undo step.
Opened on a lane (another lane or bar, or an empty strip), the strip is filled from the notes already there: a slot at every
tick where a note starts (and at the strip's start for notes held into it); notes that make a known chord kind exactly set the slot
(the root that is the bass wins: A C E G over A is Am7), others leave it open with them as the hint; a slot sounding the same notes as
the one before is left out. Read lane does it again. Inversions are not kept: Write to lane voices the chords afresh.
Later: a web port if wanted; per-slot "lock" vs "kept"; bass note / inversions as features; more chord kinds.

## Chord log and habits (native only)

What the chord suggestions learn from the songs themselves. `src/app/chord_log.{h,cpp}` (the log, tested), `Expectation` and `Habits` in
`src/app/chord_fitness.*`, `tools/wax_app/song_chord_log.cpp` (opening, saving), Config > Chord log (switch and folder).
- Each save writes `<song file>.json` in the log folder (default `chord-log` in the preferences folder; can be inside a git checkout, committing
  is left to the user): a line per chord with its notes, name, move, surprise and who made it. It is made afresh from the song, so saving twice
  counts nothing twice. Moves the user made, saved and later took out are listed under `dropped` (kept as a record, not learned from yet).
- A move is the chord before and the chord, without the key: `m7 > +5 7`. By the notes, so Am7 with E in the bass is not a C6.
- Surprise, in bits, is against `Expectation`: ordinary harmony set by hand (root motion, key heard so far, kind, size), frozen, so numbers stay
  comparable. The default taste was tried for this and was no better than chance. A trained model would replace this class.
- Who made it: `hand` counts 1, `picked` (a suggestion kept in the builder) 0.3, `filled` (Fill the open ones, or worked out again) and `found`
  (there when the song was opened: an import, a demo) nothing. "Learn this song" in the builder turns found into hand.
- `habitBonus` raises a suggestion by how much likelier the user makes that move than anyone would expect, up to 1.5; no log, no change to the
  ranking. Versions of a song (cloves, cloves2) count once.
- Strums within a beat are one chord. Read per lane: a chord spread over several lanes, code lanes and generated notes are not read.
- Next: a small trained model over these logs plus an open set of songs; continuing a pattern from the pattern editor.

## Node tooltips (native)

Resting the pointer on a graph tile for 1.5 s shows its type, a small picture of what kind of thing it does (24 kinds: drum hit, synth
saw, pluck, noise, sample, envelope, modulator, filter curve, eq, dynamics curve, chorus, delay taps, reverb tail, space, spectrum,
distortion, voices fan, output meter, level, notes, routing...; by insert-menu group with per-type overrides) and one line from
src/app/node_blurbs.inc (hand-written; falls back to the help page's first sentence). Web has no such tooltip yet.

## genline (web 871, native)

A code machine with tracks: each note column is a track with up to 4 copies (voices) of one GenExpr program; the code reads
`track` and `voice` besides freq/gate/vel/note/trig. 12 group Params shared by every track. Native renders the web reference
bit for bit (tests/songs/genline). Later: per-track parameters (their own pattern columns per track).

## Code window colours, pattern backdrop (native)

The code window colours GenExpr as the web's does (src/app/genexpr_highlight.cpp, word lists generated from the web compiler by
tools/gen-genexpr-words.mjs). The Instrument screen shows, faintly behind the graph, the pattern rows the machine's lanes are
playing (read only). The web Instrument screen has no backdrop yet.

- Instrument screen, Master: behind the graph, the output's spectrum as a waterfall (src/app/master_waterfall.cpp; the output is tapped in Player::fill through src/live/output_tap.h while the picture is shown). Its brightness is the backdrop slider's. Native only for now.

- Instrument files (.waxi), as the web's Export / Import in the patch panel: File > Export instrument... saves the machine the Instrument screen shows with the samples it plays (src/project/instrument_file.cpp); File > Import instrument... adds it to the song with a lane of its own, renaming samples whose names are taken. The import is a few undo steps (the samples, then the machine), not one.
- Code lanes play natively (QuickJS runs webtracker src/live/, embedded by tools/gen-live-js.mjs into src/codelane/live_js.inc: run it again after the web's code lane files change). The code panel beside the pattern grid (src/app/code_panel.cpp) shows the clip under the caret: Enter edits it, Ctrl+Enter applies (an undo step, SetClipCode), Esc goes back. It lights steps at the tick (the web lights them at the fraction of a tick).
- The code window (native only, the web has none yet): the code panel as a floating window over the Song and Instrument screens, from the status bar's "code" button or Ctrl+Alt+L. It shows the clip under the caret when the caret is in a code lane, otherwise the code lane last shown at the playhead while playing.

## Shelved: split panes (native), as Buze's
Sequencer, pattern editor and instrument graph side by side: panes split horizontally or vertically, each with tabs, the focused one outlined.
Agreed shape if taken up (on a branch): 1. panes with tabs, keys routed by the focused pane instead of the screen (about 50 places test
`session->screen`), nothing else changing; 2. splitting and dividers; 3. a key to move focus, the screen keys switching the focused pane's
tab; 4. the layout kept in the config. Our own split tree (the vendored ImGui has no docking). The web app stays as it is. Also mulled: a
WebXR view with the three panels around you (Quest 3 passthrough for the keyboard).

## Library: instruments, chains, samples (planned, 2026-12-13; agree before code)

One library for web and native, so demo songs and user sounds draw on the same bank. No factory sounds: everything in it is
the user's own (samples recorded or made by the user, full licence control).

Where it lives
- `library/` in wax-core: `library.json` plus `library/samples/` (the shipped bank, read only in the apps).
- The user's own library: native in the preferences folder (`%APPDATA%\wax\wax-app\library\`, same layout); web in the
  browser, with Import / Export of `library.json` (and its samples) to move it between the two.
- The web app fetches the shipped bank from the wax-core folder on GitHub; native reads it from beside the program.

Entries (each: name, kind, sub-kind, free tags)
- Instrument: a whole graph, as a .waxi holds it.
- Chain: connected nodes with one way in and one way out (e.g. filter -> delay -> echo); keeps the control wiring inside it
  (lfo, env, range), drops wires that lead outside. Inserting splices it after the selected node.
- Sample: a file in `samples/`, short mono WAV (44.1 or 48 kHz). The library holds its own copies.
- Kinds and sub-kinds are the user's (percussive/kick, pad/glass ...); none are built in, empty ones are not shown.

Songs
- A song keeps its own copy of every instrument and sample it takes from the library: library edits never change a song.

Using it
- Library tab in the browser (beside Patterns / Machines / Samples), grouped by kind.
- Pie menu at the pointer (a key, as Shift+I opens the machine tree): inner ring the kinds, the chosen kind's sub-kinds fan
  out around it, then a short list of entries; a click adds it.
- "Save to library" on an instrument, and on a selection of nodes (as a chain).
- Dice: pick kinds and counts (4 hats, 2 kicks, 3 perc), draw that many at random into the song's samples; roll again to
  swap, lock one to keep it. What was drawn is saved in the song, so it plays the same on reopening. Demo songs use it too.

Getting the backlog in
- A small tool reads a folder of the user's samples, converts each to the bank's format, guesses a kind from the file name
  (and the sound: length, brightness, attack), and writes a draft `library.json` for the user to correct.

Order (each step usable on its own): file format and loading (both apps) -> Library tab -> save to library -> dice ->
pie menu -> backlog tool.

## Cloud songs and samples by URL (planned, 2026-12-18; agree before code)

Songs saved to a private GitHub repo (e.g. zeffii/wax-songs), every save a commit, so every version is kept. Web and native alike, no
server: both talk to GitHub's REST API with a fine-grained token that can only read and write that one repo.

Steps (each its own build; agree each before starting):
1. **Samples by URL (format).** A sample entry has either `data` (embedded, as now) or `url` (+ `sha256`, `rate`, `frames`; the other
   fields unchanged). Relative URLs resolve against the song's location. WAV or FLAC. Web and native readers, an upgrade-free change
   (old songs are all `data`). Parity test: a song with URL samples renders the same as its embedded twin.
2. **Loading and cache.** Samples fetched when a song opens, cached locally by hash (native: the preferences folder; web: Cache Storage).
   Play and exports wait until every sample is loaded (no silent gaps); sample strips and panels show a small loading mark meanwhile.
   A hash mismatch says the sample changed on the server.
3. **Cloud connection.** Config > Cloud: any number of repos, each with a short name, owner/repo, branch and token (stored locally only:
   native settings, web localStorage), e.g. "songs" (private) and "shared" (public). A test button per repo. Fetches of `url` samples inside
   a repo go through its connection (private repos need the token).
4. **Save / open.** File > Save to cloud (pick the repo; a commit per save, message = song name + time), File > Open from cloud (pick
   the repo, list its songs). File > Share: saves a copy (samples embedded, or into that repo's samples/) to the public repo and copies a
   link that opens it in the web app without a token (`?song=` + the raw URL). Samples saved once into a shared `samples/` folder by hash, the song pointing at them; "embed all" for a self-contained file to
   share.
5. **Versions.** File > Cloud versions: the song's commit history (date, message), open any one; it opens as a copy until saved.

Decided: repos are the user's own choice (configurable, several); shared songs go to a public repo.
A conflict (the song changed in the cloud since it was opened, e.g. from the other machine): a Config choice, ask (default) or save as a
copy.

## Song presets per node (planned, 2026-12-19; agree before code)

Song presets (instrument.presets, recalled by Cmd 00) get a scope: the whole instrument (as now, no `node`) or one node
(`"node": "cardinal"`, values of that node only). One id list for both, so `00` + id recalls either; old songs unchanged. Recalling a
node preset changes only that node's parameters and drawings. Called "song presets" to keep them apart from the web's per-type node
presets in the browser (those belong with the library).

- **Preset row in a node's parameter view** (list, save new, overwrite, rename, remove; scoped to that node). Shown by default for the
  big generators: Sources with 20 or more parameters (sampler, fourpole, lone, cardinal, snarl, fmsynth, duette, drumsynth, westcoast,
  itchan, subsynth, piano2, drumsynth2, compass, piano, wavetable at the time of writing). Any other node: off, switched on per node
  (a toggle in the node's menu, saved with the node). Exceptions (a type always shown, or never) are flags in the node table, added
  when asked.
- **Pattern popup** in a Cmd cell (key to be checked against the web key handlers; Ctrl+P proposed): the lane's presets grouped by
  scope (instrument, then each node), Enter writes `00` + id, typing filters, "save current as new" asks instrument or node.
- **Names where the number shows**: the status line on a `00` cell, and the machine help's `00` entry listing the song's presets.
- Decided 2026-12-19: the popup lists the presets of the lane the pattern belongs to; several preset rows are simply several node panels
  in the parameter view's strip, each row labelled "<node> presets" with the node's glyph and colour; pattern column headers stay short
  (Cmd, or Cmd1/Cmd2 with several Cmd columns); the status bar is where a `00` cell is named ("cardinal · 05 dark"). Proposed, not yet
  agreed: a per-instrument number of Cmd columns, so one row can recall a preset per node.

## Builder node: a generator made of building blocks (planned, 2026-12-20; agree before code)

A node (tile "bild") whose sound is a small patch of building-block nodes, edited in a popup (mockup: the "Wax generator builder"
design canvas). Decided: the sound updates live while wiring (no Apply step); no feedback/recursive links (the patch is a DAG,
runs at block size like the instrument graph; a wire that would close a loop is refused).

Steps (each its own build, web first, then native, parity test per step):
1. **Format and engine.** The node holds `patch: { nodes, connections, macros }`; ports note/gate/velocity in, out (mono or stereo).
   Compile flattens the patch into the instrument graph per voice (prefixed ids, e.g. `bild/osc1`), so it reuses every existing
   block and its DSP; macros become the node's own parameters, each driving one or more inner parameters (with range).
   Recompiling on each wiring change rebuilds only that instrument (as graph edits do now).
2. **The popup editor** (done: web 904, native; from here on native leads for bild, the web follows): the block palette (ports, sources, shapes, filters, level/wave, math; only building-block
   types), the patch canvas with the instrument graph's wiring rules, the selected block's knobs, the macro list (right-click a knob:
   make it a macro). Loops refused at the wire.
3. **The outer node**: its macros as knobs, exposable as pattern columns, modulatable, saved by song presets (20xx: the whole patch's
   values); Edit patch opens the popup.

4. **Patch files.** Save / export a patch as its own file (`.bild`, JSON: the patch, its macros, a name). Native keeps them in a folder
   beside the settings (`%APPDATA%/wax/bild/`, the same place on other systems as the settings); the web app in the browser's storage,
   plus Export (download) and Import (a file). The builder node gets a menu listing that folder's patches: picking one loads it into
   the node (its values with it). Decided 2026-12-20.
- Extract drums (File > Extract drums..., or Drums... in the sample browser): every hit of the loops in a folder cut out, named and kept once, in kicks, snares, claps, hats, rides and perc folders of a store (src/drums, src/app/drum_window.cpp; how the naming is fitted: tools/drums/README.md). Native only.
