// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <string>
#include <vector>

// a scroll bar beside a list too long for its box: a bordered track Size
// tall, and a thumb inside it as tall as the share of the list shown, as far
// down as the first line shown. it is only drawn, scrolling is by the
// scroll wheel and LB/RB (CityManagementTab::Scroll)
class ScrollBar {
 public:
  // Name is suffixed with ThreadId, as every element is. Position and Size
  // are in the viewport's 0-1 space
  ScrollBar(const std::string& Name, std::vector<float> Position,
            std::vector<float> Size, int ThreadId);

  void ChangeVisibility(bool Visible) const;
  // its track, which the thumb sits in
  std::vector<std::string> BoundedNames() const { return {TrackName}; }
  // the list's Total lines, Shown of them from the First
  void Show(std::size_t First, std::size_t Shown, std::size_t Total) const;

 private:
  std::string OverlayName;
  std::string TrackName;
  std::string ThumbName;
  std::vector<float> Size;
};
