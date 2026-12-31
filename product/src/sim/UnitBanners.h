// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <algorithm>  // NOLINT(build/include_order)
#include <limits>     // NOLINT(build/include_order)
#include <string>     // NOLINT(build/include_order)
#include <utility>    // NOLINT(build/include_order)
#include <vector>     // NOLINT(build/include_order)

#include "engine/core/CameraSnapshot.h"
#include "engine/core/SimMath.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/TransformComponent.h"

// a unit's banner: a plate floating over it, the same size on screen at any
// zoom, that a click selects the unit by. the layout is worked out here, from
// plain data, so the render side draws exactly what the simulation tests a
// click against (ECSHelper::SelectAtCursor) - what you see is what you can
// click, on every peer alike.
//
// zoomed out, a banner of a minor tier shrinks and fades away to nothing,
// leaving the important ones (cities) to be read at a glance: those shrink to
// a floor and stay. the tiers are named in resources/entities/blueprints.json,
// never here

// how small a banner that never goes shrinks to by default
inline constexpr float kMinBannerScale = 0.4f;

// how a tier's banners shrink, as the camera's distance from the globe's
// centre in globe radii. one that hides shrinks and fades from ShrinkFrom to
// nothing at HideFrom. one that never hides shrinks from ShrinkFrom to
// MinScale at ShrinkTo and stays there. the default does neither. Size is
// its full size, of a whole banner's, which all of that scales
struct BannerTier {
  float ShrinkFrom = std::numeric_limits<float>::max();
  float HideFrom = std::numeric_limits<float>::max();
  float ShrinkTo = std::numeric_limits<float>::max();
  float MinScale = kMinBannerScale;
  float Size = 1.f;
  bool operator==(const BannerTier&) const = default;
  bool Hides() const { return HideFrom < std::numeric_limits<float>::max(); }
};

// what a blueprint gives an entity's banner
struct BannerSpec {
  BannerTier Tier;
  std::string Caption;
};

// an entity with a banner. Lift is how far above its position the banner's
// anchor stands: the top of its pick cylinder, which is as tall as its mesh
struct BannerComponent {
  BannerSpec Spec;
  float Lift;
  BannerComponent(BannerSpec S, float L) : Spec(std::move(S)), Lift(L) {}
};

// a full size banner's height, as a share of the viewport's height, and its
// width in those heights
inline constexpr float kBannerHeight = 0.03f;
inline constexpr float kBannerWidthInHeights = 2.6f;

// one banner as the world has it this tick
struct UnitBanner {
  entt::entity Entity = entt::null;
  Vec3 Position;
  Vec3 Up;
  float Lift = 0.f;
  BannerTier Tier;
  std::string Caption;
  int Owner = 0;
  // the player who has it selected, 0 for none
  int SelectedBy = 0;
  // the one player it is shown to, 0 for everyone
  int ShownTo = 0;
  float WidthInHeights = kBannerWidthInHeights;
  // points it stands above all of, on the viewport, as well as its anchor. it
  // is kept on the viewport while its anchor is, however high they reach
  std::vector<Vec3> Clears;
};

// one banner placed on a viewport, in the 0-1 space of a cursor position
struct PlacedBanner {
  // into the list LayOutBanners was given
  size_t Index = 0;
  float Left = 0.f;
  float Top = 0.f;
  float Width = 0.f;
  float Height = 0.f;
  // 1 at full size, down to 0 as the banner goes or its tier's MinScale
  float Scale = 1.f;
  // 1 opaque, down to 0 as a banner that goes fades with its size
  float Opacity = 1.f;

  bool Contains(float X, float Y) const {
    return X >= Left && X <= Left + Width && Y >= Top && Y <= Top + Height;
  }
};

// the gap between a unit's top and its banner, which leaves room for the
// health bar (UnitIndicatorController)
inline constexpr float kBannerGap = 0.03f;
// the highest a banner is kept at to stay on the viewport, clear of the bar
// along the top of the game's screen
inline constexpr float kBannerHighest = 0.05f;
// the most banners one viewport shows. past it the nearest are kept
inline constexpr size_t kMaxBanners = 64;

// a banner's size at a camera Distance from the globe's centre, in radii: full
// size up to ShrinkFrom, then shrinking steadily to nothing at HideFrom (gone
// from there on), or to the tier's MinScale at ShrinkTo if it never goes
inline float BannerShrink(const BannerTier& Tier, float Distance) {
  if (Distance >= Tier.HideFrom) {
    return 0.f;
  }
  if (Distance <= Tier.ShrinkFrom) {
    return 1.f;
  }
  if (Tier.Hides()) {
    return 1.f - (Distance - Tier.ShrinkFrom) /
                     (Tier.HideFrom - Tier.ShrinkFrom);
  }
  if (Distance >= Tier.ShrinkTo) {
    return Tier.MinScale;
  }
  const float Through =
      (Distance - Tier.ShrinkFrom) / (Tier.ShrinkTo - Tier.ShrinkFrom);
  return 1.f - Through * (1.f - Tier.MinScale);
}

// as BannerShrink, at the tier's Size
inline float BannerScale(const BannerTier& Tier, float Distance) {
  return Tier.Size * BannerShrink(Tier, Distance);
}

// how opaque a banner is: a banner that goes fades as it shrinks, one that
// stays never does
inline float BannerOpacity(const BannerTier& Tier, float Distance) {
  return Tier.Hides() ? BannerShrink(Tier, Distance) : 1.f;
}

// every entity with a banner, in entity order, as the world has it now
inline std::vector<UnitBanner> BannersIn(const entt::registry& Registry) {
  auto View = Registry.view<BannerComponent, TransformComponent,
                            OwnershipComponent>();
  // the registry's storage order changes as entities come and go
  std::vector<entt::entity> Entities(View.begin(), View.end());
  std::sort(Entities.begin(), Entities.end());
  std::vector<UnitBanner> Banners;
  Banners.reserve(Entities.size());
  for (const entt::entity Entity : Entities) {
    const auto& [Banner, Transform, Owner] =
        View.get<BannerComponent, TransformComponent, OwnershipComponent>(
            Entity);
    UnitBanner Out;
    Out.Entity = Entity;
    Out.Position = Transform.Position;
    Out.Up = Transform.Up;
    Out.Lift = Banner.Lift;
    Out.Tier = Banner.Spec.Tier;
    Out.Caption = Banner.Spec.Caption;
    Out.Owner = Owner.PlayerID;
    const SelectedComponent* Selected =
        Registry.try_get<SelectedComponent>(Entity);
    Out.SelectedBy = Selected ? Selected->PlayerID : 0;
    Banners.push_back(std::move(Out));
  }
  return Banners;
}

// where Banners show on the viewport Camera looks through, at most
// kMaxBanners of them, furthest first: the order to draw them in, so a
// nearer one covers a further one. left out are those whose tier has gone at
// this zoom, those shown only to a player other than Viewer, those whose unit
// is beyond the horizon of the globe at Centre, Radius across, and those
// wholly off the viewport. a Radius of 0 means no globe: nothing is hidden
// behind one, and the camera is never zoomed out
inline std::vector<PlacedBanner> LayOutBanners(
    const std::vector<UnitBanner>& Banners, const CameraSnapshot& Camera,
    const Vec3& Centre, float Radius, int Viewer = 0) {
  const float Distance =
      Radius > 0.f ? (Camera.Position - Centre).Length() / Radius : 0.f;

  // squared distance from the camera, for the order and the cap
  std::vector<std::pair<float, PlacedBanner>> Shown;
  for (size_t Index = 0; Index < Banners.size(); ++Index) {
    const UnitBanner& Banner = Banners[Index];
    if (Banner.ShownTo != 0 && Banner.ShownTo != Viewer) continue;
    const float Scale = BannerScale(Banner.Tier, Distance);
    if (Scale <= 0.f ||
        IsBeyondHorizon(Camera.Position, Banner.Position, Centre, Radius)) {
      continue;
    }
    const Vec3 Anchor = Banner.Position + Banner.Up * Banner.Lift;
    float X = 0.f;
    float Y = 0.f;
    if (!Camera.Project(Anchor, &X, &Y)) {
      continue;
    }

    PlacedBanner Placed;
    Placed.Index = Index;
    Placed.Scale = Scale;
    Placed.Opacity = BannerOpacity(Banner.Tier, Distance);
    Placed.Height = kBannerHeight * Scale;
    Placed.Width = Placed.Height * Banner.WidthInHeights / Camera.Aspect;
    Placed.Left = X - Placed.Width * 0.5f;
    Placed.Top = Y - kBannerGap - Placed.Height;
    if (!Banner.Clears.empty()) {
      float Highest = Y;
      for (const Vec3& Point : Banner.Clears) {
        float PointX = 0.f;
        float PointY = 0.f;
        if (Camera.Project(Point, &PointX, &PointY)) {
          Highest = std::min(Highest, PointY);
        }
      }
      Placed.Top = Highest - kBannerGap - Placed.Height;
      if (Y >= 0.f) Placed.Top = std::max(Placed.Top, kBannerHighest);
    }
    if (Placed.Left + Placed.Width < 0.f || Placed.Left > 1.f ||
        Placed.Top + Placed.Height < 0.f || Placed.Top > 1.f) {
      continue;
    }
    Shown.emplace_back((Anchor - Camera.Position).SquaredLength(), Placed);
  }

  // nearest first to cap, ties to the lower entity so the order is the same
  // on every peer
  const auto Nearer = [&Banners](const auto& A, const auto& B) {
    if (A.first != B.first) {
      return A.first < B.first;
    }
    return Banners[A.second.Index].Entity < Banners[B.second.Index].Entity;
  };
  // only the nearest need putting in order: an army is thousands of banners
  const size_t Kept = std::min(Shown.size(), kMaxBanners);
  std::partial_sort(Shown.begin(), Shown.begin() + Kept, Shown.end(), Nearer);
  Shown.resize(Kept);

  std::vector<PlacedBanner> Placed;
  Placed.reserve(Shown.size());
  for (auto It = Shown.rbegin(); It != Shown.rend(); ++It) {
    Placed.push_back(It->second);
  }
  return Placed;
}

// the banner a click at X, Y lands on: the one drawn on top, which is the
// last in Placed (see LayOutBanners). null if it misses them all
inline entt::entity BannerAt(const std::vector<UnitBanner>& Banners,
                             const std::vector<PlacedBanner>& Placed, float X,
                             float Y) {
  for (auto It = Placed.rbegin(); It != Placed.rend(); ++It) {
    if (It->Contains(X, Y)) {
      return Banners[It->Index].Entity;
    }
  }
  return entt::null;
}
