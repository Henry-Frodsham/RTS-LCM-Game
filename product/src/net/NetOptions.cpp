// Copyright (c) 2026 Henry Frodsham
#include "net/NetOptions.h"

#include <fmt/format.h>

#include <charconv>
#include <climits>
#include <string>
#include <vector>

#include "engine/core/ErrorReporter.h"

namespace {
// a whole number from Min to Max, or nothing
std::optional<int> Number(const std::string& Text, int Min, int Max) {
  int Value = 0;
  const char* End = Text.data() + Text.size();
  const auto [Stop, Failure] = std::from_chars(Text.data(), End, Value);
  if (Failure != std::errc() || Stop != End || Value < Min || Value > Max) {
    return std::nullopt;
  }
  return Value;
}
}  // namespace

std::optional<NetOptions> ParseNetOptions(
    const std::vector<std::string>& Args) {
  NetOptions Options;
  std::string Problem;
  for (size_t Index = 0; Index < Args.size() && Problem.empty(); ++Index) {
    const std::string& Option = Args[Index];
    const bool HasValue = Index + 1 < Args.size();
    const std::string Value = HasValue ? Args[Index + 1] : "";
    if (Option != "--host" && Option != "--join" && Option != "--port" &&
        Option != "--watch" && Option != "--watch-every" &&
        Option != "--fuzz" && Option != "--fuzz-seconds" &&
        Option != "--drive" && Option != "--max-fps") {
      Problem = fmt::format("{} isn't an option", Option);
    } else if (!HasValue) {
      Problem = fmt::format("{} needs a value", Option);
    } else if (Option == "--watch") {
      Options.WatchPath = Value;
    } else if (Option == "--watch-every") {
      const std::optional<int> Every = Number(Value, 1, 72000);
      if (!Every) Problem = fmt::format("--watch-every {}: 1 to 72000", Value);
      Options.WatchEvery = Every.value_or(kDefaultWatchEvery);
    } else if (Option == "--drive") {
      Options.DrivePath = Value;
    } else if (Option == "--max-fps") {
      const std::optional<int> Fps = Number(Value, 1, 10000);
      if (!Fps) Problem = fmt::format("--max-fps {}: 1 to 10000", Value);
      Options.MaxFps = Fps.value_or(0);
    } else if (Option == "--fuzz") {
      Options.FuzzSeed = Number(Value, 0, INT_MAX);
      if (!Options.FuzzSeed) Problem = fmt::format("{} isn't a seed", Value);
    } else if (Option == "--fuzz-seconds") {
      const std::optional<int> Seconds = Number(Value, 1, 86400);
      if (!Seconds) {
        Problem = fmt::format("--fuzz-seconds {}: 1 to 86400", Value);
      }
      Options.FuzzSeconds = Seconds.value_or(0);
    } else if (Option == "--port") {
      const std::optional<int> Port = Number(Value, 1, 65535);
      if (!Port) Problem = fmt::format("{} isn't a port", Value);
      Options.Port = static_cast<uint16_t>(Port.value_or(0));
    } else if (Options.Mode != NetOptions::Role::Offline) {
      Problem = "only one of --host and --join";
    } else if (Option == "--host") {
      const std::optional<int> Machines = Number(Value, 2, 16);
      if (!Machines) {
        Problem = fmt::format("--host {}: a match is 2 to 16 machines", Value);
      }
      Options.Mode = NetOptions::Role::Host;
      Options.Machines = Machines.value_or(0);
    } else {
      Options.Mode = NetOptions::Role::Join;
      Options.Address = Value;
    }
    ++Index;  // past the value
  }
  if (!Problem.empty()) {
    ErrorReporter().Report(
        ErrorDetail::CreateError(ErrorCode::NET_BAD_OPTIONS, Problem));
    return std::nullopt;
  }
  return Options;
}
