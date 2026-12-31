// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>

#include "OgreReference.h"
#include "engine/core/SimMath.h"

// the simulation's Vec3 replaced Ogre::Vector3 in components. these check it
// gives the same answers where the old code relied on Ogre's - most of all
// Perpendicular, which decides which way a freshly placed unit faces. what
// Ogre answered is kept in OgreReference.h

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

  for (int Index = 0; Index < 7; ++Index) {
    CAPTURE(Index);
    const Vec3& Normal = Normals[Index];
    const Vec3 Ours = Normal.Normalised().Perpendicular();
    const float* Theirs = OgreReference::kPerpendicular[Index];
    CHECK(Ours.x == doctest::Approx(Theirs[0]));
    CHECK(Ours.y == doctest::Approx(Theirs[1]));
    CHECK(Ours.z == doctest::Approx(Theirs[2]));
    CHECK(Ours.Dot(Normal) == doctest::Approx(0.f));
  }
}

TEST_CASE("Vec3 - Normalised and division round the way Ogre does") {
  // the globe's tiles are built from normalised and divided vectors, so a
  // last-bit difference from Ogre would move tiles and change the world a
  // seed generates
  const Vec3 Samples[] = {Vec3(1.f, 2.f, 3.f), Vec3(-0.3f, 0.7f, 11.f),
                          Vec3(1e-3f, -5.f, 0.25f)};
  for (int Index = 0; Index < 3; ++Index) {
    CAPTURE(Index);
    const Vec3& V = Samples[Index];
    const float* Normalised = OgreReference::kNormalised[Index];
    const float* Divided = OgreReference::kDividedBy3[Index];
    CHECK(V.Normalised() == Vec3(Normalised[0], Normalised[1], Normalised[2]));
    CHECK(V / 3.f == Vec3(Divided[0], Divided[1], Divided[2]));
  }
}

TEST_CASE("IntersectRaySphere - hits from outside at the near crossing") {
  const RaySphereResult Hit = IntersectRaySphere(
      SimRay(Vec3(10.f, 0.f, 0.f), -Vec3::UnitX()), Vec3::Zero(), 2.f);
  CHECK(Hit.Hit);
  CHECK(Hit.Distance == doctest::Approx(8.f));
}

TEST_CASE("IntersectRaySphere - an origin inside the sphere hits at zero") {
  const RaySphereResult Hit = IntersectRaySphere(
      SimRay(Vec3(0.5f, 0.f, 0.f), Vec3::UnitY()), Vec3::Zero(), 2.f);
  CHECK(Hit.Hit);
  CHECK(Hit.Distance == 0.f);
}

TEST_CASE("IntersectRaySphere - a ray passing beside the sphere misses") {
  const RaySphereResult Hit = IntersectRaySphere(
      SimRay(Vec3(10.f, 5.f, 0.f), -Vec3::UnitX()), Vec3::Zero(), 2.f);
  CHECK_FALSE(Hit.Hit);
}

TEST_CASE("IntersectRaySphere - a sphere behind the origin reports a "
          "negative distance") {
  const RaySphereResult Hit = IntersectRaySphere(
      SimRay(Vec3(10.f, 0.f, 0.f), Vec3::UnitX()), Vec3::Zero(), 2.f);
  CHECK(Hit.Hit);
  CHECK(Hit.Distance < 0.f);
}

TEST_CASE("IntersectRaySphere - agrees with Ogre's ray-sphere test") {
  const Vec3 Centre(1.f, -2.f, 0.5f);
  const float Radius = 3.f;
  for (int i = 0; i < 64; ++i) {
    const float A = i * 0.61f;
    const float B = i * 0.23f;
    const Vec3 Origin(8.f * std::cos(A), 6.f * std::sin(B), 7.f * std::sin(A));
    const Vec3 Direction =
        Centre - Origin + Vec3((i % 5) - 2.f, (i % 3) - 1.f, (i % 7) - 3.f);
    const SimRay Ray(Origin, Direction);

    const RaySphereResult Ours = IntersectRaySphere(Ray, Centre, Radius);
    CAPTURE(i);
    CHECK(Ours.Hit == OgreReference::kRaySphere[i].Hit);
    // the rays come from std::cos and std::sin, which glibc and the MSVC
    // runtime round differently in the last bit, and Ogre's distances were
    // taken on Windows. so they agree to float precision, not to the bit
    CHECK(Ours.Distance ==
          doctest::Approx(OgreReference::kRaySphere[i].Distance));
  }
}
