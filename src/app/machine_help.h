// The machine help window: what the columns of the cursor's lane hold and what each command of its Cmd column does, with a find box. It
// follows the cursor's lane; Ctrl+Alt+H or the pattern editor's right-click menu opens and closes it. A click on a command writes it into the
// Cmd cell under the cursor. Port of webtracker src/ui/machinehelp.js; the command texts come from src/seq/cmdhelp.js (cmd_help_table.inc).
#pragma once

#include <array>
#include <string>
#include <vector>

#include "project/project.h"
#include "seq/columns.h"

namespace wax::app {

struct MachineHelp {
  bool open = false;
  std::array<char, 64> find{};
};

// Draws the window when open. `lane` and `columns` are the cursor's lane; `focus` the command under the cursor (-1: none). Returns the command
// clicked, -1 when none was; a click on one of the song's presets (the PRESETS list) returns 0 and puts its number in `value`.
int drawMachineHelp(MachineHelp& help, const Project& project, const Lane* lane, const std::vector<Column>& columns, int focus, int* value = nullptr);

}  // namespace wax::app
