// The colouring of GenExpr code in the code window, worked out from the text alone so it holds while the code has mistakes in
// it. Port of webtracker src/genexpr/highlight.js (classify): every byte gets a class; names the code declares are coloured by
// what they are (Param, History, Data/Delay) wherever they are used.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wax::app {

enum class GxClass : std::uint8_t { Plain, Comment, Keyword, Control, Function, Constant, InOut, Number, Param, History, Data, Operator, Punctuation };

std::vector<GxClass> classifyGenExpr(const std::string& text);

}  // namespace wax::app
