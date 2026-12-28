// wax-drums LOOPS STORE: takes the drum sounds out of a folder of loops, as Wax's own window does (src/drums/drum_extract.h).
// wax-drums --measure: reads lines "name<tab>file.wav" and prints each hit's place and measurements, for fitting the naming (tools/drums).
#include <cstdio>
#include <iostream>
#include <string>

#include "drums/drum_extract.h"
#include "drums/drum_features.h"

using namespace wax;
using namespace wax::drums;

static void measure() {
  std::string line;
  while (std::getline(std::cin, line)) {
    const std::string name = line.substr(0, line.find('\t')), file = line.substr(line.find('\t') + 1);
    try {
      const StereoAudio audio = readWavFile(std::filesystem::path(file));
      for (const Hit& hit : cutHits(audio)) {
        std::printf("%s\t%s\t%d\t%d\t%d\t%g", name.c_str(), file.c_str(), hit.from, hit.to, hit.cutShort ? 1 : 0, hit.level);
        for (const float f : measureHit(toMono(hit.audio), audio.sampleRate)) std::printf("\t%.5f", f);
        std::puts("");
      }
    } catch (const std::exception& e) { std::fprintf(stderr, "%s: %s\n", file.c_str(), e.what()); }
  }
}

int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--measure") { measure(); return 0; }
  if (argc != 3) { std::fprintf(stderr, "wax-drums LOOPS STORE\n"); return 2; }
  const ExtractResult r = extractDrums(argv[1], argv[2]);
  for (const std::string& p : r.problems) std::fprintf(stderr, "%s\n", p.c_str());
  std::printf("%d files, %d hits, %d repeats, %d there already\n", r.filesRead, r.hits, r.repeats, r.alreadyThere);
  for (int k = 0; k < kKinds; k++) std::printf("%-7s %d\n", kindFolder(static_cast<Kind>(k)), r.written[static_cast<std::size_t>(k)]);
  return r.filesRead ? 0 : 1;
}
