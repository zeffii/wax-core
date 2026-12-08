// An instrument file (.waxi): one machine and the samples it plays, to take into another song. The web app's format
// (webtracker src/project/file.js serializeInstrument / parseInstrument):
//   { format: 'webtracker-instrument', version, name, instrument: <its definition, as in a song>, samples: { id: <as in a song> } }
#pragma once

#include <string>

#include "project/project.h"

namespace wax {

inline constexpr const char* kInstrumentExt = ".waxi";

// The file of the instrument `id` of the project, with the samples it uses (not the tap pool's slots).
std::string serializeInstrument(const Project& project, const std::string& id);

struct InstrumentFile {
  std::string name;   // the instrument's id where it came from
  Json definition;
  Json samples;       // id -> sample, as a song keeps them
};
// Throws std::runtime_error with the reason when the text is not an instrument file this version reads.
InstrumentFile parseInstrument(const std::string& text);

}  // namespace wax
