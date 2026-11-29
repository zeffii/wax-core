#include "app/itchan_model.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace wax::app::itmodel {
namespace {

const Json* proxyOf(const Json& data, int slot) {
  if (!data.is_object() || !data.contains("smp") || !data["smp"].is_array()) return nullptr;
  const Json& smp = data["smp"];
  if (slot < 0 || slot >= static_cast<int>(smp.size()) || !smp[static_cast<std::size_t>(slot)].is_object()) return nullptr;
  const Json& entry = smp[static_cast<std::size_t>(slot)];
  return entry.contains("proxy") && entry["proxy"].is_object() ? &entry["proxy"] : nullptr;
}

double numberOf(const Json& object, const char* key, double fallback) {
  return object.is_object() && object.contains(key) && object[key].is_number() ? object[key].get<double>() : fallback;
}
bool flagOf(const Json& object, const char* key, bool fallback) {
  return object.is_object() && object.contains(key) && object[key].is_boolean() ? object[key].get<bool>() : fallback;
}

// The data with a change to a slot's proxy: each key of `patch` is set, or taken away when its value is null.
Json withProxy(const Json& data, int slot, const std::vector<std::pair<std::string, Json>>& patch) {
  Json out = data.is_object() ? data : Json::object();
  Json smp = out.contains("smp") && out["smp"].is_array() ? out["smp"] : Json::array();
  while (static_cast<int>(smp.size()) <= slot) smp.push_back(Json());
  Json entry = smp[static_cast<std::size_t>(slot)].is_object() ? smp[static_cast<std::size_t>(slot)] : Json::object();
  Json proxy = entry.contains("proxy") && entry["proxy"].is_object() ? entry["proxy"] : Json::object();
  for (const auto& [key, value] : patch) { if (value.is_null()) proxy.erase(key); else proxy[key] = value; }
  if (!proxy.empty()) entry["proxy"] = proxy; else entry.erase("proxy");
  smp[static_cast<std::size_t>(slot)] = entry.empty() ? Json() : entry;
  out["smp"] = smp;
  return out;
}

}  // namespace

Range rangeOf(const Json& data, int slot, int length) {
  const Json* proxy = proxyOf(data, slot);
  Range r;
  r.start = proxy ? std::max(0, std::min(length - 1, static_cast<int>(std::floor(numberOf(*proxy, "start", 0))))) : 0;
  r.end = proxy ? std::max(r.start + 1, std::min(length, static_cast<int>(std::floor(numberOf(*proxy, "end", length))))) : length;
  return r;
}

Loops loopsOf(const EditableSample& bank, const Json& data, int slot) {
  const Json* proxy = proxyOf(data, slot);
  const Range range = rangeOf(data, slot, bank.frames());
  const auto pick = [&](const char* own, const char* onKey, const char* startKey, const char* endKey, const char* xfadeKey, const char* pingKey) {
    LoopInfo info;
    const Json* mine = proxy && proxy->contains(own) && (*proxy)[own].is_object() ? &(*proxy)[own] : nullptr;
    if (mine) {
      info.own = true;
      info.on = flagOf(*mine, "on", true);
      info.start = numberOf(*mine, "start", 0); info.end = numberOf(*mine, "end", 0); info.xfade = numberOf(*mine, "xfade", 0);
      info.pingpong = flagOf(*mine, "pingpong", false);
      if (mine->contains("track") && (*mine)["track"].is_object()) {
        info.trackMode = (*mine)["track"].value("mode", std::string());
        info.trackAmount = numberOf((*mine)["track"], "amount", 1);
      }
    } else {
      info.on = flagOf(bank.props, onKey, true);
      info.start = bank.number(startKey, 0); info.end = bank.number(endKey, 0); info.xfade = bank.number(xfadeKey, 0);
      info.pingpong = flagOf(bank.props, pingKey, false);
    }
    info.exists = info.end - info.start >= 2;
    info.inside = info.exists && info.start >= range.start && info.end <= range.end;
    info.active = info.on && info.exists && info.inside;
    info.on = info.on && info.exists;
    return info;
  };
  Loops loops;
  loops.loop = pick("loop", "loopOn", "loopStart", "loopEnd", "loopXfade", "pingpong");
  loops.sus = pick("sus", "susOn", "susStart", "susEnd", "susXfade", "susPingpong");
  return loops;
}

Json moveRangeEdge(const Json& data, int slot, const std::string& edge, double frame, int length) {
  const Range r = rangeOf(data, slot, length);
  const int value = static_cast<int>(std::lround(frame));
  const int start = edge == "start" ? std::max(0, std::min(r.end - 2, value)) : r.start;
  const int end = edge == "end" ? std::min(length, std::max(r.start + 2, value)) : r.end;
  const bool whole = start == 0 && end == length;
  return withProxy(data, slot, {{"start", whole ? Json() : Json(start)}, {"end", whole ? Json() : Json(end)}});
}

Json setLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, const LoopChange& change) {
  const Loops have = loopsOf(bank, data, slot);
  const LoopInfo& h = which == "loop" ? have.loop : have.sus;
  const Range r = rangeOf(data, slot, bank.frames());
  bool on = h.on, pingpong = h.pingpong;
  double start = h.inside ? h.start : r.start, end = h.inside ? h.end : r.end, xfade = h.xfade;
  std::string mode = h.trackMode;
  double amount = h.trackAmount;
  if (change.on) on = *change.on;
  if (change.pingpong) pingpong = *change.pingpong;
  if (change.start) start = *change.start;
  if (change.end) end = *change.end;
  if (change.xfade) xfade = *change.xfade;
  if (change.setTrack) { mode = change.trackMode; amount = change.trackAmount; }
  start = std::max<double>(r.start, std::min<double>(r.end - 2, std::round(start)));
  end = std::max(start + 2, std::min<double>(r.end, std::round(end)));
  xfade = std::max(0.0, std::min({std::round(xfade), start - r.start, end - start}));
  Json loop = {{"on", on}, {"start", static_cast<long long>(start)}, {"end", static_cast<long long>(end)}, {"pingpong", pingpong}, {"xfade", static_cast<long long>(xfade)}};
  if (!mode.empty()) loop["track"] = {{"mode", mode}, {"amount", amount}};
  return withProxy(data, slot, {{which, loop}});
}

Json moveLoop(const Json& data, int slot, const std::string& which, const EditableSample& bank, double start) {
  const Loops have = loopsOf(bank, data, slot);
  const LoopInfo& h = which == "loop" ? have.loop : have.sus;
  const Range r = rangeOf(data, slot, bank.frames());
  const double size = h.end - h.start;
  const double first = std::max<double>(r.start, std::min<double>(r.end - size, std::round(start)));
  LoopChange change;
  change.start = first; change.end = first + size; change.on = true;
  return setLoop(data, slot, which, bank, change);
}

Json clearProxy(const Json& data, int slot) {
  return withProxy(data, slot, {{"start", Json()}, {"end", Json()}, {"loop", Json()}, {"sus", Json()}});
}

}  // namespace wax::app::itmodel
