// Lines of code commented out, or back in, with // (Ctrl+/ in the code panel).
#pragma once
#include <optional>
#include <string>

namespace wax::codelane {

// The change: `text` goes in place of start..end; from and to are the selection after it. (Places are in bytes.)
struct CommentChange {
  int start = 0, end = 0;
  std::string text;
  int from = 0, to = 0;
};

// For the lines the selection from `from` to `to` touches; nothing when these are all blank. They go back in when every one of them is a
// comment, and out otherwise.
std::optional<CommentChange> toggleComment(const std::string& code, int from, int to);

}  // namespace wax::codelane
