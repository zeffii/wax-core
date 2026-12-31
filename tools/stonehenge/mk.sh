#!/bin/sh
# Makes src/nodes/stonehenge_data.inc (about fifteen minutes on two cores). Needs gcc, Python with numpy, scipy and matplotlib.
set -e
here=$(cd "$(dirname "$0")" && pwd); out=${1:-$here/../../src/nodes/stonehenge_data.inc}
case $out in /*) ;; *) out=$PWD/$out ;; esac
work=$(mktemp -d); cd "$work"
gcc -O3 -march=native -ffast-math -fopenmp "$here/waves.c" -o waves -lm
gcc -O3 -march=native -ffast-math -fopenmp "$here/rays.c" -o rays -lm
python3 "$here/plan.py"
source_at() {   # name, metres to the side (right positive), noise seed
  mkdir "$1"; cp plan.txt "$1"
  (cd "$1" && ../waves 0.012 0.9 "$2" && ../rays 3000000 "$2" && python3 "$here/response.py" "$2" "$3")
}
source_at centre 0 56
source_at left -1.15 57
source_at right 1.15 58
python3 "$here/pack.py" "$out" centre/response.npy left/response.npy right/response.npy
echo "working files (and a WAV of each) are in $work"
