// GenExpr colouring: tokens first (comments, words, numbers, operators, punctuation), then each word looked up.
#include "app/genexpr_highlight.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>

namespace wax::app {
namespace {

#include "app/genexpr_words.inc"

template <std::size_t N> std::set<std::string_view> setOf(const char* const (&words)[N]) { return {std::begin(words), std::end(words)}; }

enum class Tok { Comment, Word, Number, Operator, Punctuation };
struct Token { std::size_t at, length; Tok kind; };

bool wordStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool wordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

std::vector<Token> tokensOf(const std::string& s) {
  std::vector<Token> out;
  std::size_t i = 0;
  while (i < s.size()) {
    const char c = s[i];
    const char next = i + 1 < s.size() ? s[i + 1] : '\0';
    const std::size_t from = i;
    if (c == '/' && next == '/') {
      while (i < s.size() && s[i] != '\n') i++;
      out.push_back({from, i - from, Tok::Comment});
    } else if (c == '/' && next == '*') {
      const std::size_t close = s.find("*/", i + 2);
      i = close == std::string::npos ? s.size() : close + 2;
      out.push_back({from, i - from, Tok::Comment});
    } else if (wordStart(c)) {
      while (i < s.size() && wordChar(s[i])) i++;
      out.push_back({from, i - from, Tok::Word});
    } else if (digit(c) || (c == '.' && digit(next))) {
      while (i < s.size() && (digit(s[i]) || s[i] == '.')) i++;
      if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::size_t j = i + 1;
        if (j < s.size() && (s[j] == '+' || s[j] == '-')) j++;
        if (j < s.size() && digit(s[j])) { i = j; while (i < s.size() && digit(s[i])) i++; }
      }
      out.push_back({from, i - from, Tok::Number});
    } else if (std::string_view("*=!<>&|").find(c) != std::string_view::npos && i + 1 < s.size() &&
               (std::string_view(s).substr(i, 2) == "**" || std::string_view(s).substr(i, 2) == "==" || std::string_view(s).substr(i, 2) == "!=" ||
                std::string_view(s).substr(i, 2) == "<=" || std::string_view(s).substr(i, 2) == ">=" || std::string_view(s).substr(i, 2) == "&&" ||
                std::string_view(s).substr(i, 2) == "||")) {
      i += 2;
      out.push_back({from, 2, Tok::Operator});
    } else if (std::string_view("-+*/%<>=!?:").find(c) != std::string_view::npos) {
      i++;
      out.push_back({from, 1, Tok::Operator});
    } else if (std::string_view(";,(){}.").find(c) != std::string_view::npos) {
      i++;
      out.push_back({from, 1, Tok::Punctuation});
    } else {
      i++;   // spaces and anything else stay plain
    }
  }
  return out;
}

}  // namespace

std::vector<GxClass> classifyGenExpr(const std::string& text) {
  static const std::set<std::string_view> declarations = setOf(kGxDeclarations), control = setOf(kGxControl), functions = setOf(kGxFunctions),
                                          constants = setOf(kGxConstants), inOut = setOf(kGxInputsOutputs);
  std::vector<GxClass> out(text.size(), GxClass::Plain);
  const std::vector<Token> toks = tokensOf(text);
  const auto word = [&](std::size_t k) { return std::string_view(text).substr(toks[k].at, toks[k].length); };
  std::map<std::string_view, GxClass> declared;   // a declaration names the next word
  for (std::size_t k = 0; k + 1 < toks.size(); k++) {
    if (toks[k].kind != Tok::Word || toks[k + 1].kind != Tok::Word || !declarations.count(word(k)) || declarations.count(word(k + 1))) continue;
    const std::string_view kind = word(k);
    declared[word(k + 1)] = kind == "Param" ? GxClass::Param : kind == "History" ? GxClass::History : GxClass::Data;
  }
  for (std::size_t k = 0; k < toks.size(); k++) {
    GxClass c = GxClass::Plain;
    switch (toks[k].kind) {
      case Tok::Comment: c = GxClass::Comment; break;
      case Tok::Number: c = GxClass::Number; break;
      case Tok::Operator: c = GxClass::Operator; break;
      case Tok::Punctuation: c = GxClass::Punctuation; break;
      case Tok::Word: {
        const std::string_view w = word(k);
        const bool called = k + 1 < toks.size() && word(k + 1) == "(";
        if (k > 0 && word(k - 1) == ".") c = GxClass::Function;   // name.read(...)
        else if (declarations.count(w)) c = GxClass::Keyword;
        else if (control.count(w)) c = GxClass::Control;
        else if (inOut.count(w)) c = GxClass::InOut;
        else if (const auto it = declared.find(w); it != declared.end()) c = it->second;
        else if (constants.count(w)) c = GxClass::Constant;
        else if (functions.count(w) && called) c = GxClass::Function;
        break;
      }
    }
    std::fill(out.begin() + static_cast<std::ptrdiff_t>(toks[k].at), out.begin() + static_cast<std::ptrdiff_t>(toks[k].at + toks[k].length), c);
  }
  return out;
}

}  // namespace wax::app
