# Builds the engine and the small program that plays the node outside Wax (node.cpp), with the table as it is now.
set -eo pipefail
cd "$(dirname "$0")/../.."
cmake --build build --parallel 2 --target waxcore
g++ -std=c++20 -O2 -Isrc -I"$(dirname "$(dirname "$(find build -path '*include/nlohmann/json.hpp' | head -1)")")" tools/piano3/node.cpp build/libwaxcore.a $(find build -name 'libqjs*.a') -lpthread -ldl -o tools/piano3/node
