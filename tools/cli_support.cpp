#include "cli_support.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

#include "load_shedding/limits.hpp"
#include "load_shedding/text.hpp"
#include "load_shedding/history.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// after windows.h
#include <shellapi.h>
#endif

namespace load_shedding::cli {
namespace {

bool is_flag(const std::string& token) {
  return token.size() > 2 && token[0] == '-' && token[1] == '-';
}

/// Flags that stand alone. Every other flag consumes the following token, so
/// `--json plan` and `--store DIR plan` both parse the way they read.
bool is_standalone_flag(std::string_view token) {
  static constexpr std::string_view kStandalone[] = {
      "--json", "--quiet", "--emergency", "--help", "--default-policy", "--default", "--inactive",
      "--latest"};
  for (const std::string_view candidate : kStandalone) {
    if (token == candidate) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool Arguments::has(std::string_view name) const {
  const std::string token = "--" + std::string(name);
  for (const std::string& candidate : raw) {
    if (candidate == token) {
      return true;
    }
  }
  return false;
}

Result<std::string> Arguments::value(std::string_view name) const {
  const std::string token = "--" + std::string(name);
  for (std::size_t index = 0; index < raw.size(); ++index) {
    if (raw[index] == token) {
      if (index + 1 >= raw.size()) {
        return Status::error(StatusCode::InvalidArgument,
                             "option '" + token + "' requires a value");
      }
      if (is_flag(raw[index + 1])) {
        return Status::error(StatusCode::InvalidArgument,
                             "option '" + token + "' requires a value, found '" + raw[index + 1] + "'");
      }
      return raw[index + 1];
    }
  }
  return Status::error(StatusCode::NotFound, "option '" + token + "' was not given");
}

Result<std::int64_t> Arguments::integer_value(std::string_view name) const {
  auto text = value(name);
  if (!text.ok()) {
    return text.status();
  }
  const std::string& digits = text.value();
  if (digits.empty()) {
    return Status::error(StatusCode::InvalidArgument, "option value is empty");
  }
  std::size_t index = 0;
  bool negative = false;
  if (digits[0] == '-') {
    negative = true;
    index = 1;
    if (digits.size() == 1) {
      return Status::error(StatusCode::InvalidArgument, "option value is not an integer");
    }
  }
  std::int64_t magnitude = 0;
  for (; index < digits.size(); ++index) {
    if (digits[index] < '0' || digits[index] > '9') {
      return Status::error(StatusCode::InvalidArgument,
                           "option value '" + digits + "' is not an integer");
    }
    if (magnitude > (std::numeric_limits<std::int64_t>::max() - (digits[index] - '0')) / 10) {
      return Status::error(StatusCode::Overflow, "option value '" + digits + "' is out of range");
    }
    magnitude = magnitude * 10 + (digits[index] - '0');
  }
  return negative ? -magnitude : magnitude;
}

Result<std::uint64_t> Arguments::unsigned_value(std::string_view name) const {
  auto parsed = integer_value(name);
  if (!parsed.ok()) {
    return parsed.status();
  }
  if (parsed.value() < 0) {
    return Status::error(StatusCode::OutOfRange,
                         "option '--" + std::string(name) + "' must not be negative");
  }
  return static_cast<std::uint64_t>(parsed.value());
}

Result<std::string> Arguments::value_or(std::string_view name, std::string fallback) const {
  auto parsed = value(name);
  if (!parsed.ok()) {
    if (parsed.code() == StatusCode::NotFound) {
      return fallback;
    }
    return parsed.status();
  }
  return parsed.value();
}

std::uint64_t Arguments::unsigned_or(std::string_view name, std::uint64_t fallback,
                                     Status* error) const {
  auto parsed = unsigned_value(name);
  if (!parsed.ok()) {
    if (parsed.code() == StatusCode::NotFound) {
      return fallback;
    }
    if (error != nullptr) {
      *error = parsed.status();
    }
    return fallback;
  }
  return parsed.value();
}

Result<Arguments> parse_arguments(int argc, char** argv) {
  Arguments arguments;
  arguments.raw = process_arguments(argc, argv);
  for (std::size_t index = 1; index < arguments.raw.size(); ++index) {
    const std::string& token = arguments.raw[index];
    if (is_flag(token)) {
      if (!is_standalone_flag(token) && index + 1 < arguments.raw.size() &&
          !is_flag(arguments.raw[index + 1])) {
        ++index;
      }
      continue;
    }
    arguments.positional.push_back(token);
  }
  return arguments;
}

namespace {

enum class Form : std::uint8_t { Flag, Text, Counter };

struct Option {
  std::string_view name;
  Form form = Form::Text;
  bool required = false;
  /// Checks the value of a Text option. Null when any text is accepted here.
  Status (*valid)(const std::string& value) = nullptr;
};

template <auto Parse>
Status parses(const std::string& value) {
  return Parse(value).status();
}

Status is_boolean(const std::string& value) {
  if (value == "true" || value == "false") {
    return Status::success();
  }
  return Status::error(StatusCode::InvalidArgument, "it takes true or false");
}

struct Command {
  std::string_view name;
  /// Second word, or empty for a command of one word.
  std::string_view action;
  std::vector<Option> options;
};

std::vector<Option> joined(std::vector<Option> left, const std::vector<Option>& right) {
  left.insert(left.end(), right.begin(), right.end());
  return left;
}

const std::vector<Command>& commands() {
  static const std::vector<Command> table = [] {
    const std::vector<Option> claim = {{"authority-epoch", Form::Counter},
                                       {"incarnation-claim", Form::Counter}};
    const std::vector<Option> generations = joined(claim, {{"policy-generation", Form::Counter},
                                                           {"evidence-generation", Form::Counter},
                                                           {"effect-generation", Form::Counter},
                                                           {"revision", Form::Counter}});
    const Option load_ref = {"ref", Form::Text, true, parses<LoadRef::parse>};
    const Option obligation_ref = {"ref", Form::Text, true, parses<ObligationRef::parse>};
    const std::vector<Option> plan = {{"plan", Form::Counter, true}};
    const std::vector<Option> plan_or_latest = {{"plan", Form::Counter}, {"latest", Form::Flag}};
    const std::vector<Option> pair = {{"left", Form::Counter, true}, {"right", Form::Counter, true}};
    const std::vector<Option> restore =
        joined(generations, {{"request", Form::Counter, true},
                             {"plan", Form::Counter, true},
                             {"headroom", Form::Counter, true},
                             {"plan-generation", Form::Counter}});
    return std::vector<Command>{
        {"init", "", {{"default-policy", Form::Flag}}},
        {"policy", "show", {}},
        {"policy", "install", joined(claim, {{"file"}, {"default", Form::Flag}})},
        {"stages", "", {}},
        {"load", "add",
         joined(claim, {load_ref,
                        {"class", Form::Text, false, parses<load_class_from_string>},
                        {"priority", Form::Text, false, parses<priority_class_from_string>},
                        {"contribution", Form::Counter},
                        {"evidence-state", Form::Text, false, parses<evidence_state_from_string>},
                        {"in-service", Form::Text, false, is_boolean},
                        {"note"}})},
        {"load", "list", {}},
        {"load", "show", {}},
        {"load", "remove", joined(claim, {load_ref})},
        {"protected", "add",
         joined(claim, {obligation_ref,
                        {"load", Form::Text, false, parses<LoadRef::parse>},
                        {"reserved", Form::Counter, true},
                        {"inactive", Form::Flag}})},
        {"protected", "list", {}},
        {"protected", "show", {}},
        {"protected", "remove", joined(claim, {obligation_ref})},
        {"snapshot", "install", joined(claim, {{"file", Form::Text, true}})},
        {"snapshot", "show", {}},
        {"plan", "",
         joined(generations, {{"request", Form::Counter, true},
                              {"deficit", Form::Counter, true},
                              {"emergency", Form::Flag},
                              {"justification"}})},
        {"plan", "show", plan_or_latest},
        {"plan", "list", {}},
        {"plan", "diff", pair},
        {"plan-diff", "", pair},
        {"plan-show", "", plan_or_latest},
        {"plans", "", {}},
        {"explain", "",
         joined(plan, {{"verdict", Form::Text, false, parses<load_verdict_from_string>}})},
        {"recovery-order", "", restore},
        {"recovery", "order", restore},
        {"recovery", "show", {{"request", Form::Counter}, {"latest", Form::Flag}}},
        {"effect", "observe",
         joined(claim, {{"request", Form::Counter, true},
                        {"plan", Form::Counter, true},
                        {"load", Form::Text, true, parses<LoadRef::parse>},
                        {"state", Form::Text, false, parses<effect_state_from_string>},
                        {"source", Form::Text, false, parses<effect_source_from_string>},
                        {"verification", Form::Text, false, parses<effect_verification_from_string>},
                        {"attempt", Form::Counter},
                        {"plan-generation", Form::Counter},
                        {"revision", Form::Counter}})},
        {"effect", "list", {}},
        {"observed", "", {}},
        {"revalidate", "", plan},
        {"verify", "", {}},
        {"history", "",
         {{"limit", Form::Counter},
          {"offset", Form::Counter},
          {"kind", Form::Text, false, parses<audit_kind_from_string>},
          {"plan", Form::Counter}}},
        {"store-audit", "", {}},
        {"authority", "", {}},
        {"version", "", {}}};
  }();
  return table;
}

Status usage_error(const std::string& message) {
  return Status::error(StatusCode::InvalidArgument, message);
}

}  // namespace

Status check_arguments(const Arguments& arguments) {
  const std::vector<std::string>& words = arguments.positional;
  const Command* command = nullptr;
  bool known_name = false;
  for (const Command& candidate : commands()) {
    if (words.empty() || candidate.name != words[0]) {
      continue;
    }
    known_name = true;
    const std::string_view action = words.size() > 1 ? std::string_view(words[1]) : std::string_view();
    if (candidate.action == action) {
      command = &candidate;
      break;
    }
  }
  if (command == nullptr) {
    if (!known_name) {
      return usage_error("unknown command '" + (words.empty() ? std::string() : words[0]) + "'");
    }
    return usage_error(words.size() > 1 ? "'" + words[0] + "' has no action '" + words[1] + "'"
                                        : "'" + words[0] + "' needs an action");
  }
  if (words.size() > (command->action.empty() ? 1u : 2u)) {
    return usage_error("unexpected word '" + words.back() + "'");
  }
  static const std::vector<Option> kCommon = {{"store"},
                                              {"incarnation", Form::Counter},
                                              {"tick", Form::Counter},
                                              {"json", Form::Flag},
                                              {"quiet", Form::Flag}};
  const std::vector<Option> accepted = joined(command->options, kCommon);
  std::vector<std::string_view> given;
  for (std::size_t index = 1; index < arguments.raw.size(); ++index) {
    const std::string& token = arguments.raw[index];
    if (!is_flag(token)) {
      continue;  // a command word, or the value of the option before it
    }
    const std::string_view name = std::string_view(token).substr(2);
    const auto option = std::find_if(accepted.begin(), accepted.end(),
                                     [name](const Option& entry) { return entry.name == name; });
    if (option == accepted.end()) {
      return usage_error("option '" + token + "' does not belong to this command");
    }
    if (std::find(given.begin(), given.end(), option->name) != given.end()) {
      return usage_error("option '" + token + "' is given twice");
    }
    given.push_back(option->name);
    if (option->form == Form::Flag) {
      continue;
    }
    if (option->form == Form::Counter) {
      const auto number = arguments.unsigned_value(name);
      if (!number.ok()) {
        return Status::error(number.code(), token + ": " + number.message());
      }
      continue;
    }
    const auto text = arguments.value(name);
    if (!text.ok()) {
      return text.status();
    }
    if (option->valid != nullptr) {
      const Status valid = option->valid(text.value());
      if (!valid.ok()) {
        return Status::error(valid.code(), token + ": " + valid.message());
      }
    }
  }
  const auto has = [&given](std::string_view name) {
    return std::find(given.begin(), given.end(), name) != given.end();
  };
  for (const Option& option : command->options) {
    if (option.required && !has(option.name)) {
      return usage_error("option '--" + std::string(option.name) + "' is required");
    }
  }
  if (command->name != "version" && !has("store")) {
    return usage_error("--store <directory> is required");
  }
  if (command->name == "policy" && command->action == "install" && has("file") == has("default")) {
    return usage_error("policy install takes either --file or --default");
  }
  if (command->name == "recovery" && command->action == "show" && has("request") == has("latest")) {
    return usage_error("recovery show takes either --request or --latest");
  }
  if ((command->name == "plan-show" || command->action == "show") && command->name != "recovery" &&
      command->name.substr(0, 4) == "plan" && has("plan") == has("latest")) {
    return usage_error("plan show takes either --plan or --latest");
  }
  return Status::success();
}

std::vector<std::string> process_arguments(int argc, char** argv) {
#if defined(_WIN32)
  (void)argc;
  (void)argv;
  std::vector<std::string> words;
  int count = 0;
  wchar_t** const wide = ::CommandLineToArgvW(::GetCommandLineW(), &count);
  for (int index = 0; wide != nullptr && index < count; ++index) {
    const int size =
        ::WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, nullptr, 0, nullptr, nullptr);
    std::string word(size > 0 ? static_cast<std::size_t>(size) : std::size_t{1}, '\0');
    (void)::WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, word.data(), size, nullptr, nullptr);
    word.pop_back();
    words.push_back(std::move(word));
  }
  ::LocalFree(wide);
  return words;
#else
  return std::vector<std::string>(argv, argv + argc);
#endif
}

Result<Session> parse_session(const Arguments& arguments) {
  Session session;
  Status error;
  auto store = arguments.value_or("store", "");
  if (!store.ok()) {
    return store.status();
  }
  session.store = store.value();
  session.incarnation = arguments.unsigned_or("incarnation", 1, &error);
  if (!error.ok()) {
    return error;
  }
  session.tick = arguments.unsigned_or("tick", 0, &error);
  if (!error.ok()) {
    return error;
  }
  session.tick_given = arguments.has("tick");
  session.json_output = arguments.has("json");
  session.quiet = arguments.has("quiet");
  return session;
}

Result<Engine> open_engine(const Session& session, bool for_write) {
  if (session.store.empty()) {
    return Status::error(StatusCode::InvalidArgument, "--store <directory> is required");
  }
  EngineOptions options;
  options.store_directory = session.store;
  options.incarnation = Incarnation::from_value(session.incarnation);
  options.take_authority = for_write;
  options.create_if_missing = for_write;
  if (session.tick_given) {
    options.initial_tick = Tick::from_value(session.tick);
  }
  return Engine::open(options);
}

void emit(const Session& session, const JsonValue& value) {
  if (session.json_output) {
    std::cout << to_canonical_json(value) << "\n";
    return;
  }
  std::cout << to_pretty_json(value);
}

void emit_error(const Session& session, const Status& status) {
  if (session.json_output) {
    JsonValue object = JsonValue::object();
    object.set("ok", JsonValue::boolean(false));
    object.set("error", JsonValue::text(std::string(to_string(status.code()))));
    object.set("message", JsonValue::text(status.message()));
    std::cout << to_canonical_json(object) << "\n";
    return;
  }
  std::cerr << "error: " << status.to_string() << "\n";
}

void emit_line(const Session& session, std::string_view text) {
  if (!session.quiet) {
    std::cout << text << "\n";
  }
}

Result<JsonValue> read_json_file(const std::string& path) {
  if (path == "-") {
    auto content = read_stdin(limits::kMaxJsonBytes);
    if (!content.ok()) {
      return content.status();
    }
    return parse_json(content.value());
  }
  const Status path_valid = validate_text(path, 4096, "input path");
  if (!path_valid.ok()) {
    return path_valid;
  }
  std::ifstream stream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
  if (!stream) {
    return Status::error(StatusCode::NotFound, "could not open '" + path + "'");
  }
  std::string content;
  content.resize(limits::kMaxJsonBytes + 1);
  stream.read(content.data(), static_cast<std::streamsize>(content.size()));
  const std::streamsize read = stream.gcount();
  if (read < 0) {
    return Status::error(StatusCode::IoFailure, "could not read '" + path + "'");
  }
  content.resize(static_cast<std::size_t>(read));
  return parse_json(content);
}

Result<std::string> read_stdin(std::size_t max_bytes) {
  std::ostringstream buffer;
  std::string line;
  std::size_t total = 0;
  while (std::getline(std::cin, line)) {
    total += line.size() + 1;
    if (total > max_bytes) {
      return Status::error(StatusCode::Overlong, "standard input exceeds the accepted bound");
    }
    buffer << line << "\n";
  }
  return buffer.str();
}

std::string format_bytes(std::uint64_t value) { return std::to_string(value) + " B"; }

}  // namespace load_shedding::cli
