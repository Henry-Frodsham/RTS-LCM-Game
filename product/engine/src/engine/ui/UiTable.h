// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// hundredths written no more exactly than they are: 150 is "1.5", 105 is
// "1.05", 100 is "1" and -40 is "-0.4"
std::string HundredthsText(int64_t Hundredths);

// the colour a figure is written in by its sign (OverlayEditTextEvent's
// NewTextColour): green above none, red below, and the style's for none
const char* SignColour(int64_t Value);

// a table's rules, drawn inside a panel: a band behind its heading line, a
// rule down the start of each column after the first and one under each
// line. positions are from the panel's top left, in the viewport's 0-1 space
struct TableRules {
  // the panel, and the names drawn: Name, what each is, then Suffix, as
  // "rules_row_0_7"
  std::string Panel;
  std::string Name;
  std::string Suffix;
  // where each column starts across the panel, the first at 0
  std::vector<float> ColumnLefts;
  float Width = 0.f;
  float Height = 0.f;
  // the heading line's top, how far apart lines are, and how many there
  // are, the heading included. rules past the panel's bottom are left out
  float FirstTop = 0.f;
  float RowHeight = 0.f;
  std::size_t Rows = 0;
};

// draws Table's rules, returning the names of what it drew to show and
// hide with the table
std::vector<std::string> DrawTableRules(const TableRules& Table);
