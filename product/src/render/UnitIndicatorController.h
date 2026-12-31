// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>  // NOLINT(build/include_order)
#include <utility>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "engine/core/ErrorReporter.h"
#include "engine/render/ViewPortController.h"
#include "render/GlobeInterface.h"
#include "render/RenderEvent.h"
#include "sim/UnitBanners.h"

class OverlayController;

// owned by WorldScene exclusively
//
// draws unit health bars in screen space rather than in the world. the bars
// used to be pairs of billboards parented to each unit, which had three
// problems a fraction more tuning was never going to fix:
//
//   - a billboard scales with camera distance, so on an orbit camera a bar
//     was a sub-pixel smear zoomed out and a banner zoomed in
//   - the fill was a centre-anchored BBT_POINT billboard resized by width, so
//     the bar drained inwards from both ends towards the middle instead of
//     emptying right to left
//   - every unit carried render handles for a thing that is on screen a
//     fraction of the time
//
// so a bar is a pair of overlay panels now, held in a fixed pool per viewport
// and pinned each frame to the projected position of whichever unit it has
// been lent to. the pool is the reason this is worth doing at all: bars only
// appear for units that are in combat or selected, so a handful of slots
// covers what is ever on screen, and OverlayController's rule that overlay
// elements are made once and thereafter only moved and hidden still holds.
//
// the bars are panels in OverlayController's model, laid out here every
// frame. they are given no OverlayInfo and sit on overlays the hit tests
// never visit, so a health bar is never something a click can land on.
//
// units' banners are pooled the same way, on the same overlay. they are not
// pressed through the overlay either: a click on one is found by the
// simulation, from the same layout (UnitBanners.h)
class UnitIndicatorController {
 public:
  UnitIndicatorController(OverlayController* Overlays, GlobeInterface* Globe);

  // replaces the set of units that should be showing a bar. called from the
  // render queue with a snapshot built by WorldManager::RefreshUnitIndicators
  void SyncIndicators(SyncUnitIndicatorsEvent Event);
  // replaces the banners to lay out, pinned to where their units are drawn
  void SyncBanners(std::vector<UnitBanner> Banners);
  // hands them back, to be pinned again and synced: until then there are none
  std::vector<UnitBanner> TakeBanners() {
    return std::exchange(BannerSnapshot, {});
  }

  // projects the current snapshot into every viewport and moves the pools to
  // match. runs every frame, because the bars have to track the camera even
  // on the frames where nothing about the units themselves changed
  void Update(const std::vector<ViewPortController*>& ViewPorts);

 private:
  // one lent-out bar: a dark track with a coloured fill sharing its left
  // edge, which is all it takes for the fill to drain the right way round
  struct BarSlot {
    std::string Track;
    std::string Fill;
    // the fill's material is swapped by health band rather than every frame,
    // so the band last applied is remembered
    int AppliedBand;
    bool Visible;
  };

  // one lent-out banner: a plate in its owner's colour with its caption on
  // it. what was last applied is remembered, so a still banner costs a move
  struct BannerSlot {
    std::string Plate;
    std::string Caption;
    std::string AppliedMaterial;
    std::string AppliedCaption;
    std::string AppliedTextColour;
    float AppliedCharHeight;
    float AppliedOpacity = 1.f;
    bool Visible;
  };

  // every slot belonging to one viewport, on an overlay of its own that is
  // drawn over that viewport and no other (see OverlayModel)
  struct ViewPortPool {
    std::string IndicatorOverlay;
    std::vector<BarSlot> Slots;
    // drawn in order, so a later slot covers an earlier one
    std::vector<BannerSlot> Banners;
    int InstanceNumber;
    // what the banners were last laid out for. while it stands they are right
    // where they are
    bool BannersPlaced = false;
    CameraSnapshot PlacedCamera;
    int PlacedViewer = 0;
  };

  ViewPortPool* EnsurePoolFor(ViewPortController* ViewPort);
  void BuildSlot(ViewPortPool* Pool, int SlotIndex);
  void BuildBannerSlot(ViewPortPool* Pool, int SlotIndex);

  void UpdateBars(ViewPortController* ViewPort, ViewPortPool* Pool);
  void UpdateBanners(ViewPortController* ViewPort, ViewPortPool* Pool);
  void PlaceBanner(BannerSlot* Slot, const PlacedBanner& Placed,
                   const UnitBanner& Banner, int Viewer);
  void HideBanner(BannerSlot* Slot);

  void PlaceSlot(BarSlot* Slot, float CentreX, float TopY, float Ratio);
  void HideSlot(BarSlot* Slot);

  // green above two thirds, amber above a third, red below - returned as an
  // index into kFillMaterials
  static int BandForRatio(float Ratio);

  OverlayController* Overlays;
  GlobeInterface* GlobeInt;
  ErrorReporter IndicatorErrorReporter;

  std::unordered_map<ViewPortController*, ViewPortPool> Pools;

  std::vector<UnitIndicatorEntry> Snapshot;
  std::vector<UnitBanner> BannerSnapshot;

  // scratch, kept between frames so a frame with bars on screen doesn't have
  // to allocate. squared camera distance paired with the entry it belongs to,
  // so an overrun pool can be trimmed to the nearest units
  std::vector<std::pair<float, const UnitIndicatorEntry*>> Candidates;
};
