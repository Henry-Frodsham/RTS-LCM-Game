// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

#include "core/ConfigManager.h"
#include "core/ErrorReporter.h"

// how the UI looks, as config/default/UiStyle.json (and a player's custom
// copy) has it. sizes are in viewport heights, the unit text is sized in, so
// the UI keeps its proportions in a viewport of any shape. colours are a UI
// colour's name ("RED") or hex, "#RRGGBB" or "#RRGGBBAA"
struct UiStyle {
  float TextHeight = 0.025f;
  std::string TextColour = "#FFFFFF";
  std::string ButtonColour = "#404040";
  // what anything that highlights when pointed at or pressed turns
  std::string HoverColour = "#363636";
  std::string PressedColour = "#2C2C2C";
  // a button's outline, which stays this colour however it is highlighted
  std::string BorderColour = "#141414";
  float BorderWidth = 0.002f;
  // clear space between a button's caption and its edges
  float ButtonPaddingX = 0.0075f;
  float ButtonPaddingY = 0.004f;

  // the style Config holds. a value that can't be used is reported, and the
  // one above is kept in its place
  static UiStyle Load(ConfigManager* Config, ErrorReporter* Reporter);

  // the game's style, read the first time it is asked for. it never changes
  // after that, so any thread may read it
  static const UiStyle& Game();
};
