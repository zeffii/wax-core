// What the native app adds to the data it takes from the web app. The machine list and the node help are generated from the web app's
// sources (machine_table.inc, node_help_table.inc: never edited by hand), so anything only native has lives here, in one place, and is
// applied on top. When the web app gets the same thing, the entry here is deleted and the generated data carries it.
#pragma once

#include <string>
#include <vector>

#include "core/node.h"

namespace wax::app {

// The hint of a parameter that the web app does not have (or says differently here); "" when there is none. Checked before the generated hints.
std::string nativeParamHint(const std::string& type, const std::string& param);

// The unit of a parameter and the names of its values, for the node types only native has ("" and none otherwise). Checked before units_table.inc.
std::string nativeParamUnit(const std::string& type, const std::string& param);
const std::vector<std::string>& nativeParamChoices(const std::string& type, const std::string& param);

// Changes a new machine of this kind has in native: nodes put on a wire of its graph. Does nothing for a kind without additions.
void applyNativeMachineAdditions(const std::string& kind, Json& instrument);

// Machines only native has, listed in the machine tree after the generated ones: where (path), the kind, the name and the instrument.
struct NativeMachine { const char* path; const char* kind; const char* name; const char* json; };
const std::vector<NativeMachine>& nativeMachines();

// Node types only native has, for the node menu: the type, its category and its group there.
struct NativeMenuNode { const char* type; const char* category; const char* group; const char* shape; const char* glyph; };   // shape and glyph: its tile, as node_looks_table.inc
const std::vector<NativeMenuNode>& nativeMenuNodes();

}  // namespace wax::app
