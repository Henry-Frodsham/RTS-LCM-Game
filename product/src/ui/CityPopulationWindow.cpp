// Copyright (c) 2026 Henry Frodsham
#include "ui/CityPopulationWindow.h"

#include <cstdlib>
#include <string>

#include "render/RenderSystem.h"
#include "sim/CityResources.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.55f;
constexpr float kHeight = 0.35f;
constexpr float kLeft = 0.5f - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box: clear of the window's sides, its top below the X, to its bottom.
// its text clear of the box, as on the buildings window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.5f;
// each column's width: the class's, then each figure's
constexpr float kFirstWidth = 0.14f;
constexpr float kColumnWidth = 0.09f;
using Columns = std::array<const char*, CityPopulationWindow::kColumns>;
constexpr Columns kHeadings{"CLASS", "HEADS", "LIVING", "INCOME", "SAVINGS"};
constexpr Columns kKeys{"label", "heads", "living", "income", "savings"};

// hundredths as money: 150 is "1.50"
std::string Money(int32_t Hundredths) {
  const std::string Cents = std::to_string(std::abs(Hundredths % 100));
  return (Hundredths < 0 ? "-" : "") +
         std::to_string(std::abs(Hundredths / 100)) + "." +
         (Cents.size() < 2 ? "0" : "") + Cents;
}
}  // namespace

CityPopulationWindow::CityPopulationWindow(InputDevice* Device,
                                           EventQueue* Inbox, int ThreadId)
    : Window("city_population_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId),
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
      {kBoxWidth, kHeight - kBoxTop - kBoxInsetX}, BoxName,
      UiStyle::Game().GroupColour(0), OverlayName, true));
  const std::string Suffix = "_" + std::to_string(ThreadId);
  for (std::size_t Row = 0; Row <= kSocialClassCount; ++Row) {
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing * Row;
    std::array<std::string, kColumns> Names;
    float Left = kTextInsetX;
    for (std::size_t Column = 0; Column < kColumns; ++Column) {
      const float Width = Column == 0 ? kFirstWidth : kColumnWidth;
      Names[Column] = "city_population_" + std::to_string(Row) + "_" +
                      kKeys[Column] + Suffix;
      const std::string Text =
          Row == 0 ? kHeadings[Column]
          : Column == 0 ? kSocialClassNames[Row - 1].Label
                        : "";
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          BoxName, Names[Column], Text, "WHITE", {Left, Top},
          {Width - kTextInsetX, Style.TextHeight}));
      Left += Width;
    }
    Lines.push_back(Names);
  }
  Show(false);
}

void CityPopulationWindow::ShowPopulation(const CityPopulationEvent& People) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    const std::array<std::string, kColumns>& Line = Lines[c + 1];
    SetText(Line[1], std::to_string(People.Heads[c]));
    // a whole stratum is 100
    SetText(Line[2], std::to_string(People.Living[c] * 100 / kWholeShare));
    SetText(Line[3], Money(People.Income[c]));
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
  for (const auto& Line : Lines) {
    for (const std::string& Name : Line) {
      RS.RenderQueue->Enqueue(
          ChangeOverlayVisibilityEvent(OverlayName, Name, Visible));
    }
  }
  Shown = Visible;
}
