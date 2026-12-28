# Fitting the naming of drum hits

`src/drums/drum_kind.cpp` names a hit from the 44 measurements of `drum_features.cpp` with a small network whose numbers are in
`src/drums/drum_kind_table.inc`. Only needed again when the measurements or the cutting (`drum_hits.cpp`) change.

It is fitted on practice loops: patterns played with labelled one-shots, with overlaps, ringing tails, rooms, drive and noise, so that what
plays where is known. The loops are cut and measured by `wax-drums --measure`, the code Wax itself runs. No sound is kept in this repository.

In an empty folder (Python with numpy and scikit-learn, ffmpeg):

    git clone --depth 1 https://github.com/geikha/tidal-drum-machines tdm
    git clone --depth 1 https://github.com/tidalcycles/Dirt-Samples dirt
    git clone --depth 1 https://github.com/sfzinstruments/virtuosity_drums k_virt
    git clone --depth 1 https://github.com/freepats/muldjordkit k_muld
    git clone --depth 1 https://github.com/sfzinstruments/karoryfer.big-rusty-drums k_rusty
    git clone --depth 1 https://github.com/sfzinstruments/karoryfer.swirly-drums k_swirly
    git clone --depth 1 https://github.com/pumodi/open-samples k_pumodi
    python3 sort_kits.py
    export WAX_DRUMS=.../build/wax-drums
    for i in 1 2; do python3 make_loops.py $i 8500 train; done; python3 make_loops.py 1 1500 test; python3 make_loops.py 1 1000 atest
    python3 fit.py                # on machines and kits it never heard: P = how often a name is right, R = how many of that kind get it
    for i in 1 2; do python3 make_loops.py $i 7500 all; done
    python3 final.py              # writes drum_kind_table.inc: copy it to src/drums

Held back (Dec 2026), hits with nothing on top, named only when at least 0.55 sure. P, drum machines / recorded kits: kick 82/71, snare 96/93,
clap 90/-, hat 83/87, ride 63/83. A hit with two sounds in it is perc, except a kick with a quieter hat, ride or percussion on it, and a snare
or clap with a quieter hat or ride.
