#include "codelane/comment_lines.h"

#include <algorithm>
#include <vector>

// The same as webtracker's src/live/comment.js.
namespace wax::codelane {

std::optional<CommentChange> toggleComment(const std::string& code, int from, int to) {
  const std::string mark = "// ";
  const int size = static_cast<int>(code.size()), markLength = static_cast<int>(mark.size());
  from = std::clamp(from, 0, size);
  to = std::clamp(to, from, size);
  const auto charAt = [&](int i) { return code[static_cast<std::size_t>(i)]; };
  int start = from, end = to > from && charAt(to - 1) == '\n' ? to - 1 : to;   // (a selection that ends at the start of a line does not touch that line)
  while (start > 0 && charAt(start - 1) != '\n') start--;
  while (end < size && charAt(end) != '\n') end++;

  struct Line { int at; std::string text; int indent; bool blank; };
  std::vector<Line> lines;
  for (int at = start; at <= end;) {
    int stop = at;
    while (stop < end && charAt(stop) != '\n') stop++;
    Line line{at, code.substr(static_cast<std::size_t>(at), static_cast<std::size_t>(stop - at)), 0, false};
    const std::size_t first = line.text.find_first_not_of(" \t");
    line.blank = first == std::string::npos;
    line.indent = line.blank ? 0 : static_cast<int>(first);
    lines.push_back(line);
    at = stop + 1;
  }
  bool any = false, back = true;
  int column = size;   // the marks stand under each other
  for (const Line& line : lines) {
    if (line.blank) continue;
    any = true;
    back = back && line.text.compare(static_cast<std::size_t>(line.indent), 2, "//") == 0;
    column = std::min(column, line.indent);
  }
  if (!any) return std::nullopt;

  CommentChange change{start, end, "", from, to};
  for (Line& line : lines) {
    if (!line.blank && !back) {
      const int place = line.at + column;
      if (from > place || (from == place && from == to)) change.from += markLength;
      if (to >= place) change.to += markLength;
      line.text.insert(static_cast<std::size_t>(column), mark);
    } else if (!line.blank) {
      const std::size_t indent = static_cast<std::size_t>(line.indent);
      const int length = line.text.size() > indent + 2 && line.text[indent + 2] == ' ' ? 3 : 2, place = line.at + line.indent;
      change.from -= std::clamp(from - place, 0, length);
      change.to -= std::clamp(to - place, 0, length);
      line.text.erase(indent, static_cast<std::size_t>(length));
    }
    change.text += (&line == &lines.front() ? "" : "\n") + line.text;
  }
  return change;
}

}  // namespace wax::codelane
