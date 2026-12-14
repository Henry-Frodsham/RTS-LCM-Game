// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/ConfigManager.h"
#include "core/ErrorReporter.h"

// the bar along the top of the game's screen (PlayerUI), in viewport heights.
// anything else drawn at the top of the screen sits below it
inline constexpr float kTopBarHeight = 0.04f;
// the city management tab's right edge, and the middle across of the
// space right of it, where the windows it opens are centred, clear of it
inline constexpr float kCityTabRight = 0.23f;
inline constexpr float kWindowsCentreX = (kCityTabRight + 1.f) * 0.5f;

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
  // a progress bar: a backdrop darker than a button, bordered as one, filled
  // from the left in something lighter
  std::string ProgressBackdropColour = "#262626";
  std::string ProgressFillColour = "#8C8C8C";
  // a text entry's box, bordered as a button is. its caret is TextColour
  std::string TextEntryColour = "#262626";
  // a popup page's backdrop, bordered as a button is
  std::string PopupColour = "#1C1C1C";
  // clear space between a button's caption and its edges
  float ButtonPaddingX = 0.0075f;
  float ButtonPaddingY = 0.004f;
  // the clear a grouped bound box keeps round its members, each way, in
  // viewport heights (twice a button's side padding)
  float GroupPad() const { return 2.f * ButtonPaddingX; }
  // a grouped bound box's background by its depth: the first for a group of
  // controls, the next for a group of groups, and so on. deeper than the list
  // goes takes the last
  std::vector<std::string> GroupColours = {"#2E2E2E", "#242424", "#1A1A1A"};
  // a chart's slices, in turn, starting again past the last
  std::vector<std::string> ChartColours = {"#4E79A7", "#F28E2B", "#59A14F",
                                           "#E15759", "#B07AA1", "#EDC948"};

  // the GroupColours entry for a group Depth levels above the controls
  const std::string& GroupColour(int Depth) const;
  // the ChartColours entry for the Index'th slice
  const std::string& ChartColour(std::size_t Index) const;
  // how many lines of text, Spacing text heights apart, fit in a box Height
  // tall with Inset clear above and below them. at least one
  std::size_t LinesIn(float Height, float Spacing, float Inset) const;

  // the style Config holds. a value that can't be used is reported, and the
  // one above is kept in its place
  static UiStyle Load(ConfigManager* Config, ErrorReporter* Reporter);

  // the game's style, read the first time it is asked for. it never changes
  // after that, so any thread may read it
  static const UiStyle& Game();
};
