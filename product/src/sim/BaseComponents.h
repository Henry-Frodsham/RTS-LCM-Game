// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <string>
#include <utility>

// common ECS components.
//
// none of these hold anything of the renderer's. the render side keeps each
// unit's scene node, mesh and facing arrow in its own table keyed by entity
// (RenderSystem::UnitObjects), and the world side names a unit by its entity
// whenever it wants something drawn differently

// which mesh the entity is drawn with. the mesh name is a file name for the
// .mesh file, however due to the existence of ogre resource groups it doesnt
// need to be a filesystem::path. having one is also what makes an entity
// something a player can select
struct MeshComponent {
  std::string MeshName;
  explicit MeshComponent(std::string MeshN) : MeshName(std::move(MeshN)) {}
};

// there is deliberately no health bar component any more. a bar used to be a
// pair of billboards living in the scene next to the unit, which meant every
// unit carried render handles for a thing that is on screen perhaps one
// second in sixty. bars are drawn in screen space now, off a per-frame
// snapshot built by WorldManager::RefreshUnitIndicators, so a unit needs no
// per-unit render state for one at all - see UnitIndicatorController

// the unit has a facing arrow. the arrow itself lives on the render side, as
// a child of the unit's scene node with inherited position but NOT inherited
// orientation (see RenderSystem::CreateFacingArrow).
//
// hidden by default. Shown mirrors what the render side was last told, so the
// per-frame visibility pass only enqueues an event when the answer actually
// changes rather than once a frame forever
struct FacingArrowComponent {
  bool Shown = false;
};
