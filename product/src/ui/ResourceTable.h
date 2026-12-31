// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "engine/ui/UIBackdrop.h"
#include "sim/PlacementSurvey.h"

// a ruled table down the right of the screen of what the ground offers a
// settlement being placed: a heading line, then a line for each good it could
// make on some ground. the lines never move or go, so they can be compared as
// the cursor moves: a good the ground hasn't got is greyed out, and the rest
// are coloured from red on poor ground to green on rich
class ResourceTable {
 public:
  // Name tells it from the player's other tables. its goods are Resources',
  // which every Update must list in the same order (Lists). starts hidden
  ResourceTable(const std::string& Name,
                const std::vector<PlacementResource>& Resources, int ThreadId);

  bool Lists(const std::vector<PlacementResource>& Resources) const;
  void Update(const std::vector<PlacementResource>& Resources);
  void ChangeVisibility(bool Visible);

  // good, levels and richness
  static constexpr std::size_t kColumns = 3;

 private:
  void WriteRow(std::size_t Row) const;

  UIBackdrop Box;
  std::string OverlayName;
  // the rules and headings, then every cell
  std::vector<std::string> Parts;
  std::vector<std::array<std::string, kColumns>> Cells;
  // what each line shows
  std::vector<PlacementResource> Rows;
  bool Shown = false;
};
