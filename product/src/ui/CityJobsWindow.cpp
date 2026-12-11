// Copyright (c) 2026 Henry Frodsham
#include "ui/CityJobsWindow.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.5f;
constexpr float kHeight = 0.7f;
constexpr float kLeft = 0.5f - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box: clear of the window's sides, its top below the X, to its bottom.
// its text clear of the box, as on the market window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights, with room for a button on each
constexpr float kRowSpacing = 1.5f;
// where across the box values start, and how wide they are: a job's - sits
// to the left of its value and its + to the right
constexpr float kValueLeft = kBoxWidth * 0.42f;
constexpr float kValueWidth = 0.17f;
constexpr float kButtonGap = 0.006f;

std::string OutOf(int32_t Filled, int32_t Of) {
  return std::to_string(Filled) + " / " + std::to_string(Of);
}
}  // namespace

CityJobsWindow::CityJobsWindow(InputDevice* Device, EventQueue* Inbox,
                               int ThreadId)
    : Window("city_jobs_window", {kLeft, kTop}, {kWidth, kHeight}, ThreadId),
      CloseButton(
          "city_jobs_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityJobsCommand{});
          },
          Inbox, ThreadId),
      Device(Device),
      Inbox(Inbox),
      Thread(ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      BoxName("city_jobs_box_" + std::to_string(ThreadId)) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {kBoxWidth, kHeight - kBoxTop - kBoxInsetX}, BoxName,
      UiStyle::Game().GroupColour(0), OverlayName, true));
  Show(false);
}

CityJobsWindow::Line& CityJobsWindow::LineFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  while (Lines.size() <= Index) {
    const float Top =
        kTextInsetY + Style.TextHeight * kRowSpacing * Lines.size();
    const std::string Base = "city_jobs_" + std::to_string(Lines.size());
    const std::string Suffix = "_" + std::to_string(Thread);
    Line Row{Base + "_label" + Suffix, Base + Suffix};
    RenderSystem& RS = RenderSystem::GetInstance();
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Label, "", "WHITE", {kTextInsetX, Top},
        {kValueLeft - 2.f * kTextInsetX, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Value, "", "WHITE", {kValueLeft, Top},
        {kValueWidth, Style.TextHeight}));
    Lines.push_back(Row);
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

// on the Job'th job line, the line after the total
void CityJobsWindow::AddButtonsFor(std::size_t Job) {
  const UiStyle& Style = UiStyle::Game();
  const float Middle = kTop + kBoxTop + kTextInsetY +
                       Style.TextHeight * kRowSpacing * (Job + 1) +
                       Style.TextHeight * 0.5f;
  const float ValueLeft = kLeft + kBoxInsetX + kValueLeft;
  const auto Press = [Job](int32_t Delta) {
    return [Job, Delta](EventQueue& Queue, float, float) {
      Queue.Enqueue(JobCapPressedCommand{Job, Delta});
    };
  };
  const std::string Name = "city_jobs_cap_" + std::to_string(Job);
  CapButtons Pair;
  Pair.Less = std::make_unique<GenericButton>(
      Name + "_less", "-",
      std::vector<float>{ValueLeft - kButtonGap, Middle}, Device, Press(-1),
      Inbox, Thread, 1.f);
  Pair.More = std::make_unique<GenericButton>(
      Name + "_more", "+",
      std::vector<float>{ValueLeft + kValueWidth + kButtonGap, Middle},
      Device, Press(1), Inbox, Thread, 0.f);
  Buttons.push_back(std::move(Pair));
}

void CityJobsWindow::ShowJobs(const CityJobsEvent& Jobs) {
  // every line's label and value, in order
  std::vector<std::pair<std::string, std::string>> Rows;
  int32_t Filled = 0;
  int32_t Slots = 0;
  for (const JobReport& Job : Jobs.Jobs) {
    Filled += Job.Filled;
    Slots += Job.Slots;
  }
  Rows.push_back({"Jobs", OutOf(Filled, Slots)});
  JobNames.clear();
  for (const JobReport& Job : Jobs.Jobs) {
    // a cap below the job's slots says what the slots are
    std::string Value = OutOf(Job.Filled, Job.Cap);
    if (Job.Cap < Job.Slots) {
      Value += " (max " + std::to_string(Job.Slots) + ")";
    }
    Rows.push_back({Job.Label, Value});
    JobNames.push_back(Job.Name);
  }
  int32_t Idle = 0;
  for (const int32_t Heads : Jobs.Idle) Idle += Heads;
  Rows.push_back({"UNEMPLOYED", std::to_string(Idle)});
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Rows.push_back(
        {kSocialClassNames[c].Label, std::to_string(Jobs.Idle[c])});
  }

  for (std::size_t i = 0; i < Rows.size(); ++i) {
    const Line& Row = LineFor(i);
    SetText(Row.Label, Rows[i].first);
    SetText(Row.Value, Rows[i].second);
  }
  const std::size_t Before = Used;
  Used = Rows.size();
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(Lines[i], Shown && i < Used);
  }
  while (Buttons.size() < JobNames.size()) AddButtonsFor(Buttons.size());
  for (std::size_t j = 0; j < Buttons.size(); ++j) {
    ShowButtons(j, Shown && j < JobNames.size());
  }
}

std::optional<std::string> CityJobsWindow::JobOn(std::size_t Line) const {
  if (Line >= JobNames.size()) return std::nullopt;
  return JobNames[Line];
}

void CityJobsWindow::SetText(const std::string& Name,
                             const std::string& Text) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityJobsWindow::ShowLine(const Line& Row, bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Row.Label, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Row.Value, Visible));
}

void CityJobsWindow::ShowButtons(std::size_t Job, bool Visible) const {
  Buttons[Job].Less->ChangeVisibility(Visible);
  Buttons[Job].More->ChangeVisibility(Visible);
}

void CityJobsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (std::size_t i = 0; i < Used; ++i) {
    ShowLine(Lines[i], Visible);
  }
  for (std::size_t j = 0; j < Buttons.size(); ++j) {
    ShowButtons(j, Visible && j < JobNames.size());
  }
  Shown = Visible;
}
