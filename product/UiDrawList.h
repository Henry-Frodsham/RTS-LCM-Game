// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "OverlayModel.h"
#include "UiFont.h"

class ViewPortController;

// what one viewport shows of the overlay model, as triangles ready to hand to
// the GPU. built fresh every frame by RenderSystem, which draws the batches in
// order. no renderer types, so what is drawn can be checked without a GPU
//
// positions are in the viewport's relative space, 0 to 1 across and down,
// which RenderSystem maps over the viewport with an orthographic projection

// a corner of a flat coloured quad
struct UiColourVertex {
  float X, Y, Z;
  uint32_t Abgr;
};

// a corner of a glyph quad, cut out of the font's atlas
struct UiTextVertex {
  float X, Y, Z;
  uint32_t Abgr;
  float U, V;
};

enum class UiBatchKind { Colour, Text };

// a run of consecutive triangles drawn with the same program, First and Count
// in vertices of the matching list
struct UiBatch {
  UiBatchKind Kind;
  uint32_t First;
  uint32_t Count;
};

struct UiDrawList {
  std::vector<UiColourVertex> Colour;
  std::vector<UiTextVertex> Text;
  std::vector<UiBatch> Batches;
  // the elements that drew anything, in the order they are drawn
  std::vector<std::string> Drawn;
};

// RGBA from 0 to 1, packed the way bgfx reads a normalised Uint8 colour
uint32_t PackAbgr(float R, float G, float B, float A);

// whether Overlay is drawn over Viewport: one that belongs to a viewport is
// drawn over that viewport and no other, whatever its Visible says, and one
// that belongs to none is drawn over every viewport while it is Visible.
// as Ogre drew them, which showed an overlay registered to a viewport on
// that viewport every frame and hid it on the rest
bool IsOverlayDrawnOver(const UiOverlay& Overlay,
                        const ViewPortController* Viewport);

// every visible element of every overlay drawn over Viewport, in the order
// Ogre drew them. Ogre numbered an overlay's elements from 10000 up, depth
// first, a panel before its children and the children in name order, and drew
// everything on screen lowest number first. where two overlays' elements
// share a number the overlay whose name sorts first is drawn first.
//
// a panel draws in its material's colour (RenderColours::FlatColour), and
// nothing if it is transparent or has no colour. text draws white, each glyph
// a quad as tall as the character height and as wide as Font's advance, on a
// viewport Aspect (width over height) wide. a hidden element hides its
// children too
UiDrawList BuildUiDrawList(const OverlayModel& Model,
                           const ViewPortController* Viewport,
                           const UiFont& Font, float Aspect);
