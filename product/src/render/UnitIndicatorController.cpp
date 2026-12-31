// Copyright (c) 2026 Henry Frodsham
#include "render/UnitIndicatorController.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/CameraSnapshot.h"
#include "engine/ui/OverlayController.h"
#include "engine/render/RenderSystem.h"
#include "sim/UnitRenderEvent.h"

namespace {
// bar size in normalised viewport units. these are screen space, so unlike
// the old kHealthBarWidthFraction they are NOT relative to the globe radius -
// that is the entire point of the change. a bar is the same size on screen
// whether the camera is in low orbit or backed all the way off
constexpr float kBarWidth = 0.045f;
constexpr float kBarHeight = 0.009f;
// how thick the dark surround around the fill is, per edge
constexpr float kBarBorder = 0.0018f;
// how far above the unit's projected anchor the bar sits, so it clears the
// model rather than sitting on its head
constexpr float kBarLift = 0.022f;

// how many units can show a bar at once on any one viewport. bars only appear
// for units in combat or selected, so this is generous in practice - and when
// a battle does overrun it, the units nearest the camera keep their bars (see
// Update) rather than an arbitrary handful winning
constexpr int kSlotsPerViewPort = 32;

// fill colour by health band. plain solid colour materials that already ship
// with the project, so a bar changing colour costs a material swap rather
// than a new shader
const char* const kFillMaterials[] = {"GREEN", "ORANGE", "RED"};
const char* const kTrackMaterial = "BLACK";

constexpr float kHealthyThreshold = 0.66f;
constexpr float kWoundedThreshold = 0.33f;

// a banner's plate and the colour of its caption: the viewer's own, the
// viewer's own while selected, and everybody else's
struct BannerLook {
  const char* Plate;
  const char* Text;
};
constexpr BannerLook kOwnBanner{"#D3D3D3", "#1A1A1A"};       // light grey
constexpr BannerLook kSelectedBanner{"#505050", "#FFFFFF"};  // dark grey
constexpr BannerLook kForeignBanner{"#6B1F1F", "#FFFFFF"};
// the caption's height as a share of the plate's, and its box's width
constexpr float kCaptionShare = 0.6f;
constexpr float kCaptionWidthShare = 0.88f;
}  // namespace

UnitIndicatorController::UnitIndicatorController(
    OverlayController* Overlays, GlobeInterface* Globe)
    : Overlays(Overlays), GlobeInt(Globe), IndicatorErrorReporter() {}

void UnitIndicatorController::SyncIndicators(SyncUnitIndicatorsEvent Event) {
  Snapshot = std::move(Event.Entries);
}

void UnitIndicatorController::SyncBanners(std::vector<UnitBanner> Banners) {
  BannerSnapshot = std::move(Banners);
  for (auto& [ViewPort, Pool] : Pools) Pool.BannersPlaced = false;
}

int UnitIndicatorController::BandForRatio(float Ratio) {
  if (Ratio > kHealthyThreshold) {
    return 0;
  }
  if (Ratio > kWoundedThreshold) {
    return 1;
  }
  return 2;
}

UnitIndicatorController::ViewPortPool* UnitIndicatorController::EnsurePoolFor(
    ViewPortController* ViewPort) {
  auto Existing = Pools.find(ViewPort);
  if (Existing != Pools.end()) {
    return &Existing->second;
  }

  // a viewport nobody has claimed yet is the menu viewport - it has no player
  // to draw bars for
  const int InstanceNumber = ViewPort->GetInstanceNumber();
  if (InstanceNumber <= 0) {
    return nullptr;
  }

  const std::string OverlayName =
      "UNIT_INDICATOR_OVERLAY_" + std::to_string(InstanceNumber);

  ViewPortPool Pool{};
  Pool.InstanceNumber = InstanceNumber;
  Pool.IndicatorOverlay = OverlayName;
  // drawn over this viewport only, so one player's bars never show on
  // another's split screen, and under its UI
  Overlays->EnsureOverlay(OverlayName, ViewPort, UiOverlay::kWorldLayer);

  ViewPortPool* Stored =
      &Pools.emplace(ViewPort, std::move(Pool)).first->second;

  Stored->Slots.resize(kSlotsPerViewPort);
  for (int Index = 0; Index < kSlotsPerViewPort; ++Index) {
    BuildSlot(Stored, Index);
  }
  Stored->Banners.resize(kMaxBanners);
  for (int Index = 0; Index < static_cast<int>(kMaxBanners); ++Index) {
    BuildBannerSlot(Stored, Index);
  }

  return Stored;
}

void UnitIndicatorController::BuildBannerSlot(ViewPortPool* Pool,
                                              int SlotIndex) {
  const std::string Suffix = "_" + std::to_string(Pool->InstanceNumber) + "_" +
                             std::to_string(SlotIndex);

  BannerSlot& Slot = Pool->Banners[SlotIndex];
  Slot.AppliedMaterial = kOwnBanner.Plate;
  Slot.AppliedCharHeight = 0.f;
  Slot.Visible = false;

  UiElement Plate;
  Plate.Name = "UNIT_BANNER_PLATE" + Suffix;
  Plate.Overlay = Pool->IndicatorOverlay;
  Plate.Material = kOwnBanner.Plate;
  Plate.Bordered = true;
  Plate.Visible = false;

  // the caption hangs off the plate, centred on it, so it moves with it
  UiElement Caption;
  Caption.Name = "UNIT_BANNER_CAPTION" + Suffix;
  Caption.Kind = UiElementKind::Text;
  Caption.Overlay = Pool->IndicatorOverlay;
  Caption.Parent = Plate.Name;
  Caption.Centred = true;
  Caption.Ellipsis = true;

  if (!Overlays->AddPanel(Plate) || !Overlays->AddCaption(Caption)) {
    IndicatorErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        "a unit banner could not be added to " + Pool->IndicatorOverlay));
  }
  Slot.Plate = Plate.Name;
  Slot.Caption = Caption.Name;
}

void UnitIndicatorController::PlaceBanner(BannerSlot* Slot,
                                          const PlacedBanner& Placed,
                                          const UnitBanner& Banner,
                                          int Viewer) {
  Overlays->PlaceElement(Slot->Plate, Placed.Left, Placed.Top, Placed.Width,
                         Placed.Height);

  const BannerLook& Look = Banner.Owner != Viewer ? kForeignBanner
                           : Banner.SelectedBy == Viewer ? kSelectedBanner
                                                         : kOwnBanner;
  if (Slot->AppliedMaterial != Look.Plate) {
    Overlays->SetMaterial(Slot->Plate, Look.Plate);
    Slot->AppliedMaterial = Look.Plate;
  }

  // the caption's line is centred in a box centred on the plate, a little
  // narrower than it. one too long for the box ends in "..." (Ellipsis)
  const float CharHeight = Placed.Height * kCaptionShare;
  Overlays->PlaceElement(Slot->Caption, Placed.Width * 0.5f,
                         (Placed.Height - CharHeight) * 0.5f,
                         Placed.Width * kCaptionWidthShare, CharHeight);
  if (Banner.Caption != Slot->AppliedCaption ||
      CharHeight != Slot->AppliedCharHeight ||
      Look.Text != Slot->AppliedTextColour) {
    Overlays->SetCaption(Slot->Caption, Banner.Caption, CharHeight, Look.Text);
    Slot->AppliedCaption = Banner.Caption;
    Slot->AppliedCharHeight = CharHeight;
    Slot->AppliedTextColour = Look.Text;
  }

  if (Placed.Opacity != Slot->AppliedOpacity) {
    Overlays->SetOpacity(Slot->Plate, Placed.Opacity);
    Slot->AppliedOpacity = Placed.Opacity;
  }

  if (!Slot->Visible) {
    Overlays->SetVisible(Slot->Plate, true);
    Slot->Visible = true;
  }
}

void UnitIndicatorController::HideBanner(BannerSlot* Slot) {
  if (Slot->Visible) {
    Overlays->SetVisible(Slot->Plate, false);
    Slot->Visible = false;
  }
}

void UnitIndicatorController::BuildSlot(ViewPortPool* Pool, int SlotIndex) {
  const std::string Suffix = "_" + std::to_string(Pool->InstanceNumber) + "_" +
                             std::to_string(SlotIndex);

  BarSlot& Slot = Pool->Slots[SlotIndex];
  Slot.AppliedBand = -1;
  Slot.Visible = false;

  // the fill is a child of the track rather than a sibling, so moving the bar
  // moves the track and the fill travels with it. the same parenting
  // AddBoxToPanel gives a slider's fill, for the same reason
  UiElement Track;
  Track.Name = "UNIT_BAR_TRACK" + Suffix;
  Track.Overlay = Pool->IndicatorOverlay;
  Track.Width = kBarWidth;
  Track.Height = kBarHeight;
  Track.Material = kTrackMaterial;
  Track.Visible = false;

  UiElement Fill;
  Fill.Name = "UNIT_BAR_FILL" + Suffix;
  Fill.Overlay = Pool->IndicatorOverlay;
  Fill.Parent = Track.Name;
  Fill.Left = kBarBorder;
  Fill.Top = kBarBorder;
  Fill.Width = kBarWidth - (kBarBorder * 2.f);
  Fill.Height = kBarHeight - (kBarBorder * 2.f);
  Fill.Material = kFillMaterials[0];

  if (!Overlays->AddPanel(Track) || !Overlays->AddPanel(Fill)) {
    IndicatorErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        "a health bar could not be added to " + Pool->IndicatorOverlay));
  }
  Slot.AppliedBand = 0;
  Slot.Track = Track.Name;
  Slot.Fill = Fill.Name;
}

void UnitIndicatorController::PlaceSlot(BarSlot* Slot, float CentreX,
                                        float TopY, float Ratio) {
  const float Clamped = std::clamp(Ratio, 0.f, 1.f);

  Overlays->PlaceElement(Slot->Track, CentreX - (kBarWidth * 0.5f), TopY,
                         kBarWidth, kBarHeight);

  // the fill is positioned relative to the track it hangs off, so its left
  // edge stays pinned at the border inset and only its width changes. that is
  // what makes it drain right to left instead of shrinking towards its own
  // centre, which is what the centre-anchored billboard got wrong
  const float FillFullWidth = kBarWidth - (kBarBorder * 2.f);
  Overlays->PlaceElement(Slot->Fill, kBarBorder, kBarBorder,
                         FillFullWidth * Clamped,
                         kBarHeight - (kBarBorder * 2.f));

  const int Band = BandForRatio(Clamped);
  if (Band != Slot->AppliedBand) {
    Overlays->SetMaterial(Slot->Fill, kFillMaterials[Band]);
    Slot->AppliedBand = Band;
  }

  if (!Slot->Visible) {
    Overlays->SetVisible(Slot->Track, true);
    Slot->Visible = true;
  }
}

void UnitIndicatorController::HideSlot(BarSlot* Slot) {
  if (Slot->Visible) {
    Overlays->SetVisible(Slot->Track, false);
    Slot->Visible = false;
  }
}

void UnitIndicatorController::Update(
    const std::vector<ViewPortController*>& ViewPorts) {
  for (ViewPortController* ViewPort : ViewPorts) {
    if (!ViewPort) {
      continue;
    }

    ViewPortPool* Pool = EnsurePoolFor(ViewPort);
    if (!Pool) {
      continue;
    }

    UpdateBars(ViewPort, Pool);
    UpdateBanners(ViewPort, Pool);
  }
}

void UnitIndicatorController::UpdateBanners(ViewPortController* ViewPort,
                                            ViewPortPool* Pool) {
  const Vec3 Centre = GlobeInt ? GlobeInt->GetGlobeCentre() : Vec3::Zero();
  const float Radius = GlobeInt ? GlobeInt->GetGlobeRadius() : 0.f;
  const int Viewer = ViewPort->GetViewerPlayerId();
  const CameraSnapshot Camera = ViewPort->TakeCameraSnapshot();
  if (Pool->BannersPlaced && Pool->PlacedViewer == Viewer &&
      Pool->PlacedCamera == Camera) {
    return;
  }
  Pool->BannersPlaced = true;
  Pool->PlacedViewer = Viewer;
  Pool->PlacedCamera = Camera;
  const std::vector<PlacedBanner> Placed =
      LayOutBanners(BannerSnapshot, Camera, Centre, Radius, Viewer);

  // LayOutBanners caps the list at the pool's size
  for (size_t Index = 0; Index < Placed.size(); ++Index) {
    PlaceBanner(&Pool->Banners[Index], Placed[Index],
                BannerSnapshot[Placed[Index].Index], Viewer);
  }
  for (size_t Index = Placed.size(); Index < Pool->Banners.size(); ++Index) {
    HideBanner(&Pool->Banners[Index]);
  }
}

void UnitIndicatorController::UpdateBars(ViewPortController* ViewPort,
                                         ViewPortPool* Pool) {
  const Vec3 CameraPos = ViewPort->GetCameraPosition();

  Candidates.clear();
  for (const UnitIndicatorEntry& Entry : Snapshot) {
    // a bar held open by somebody's selection is theirs alone. one held
    // open by damage carries ExclusiveToPlayerID 0 and is shown to
    // everybody, because who is hurt and how badly is not private
    if (Entry.ExclusiveToPlayerID != 0 &&
        Entry.ExclusiveToPlayerID != ViewPort->GetViewerPlayerId()) {
      continue;
    }

    // a unit round the back of the planet must not leave a bar hanging over
    // the horizon, where the player can see the bar but not the unit
    const Vec3& Anchor = Entry.WorldAnchor;
    if (GlobeInt && GlobeInt->IsPointBeyondHorizon(CameraPos, Anchor)) {
      continue;
    }

    Candidates.emplace_back((Anchor - CameraPos).SquaredLength(), &Entry);
  }

  // more units in combat at once than there are slots is the only case
  // where this matters, and when it happens the ones the player is looking
  // closely at are the ones worth spending a slot on
  if (Candidates.size() > static_cast<std::size_t>(kSlotsPerViewPort)) {
    std::partial_sort(
        Candidates.begin(), Candidates.begin() + kSlotsPerViewPort,
        Candidates.end(),
        [](const auto& A, const auto& B) { return A.first < B.first; });
    Candidates.resize(kSlotsPerViewPort);
  }

  std::size_t Used = 0;
  for (const auto& Candidate : Candidates) {
    float ScreenX = 0.f;
    float ScreenY = 0.f;
    if (!ViewPort->ProjectToViewport(Candidate.second->WorldAnchor,
                                     &ScreenX, &ScreenY)) {
      // off screen entirely - costs no slot, so a unit fighting just past
      // the edge of the view cannot starve one that is in shot
      continue;
    }

    PlaceSlot(&Pool->Slots[Used], ScreenX, ScreenY - kBarLift,
              Candidate.second->HealthRatio);
    ++Used;
  }

  for (std::size_t Index = Used; Index < Pool->Slots.size(); ++Index) {
    HideSlot(&Pool->Slots[Index]);
  }
}
