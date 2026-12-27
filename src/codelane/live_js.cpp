#include "codelane/live_js.h"

#include <chrono>
#include <cstring>
#include <mutex>
#include <sstream>
#include <stdexcept>

extern "C" {
#include "quickjs.h"
}

namespace wax::codelane {
namespace {

#include "codelane/live_js.inc"

std::string moduleText(const char* name) {
  for (const auto& m : kLiveModules) {
    if (std::strcmp(m.name, name) != 0) continue;
    std::string text;
    for (const char* const* piece = m.text; *piece; piece++) text += *piece;
    return text;
  }
  return {};
}

// "./x.js" or "../seq/y.js" from the module `base` ("live/compile.js") to a name in kLiveModules ("seq/y.js").
char* normalize(JSContext* ctx, const char* base, const char* name, void*) {
  std::string dir = base;
  const auto slash = dir.rfind('/');
  dir = slash == std::string::npos ? std::string() : dir.substr(0, slash);
  std::string rest = name;
  if (rest.rfind("./", 0) != 0 && rest.rfind("../", 0) != 0) return js_strdup(ctx, name);
  for (;;) {
    if (rest.rfind("./", 0) == 0) rest = rest.substr(2);
    else if (rest.rfind("../", 0) == 0) { rest = rest.substr(3); const auto up = dir.rfind('/'); dir = up == std::string::npos ? std::string() : dir.substr(0, up); }
    else break;
  }
  const std::string full = dir.empty() ? rest : dir + "/" + rest;
  return js_strdup(ctx, full.c_str());
}

JSModuleDef* load(JSContext* ctx, const char* name, void*) {
  const std::string text = moduleText(name);
  if (text.empty()) { JS_ThrowReferenceError(ctx, "no module named %s", name); return nullptr; }
  JSValue compiled = JS_Eval(ctx, text.c_str(), text.size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(compiled)) return nullptr;
  auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
  JS_FreeValue(ctx, compiled);
  return module;
}

// The one engine: made on first use, kept until the program ends. Code that runs too long is stopped (a loop that never ends
// in a clip must not hang the program).
struct Engine {
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  std::chrono::steady_clock::time_point deadline;
  std::string broken;   // why the engine could not be made ready, if it couldn't

  Engine() {
    rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, 256u << 20);
    JS_SetMaxStackSize(rt, 512u << 10);
    JS_SetInterruptHandler(rt, [](JSRuntime*, void* self) { return std::chrono::steady_clock::now() > static_cast<Engine*>(self)->deadline ? 1 : 0; }, this);
    ctx = JS_NewContext(rt);
    JS_SetModuleLoaderFunc(rt, normalize, load, nullptr);
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    const std::string glue = moduleText("native.js");
    JSValue result = JS_Eval(ctx, glue.c_str(), glue.size(), "native.js", JS_EVAL_TYPE_MODULE);
    for (JSContext* job = nullptr; JS_ExecutePendingJob(rt, &job) > 0;) {}
    if (JS_IsException(result)) broken = takeError();
    else if (JS_PromiseState(ctx, result) == JS_PROMISE_REJECTED) { JSValue why = JS_PromiseResult(ctx, result); broken = text(why); JS_FreeValue(ctx, why); }
    JS_FreeValue(ctx, result);
  }
  ~Engine() { JS_FreeContext(ctx); JS_FreeRuntime(rt); }

  std::string text(JSValueConst value) {
    const char* s = JS_ToCString(ctx, value);
    std::string out = s ? s : "";
    JS_FreeCString(ctx, s);
    return out;
  }
  std::string takeError() {
    JSValue e = JS_GetException(ctx);
    std::string out = text(e);
    JS_FreeValue(ctx, e);
    return out;
  }
  // Calls the global function `name` with text arguments; its text result, or throws with the error.
  std::string call(const char* name, const std::string& a, const std::string& b, double seconds = 3) {
    if (!broken.empty()) throw std::runtime_error("the code lane engine could not start: " + broken);
    deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long>(seconds * 1000));
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue fn = JS_GetPropertyStr(ctx, global, name);
    JSValue args[2] = {JS_NewStringLen(ctx, a.data(), a.size()), JS_NewStringLen(ctx, b.data(), b.size())};
    JSValue result = JS_Call(ctx, fn, global, 2, args);
    JS_FreeValue(ctx, args[0]); JS_FreeValue(ctx, args[1]); JS_FreeValue(ctx, fn); JS_FreeValue(ctx, global);
    if (JS_IsException(result)) throw std::runtime_error(takeError());
    std::string out = text(result);
    JS_FreeValue(ctx, result);
    return out;
  }
};

std::mutex& lock() { static std::mutex m; return m; }
Engine& engine() { static Engine e; return e; }

// What both calls need to know of the project: the machines (their nodes, which are code machines) and every parameter.
Json options(const Project& project, const ParamRegistry& registry) {
  Json instruments = Json::object();
  for (const Instrument& inst : project.instruments) {
    Json nodes = Json::array();
    for (const GraphNode& node : inst.graph.nodes) nodes.push_back({{"id", node.id}});
    instruments[inst.id] = {{"live", isCodeMachine(inst)}, {"graph", {{"nodes", std::move(nodes)}}}};
  }
  Json slots = Json::array(), meta = Json::array();
  for (std::size_t s = 0; s < registry.size(); s++) {
    const ParamMeta& m = registry.meta(static_cast<int>(s));
    slots.push_back({m.address, s});
    meta.push_back({s, m.min, m.max});
  }
  return {{"songLength", project.song.length}, {"barTicks", barTicks(project)}, {"instruments", std::move(instruments)},
          {"slots", std::move(slots)}, {"meta", std::move(meta)}, {"epoch", registry.size()}};
}

}  // namespace

bool isCodeMachine(const Instrument& instrument) { return instrument.raw.is_object() && instrument.raw.value("live", false); }

int barTicks(const Project& project) { return std::max(1, project.song.beatsPerBar) * std::max(1, project.song.ticksPerBeat); }

std::shared_ptr<const Events> laneEvents(const Project& project, const Lane& lane, const ParamRegistry& registry) {
  Json clips = Json::object();
  for (const Pattern& p : lane.patterns) clips[p.id] = {{"code", p.code.value_or("")}, {"rows", {{"length", p.rows.size()}}}};
  Json placements = Json::array();
  for (const Placement& p : lane.placements) placements.push_back({{"puid", p.pattern}, {"start", p.start}, {"length", p.length}});
  const Json laneJson = {{"id", lane.id}, {"placements", std::move(placements)}, {"patterns", std::move(clips)}};
  auto out = std::make_shared<Events>();
  std::string text;
  {
    std::lock_guard<std::mutex> hold(lock());
    try { text = engine().call("waxLivePayload", laneJson.dump(), options(project, registry).dump()); }
    catch (const std::exception&) { out->start.assign(static_cast<std::size_t>(project.song.length) + 1, 0); return out; }
  }
  const Json p = Json::parse(text);
  out->targets = p.at("targets").get<std::vector<std::string>>();
  out->at = p.at("at").get<std::vector<double>>();
  out->type = p.at("type").get<std::vector<std::uint8_t>>();
  out->target = p.at("target").get<std::vector<std::int16_t>>();
  out->track = p.at("track").get<std::vector<std::int16_t>>();
  out->note = p.at("note").get<std::vector<std::uint8_t>>();
  out->vel = p.at("vel").get<std::vector<float>>();
  out->slot = p.at("slot").get<std::vector<int>>();
  out->value = p.at("value").get<std::vector<double>>();
  out->start = p.at("start").get<std::vector<int>>();
  return out;
}

Json compileClip(const Project& project, const ParamRegistry& registry, const std::string& laneId, const std::string& clipId, const std::string& code, int ticks, double seconds) {
  Json o = options(project, registry);
  o["ticks"] = ticks; o["beatTicks"] = project.song.ticksPerBeat; o["lane"] = laneId; o["clip"] = clipId;
  std::lock_guard<std::mutex> hold(lock());
  try { return Json::parse(engine().call("waxCompileClip", code, o.dump(), seconds)); }
  catch (const std::exception& e) { return {{"steps", Json::array()}, {"tracks", Json::array()}, {"shownTracks", Json::array()}, {"problems", Json::array()}, {"error", {{"message", e.what()}, {"line", nullptr}}}}; }
}

Json patternCode(const Project& project, const ParamRegistry& registry, const Lane& lane, const Pattern& pattern, const std::vector<Column>& columns, const std::vector<int>& chosen) {
  static const char* const kKinds[] = {"note", "vel", "trig", "param", "cmd", "spacer"};   // (by ColumnKind)
  Json list = Json::array(), rows = Json::array();
  for (const Column& c : columns) {
    list.push_back({{"kind", kKinds[static_cast<int>(c.kind)]}, {"machine", c.target.empty() ? lane.instrument : c.target}, {"nc", c.nc}, {"note", c.note}, {"rel", c.rel}, {"root", c.root},
                    {"node", c.node}, {"param", c.param}, {"min", c.min}, {"max", c.max}, {"int", c.isInt}, {"log", c.log}, {"denom", c.denom}});
  }
  for (const std::string& line : pattern.rows) {
    std::istringstream cells(line);
    Json row = Json::array();
    for (std::string cell; cells >> cell;) row.push_back(cell);
    rows.push_back(std::move(row));
  }
  const Json request = {{"rows", std::move(rows)}, {"columns", std::move(list)}, {"chosen", chosen.empty() ? Json() : Json(chosen)}};
  std::lock_guard<std::mutex> hold(lock());
  try { return Json::parse(engine().call("waxPatternCode", request.dump(), options(project, registry).dump())); }
  catch (const std::exception& e) { return {{"code", ""}, {"remarks", Json::array({e.what()})}}; }
}

const std::string& tutorialText() { static const std::string text = moduleText("live/tutorial.md"); return text; }

Json tutorialExample(const std::string& code, int bars) {
  std::lock_guard<std::mutex> hold(lock());
  try { return Json::parse(engine().call("waxExample", code, std::to_string(bars))); } catch (const std::exception&) { return Json::object(); }
}

Json tutorialShow(const std::string& args) {
  std::lock_guard<std::mutex> hold(lock());
  try { return Json::parse(engine().call("waxShow", args, "")); } catch (const std::exception&) { return Json::object(); }
}

std::string starterCode(const Project& project) {
  Json machines = Json::array();
  for (const Instrument& i : project.instruments) if (i.id != "master" && !isCodeMachine(i)) machines.push_back(i.id);
  std::lock_guard<std::mutex> hold(lock());
  try { return engine().call("waxStarterCode", machines.dump(), ""); } catch (const std::exception&) { return "// one cycle is one bar of the song\n"; }
}

const std::vector<std::string>& libraryNames() {
  static const std::vector<std::string> names = [] {
    std::lock_guard<std::mutex> hold(lock());
    try { return Json::parse(engine().call("waxLibraryNames", "", "")).get<std::vector<std::string>>(); } catch (const std::exception&) { return std::vector<std::string>(); }
  }();
  return names;
}

}  // namespace wax::codelane
