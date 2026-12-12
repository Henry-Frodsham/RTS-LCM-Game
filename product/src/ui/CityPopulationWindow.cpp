// Copyright (c) 2026 Henry Frodsham
#include "ui/CityPopulationWindow.h"

#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "sim/CityResources.h"
#include "ui/UiStyle.h"
#include "ui/UiTable.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.55f;
constexpr float kHeight = 0.35f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box: clear of the window's sides, its top below the X, to its bottom.
// its text clear of the box, as on the buildings window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.5f;
// where each column starts across the box, as a share of its width: the
// class's, then each figure's
using Shares = std::array<float, CityPopulationWindow::kColumns>;
constexpr Shares kColumnShares{0.f, 0.28f, 0.46f, 0.64f, 0.82f};
using Columns = std::array<const char*, CityPopulationWindow::kColumns>;
constexpr Columns kHeadings{"CLASS", "HEADS", "LIVING", "INCOME", "SAVINGS"};
constexpr Columns kKeys{"label", "heads", "living", "income", "savings"};
}  // namespace

CityPopulationWindow::CityPopulationWindow(InputDevice* Device,
                                           EventQueue* Inbox, int ThreadId)
    : Window("city_population_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Population", 1),
      CloseButton(
          "city_population_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityPopulationCommand{});
          },
          Inbox, ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      BoxName("city_population_box_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {kBoxWidth, kBoxHeight}, BoxName, Style.GroupColour(0), OverlayName,
      true));
  const std::string Suffix = "_" + std::to_string(ThreadId);
  std::vector<float> Lefts;
  for (const float Share : kColumnShares) Lefts.push_back(kBoxWidth * Share);
  // drawn before the text, so the heading band is behind it
  Rules = DrawTableRules(
      {BoxName, "city_population_rules", Suffix, Lefts, kBoxWidth,
       kBoxHeight, kTextInsetY, Style.TextHeight * kRowSpacing,
       kSocialClassCount + 1});
  for (std::size_t Row = 0; Row <= kSocialClassCount; ++Row) {
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing * Row;
    std::array<std::string, kColumns> Names;
    for (std::size_t Column = 0; Column < kColumns; ++Column) {
      const float Left = Lefts[Column] + kTextInsetX;
      const float Right = Column + 1 < kColumns ? Lefts[Column + 1] : kBoxWidth;
      Names[Column] = "city_population_" + std::to_string(Row) + "_" +
                      kKeys[Column] + Suffix;
      const std::string Text =
          Row == 0 ? kHeadings[Column]
          : Column == 0 ? kSocialClassNames[Row - 1].Label
                        : "";
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          BoxName, Names[Column], Text, "WHITE", {Left, Top},
          {Right - Left - kTextInsetX, Style.TextHeight}));
    }
    Lines.push_back(Names);
  }
  std::vector<std::string> Carried = CloseButton.BoundedNames();
  Carried.push_back(BoxName);
  Window.Carry(std::move(Carried));
  Show(false);
}

void CityPopulationWindow::ShowPopulation(const CityPopulationEvent& People) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    const std::array<std::string, kColumns>& Line = Lines[c + 1];
    SetText(Line[1], std::to_string(People.Heads[c]));
    // a whole stratum is 100
    SetText(Line[2], std::to_string(People.Living[c] * 100 / kWholeShare));
    SetText(Line[3], HundredthsText(People.Income[c]));
    SetText(Line[4], std::to_string(People.Savings[c]));
  }
}

void CityPopulationWindow::SetText(const std::string& Name,
                                   const std::string& Text) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityPopulationWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (const std::string& Rule : Rules) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Rule, Visible));
  }
  for (const auto& Line : Lines) {
    for (const std::string& Name : Line) {
      RS.RenderQueue->Enqueue(
          ChangeOverlayVisibilityEvent(OverlayName, Name, Visible));
    }
  }
  Shown = Visible;
}
