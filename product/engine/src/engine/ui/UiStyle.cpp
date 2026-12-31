// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UiStyle.h"

#include <fmt/core.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "engine/render/RenderColours.h"

namespace {
void Reject(ErrorReporter* Reporter, const std::string& Key,
            const std::string& Why) {
  Reporter->Report(ErrorDetail::CreateError(
      ErrorCode::CONFIG_VALUE_OUT_OF_RANGE,
      fmt::format("UiStyle's {} {}, so the built-in one is used", Key, Why)));
}

void ReadSize(ConfigManager* Config, ErrorReporter* Reporter,
              const std::string& Key, float Lowest, float Highest,
              float* Into) {
  const float Value = Config->GetValueOrDefault<float>(Key);
  // written so a NaN fails it too
  if (Value >= Lowest && Value <= Highest) {
    *Into = Value;
  } else {
    Reject(Reporter, Key,
           fmt::format("must be from {} to {}, not {}", Lowest, Highest,
                       Value));
  }
}

void ReadColour(ConfigManager* Config, ErrorReporter* Reporter,
                const std::string& Key, std::string* Into) {
  const std::string Value = Config->GetValueOrDefault<std::string>(Key);
  if (RenderColours::FlatColour(Value, nullptr)) {
    *Into = Value;
  } else {
    Reject(Reporter, Key,
           fmt::format("\"{}\" is neither a UI colour nor #RRGGBB(AA)", Value));
  }
}

// a list is taken whole or not at all, so it never has a gap in it
void ReadColours(ConfigManager* Config, ErrorReporter* Reporter,
                 const std::string& Key, std::vector<std::string>* Into) {
  const std::vector<std::string> Values =
      Config->GetValueOrDefault<std::vector<std::string>>(Key);
  if (Values.empty()) {
    Reject(Reporter, Key, "must name at least one colour");
    return;
  }
  for (const std::string& Value : Values) {
    if (!RenderColours::FlatColour(Value, nullptr)) {
      Reject(Reporter, Key,
             fmt::format("has \"{}\", which is neither a UI colour nor "
                         "#RRGGBB(AA)",
                         Value));
      return;
    }
  }
  *Into = Values;
}
}  // namespace

UiStyle UiStyle::Load(ConfigManager* Config, ErrorReporter* Reporter) {
  UiStyle Style;
  // text taller than its viewport, or none at all, can't be laid out
  ReadSize(Config, Reporter, "TextHeight", 0.001f, 1.f, &Style.TextHeight);
  ReadSize(Config, Reporter, "ButtonPaddingX", 0.f, 0.5f,
           &Style.ButtonPaddingX);
  ReadSize(Config, Reporter, "ButtonPaddingY", 0.f, 0.5f,
           &Style.ButtonPaddingY);
  ReadSize(Config, Reporter, "BorderWidth", 0.f, 0.5f, &Style.BorderWidth);
  ReadColour(Config, Reporter, "TextColour", &Style.TextColour);
  ReadColour(Config, Reporter, "ButtonColour", &Style.ButtonColour);
  ReadColour(Config, Reporter, "HoverColour", &Style.HoverColour);
  ReadColour(Config, Reporter, "PressedColour", &Style.PressedColour);
  ReadColour(Config, Reporter, "BorderColour", &Style.BorderColour);
  ReadColour(Config, Reporter, "ProgressBackdropColour",
             &Style.ProgressBackdropColour);
  ReadColour(Config, Reporter, "ProgressFillColour",
             &Style.ProgressFillColour);
  ReadColour(Config, Reporter, "TextEntryColour", &Style.TextEntryColour);
  ReadColour(Config, Reporter, "PopupColour", &Style.PopupColour);
  ReadColours(Config, Reporter, "GroupColours", &Style.GroupColours);
  ReadColours(Config, Reporter, "ChartColours", &Style.ChartColours);
  return Style;
}

const std::string& UiStyle::GroupColour(int Depth) const {
  const size_t Last = GroupColours.size() - 1;
  return GroupColours[std::min(static_cast<size_t>(std::max(Depth, 0)), Last)];
}

const std::string& UiStyle::ChartColour(std::size_t Index) const {
  return ChartColours[Index % ChartColours.size()];
}

std::size_t UiStyle::LinesIn(float Height, float Spacing, float Inset) const {
  // the first line's top at Inset, each after it Spacing lower, and the
  // last line's bottom no lower than Inset from the bottom. a little slack
  // so a box sized to its lines exactly still fits its last
  const float Room = Height - 2.f * Inset - TextHeight + 1e-5f;
  if (Room <= 0.f || Spacing <= 0.f) return 1;
  return static_cast<std::size_t>(Room / (Spacing * TextHeight)) + 1;
}

const UiStyle& UiStyle::Game() {
  static ErrorReporter Reporter;
  static ConfigManager Config("UiStyle", &Reporter);
  static const UiStyle Style = Load(&Config, &Reporter);
  return Style;
}
