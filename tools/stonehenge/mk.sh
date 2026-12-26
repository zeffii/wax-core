#!/bin/sh
# Makes src/nodes/stonehenge_data.inc (about five minutes on two cores). Needs gcc, Python with numpy, scipy and matplotlib.
set -e
here=$(cd "$(dirname "$0")" && pwd); out=${1:-$here/../../src/nodes/stonehenge_data.inc}
case $out in /*) ;; *) out=$PWD/$out ;; esac
work=$(mktemp -d); cd "$work"
gcc -O3 -march=native -ffast-math -fopenmp "$here/waves.c" -o waves -lm
gcc -O3 -march=native -ffast-math -fopenmp "$here/rays.c" -o rays -lm
python3 "$here/plan.py"
./waves 0.012 0.9
./rays 3000000
python3 "$here/response.py" "$out"
echo "working files (and stonehenge_centre.wav) are in $work"
