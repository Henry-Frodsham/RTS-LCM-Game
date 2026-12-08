// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include "OgreConversions.h"
#include "SimMath.h"

// the simulation's Vec3 replaced Ogre::Vector3 in components. these check it
// gives the same answers where the old code relied on Ogre's - most of all
// Perpendicular, which decides which way a freshly placed unit faces

TEST_CASE("Vec3 - dot and cross products") {
  const Vec3 X = Vec3::UnitX();
  const Vec3 Y = Vec3::UnitY();
  CHECK(X.Dot(Y) == 0.f);
  CHECK(X.Dot(X) == 1.f);
  CHECK(X.Cross(Y) == Vec3::UnitZ());
  CHECK(Y.Cross(X) == -Vec3::UnitZ());
}

TEST_CASE("Vec3 - Normalised gives unit length, and leaves zero alone") {
  CHECK(Vec3(3.f, 4.f, 0.f).Normalised().Length() == doctest::Approx(1.f));
  CHECK(Vec3::Zero().Normalised() == Vec3::Zero());
}

TEST_CASE("Vec3 - Perpendicular picks the same direction Ogre does") {
  const Vec3 Normals[] = {
      Vec3::UnitY(),          Vec3::UnitX(),          Vec3::UnitZ(),
      -Vec3::UnitY(),         Vec3(1.f, 2.f, 3.f),    Vec3(-4.f, 0.5f, 0.2f),
      Vec3(0.3f, -0.9f, 0.1f)};

  for (const Vec3& Normal : Normals) {
    const Vec3 Ours = Normal.Normalised().Perpendicular();
    const Ogre::Vector3 Theirs =
        ToOgre(Normal).normalisedCopy().perpendicular();
    CHECK(Ours.x == doctest::Approx(Theirs.x));
    CHECK(Ours.y == doctest::Approx(Theirs.y));
    CHECK(Ours.z == doctest::Approx(Theirs.z));
    CHECK(Ours.Dot(Normal) == doctest::Approx(0.f));
  }
}

TEST_CASE("Vec3 - converts to and from Ogre without loss") {
  const Vec3 V(1.5f, -2.f, 3.25f);
  CHECK(ToSim(ToOgre(V)) == V);
}
