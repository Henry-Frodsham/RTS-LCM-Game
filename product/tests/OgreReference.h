// Copyright (c) 2026 Henry Frodsham
#pragma once
// what Ogre 14.2.2 answered, written out by a one-off test while Ogre was
// still in the game (step 8, commit 5a), so the tests that checked the
// renderer-free code against Ogre keep checking it against the same numbers
// now Ogre is gone. hex float literals, so every value is exact

namespace OgreReference {

// Vector3::normalisedCopy().perpendicular() of SimMathTests' normals
inline constexpr float kPerpendicular[7][3] = {
    {0x0p+0f, -0x0p+0f, 0x1p+0f},
    {-0x0p+0f, 0x1p+0f, 0x0p+0f},
    {0x0p+0f, -0x1p+0f, 0x0p+0f},
    {0x0p+0f, 0x0p+0f, -0x1p+0f},
    {0x0p+0f, -0x1.aa027ep-1f, 0x1.1c01aap-1f},
    {-0x1.fc0bd8p-4f, -0x1.fc0bd8p-1f, 0x0p+0f},
    {0x1.e5b9d2p-1f, 0x1.43d13ap-2f, 0x0p+0f},
};

// Vector3::normalisedCopy() and / 3 of SimMathTests' samples
inline constexpr float kNormalised[3][3] = {
    {0x1.11aceep-2f, 0x1.11aceep-1f, 0x1.9a8364p-1f},
    {-0x1.bdc4fp-6f, 0x1.040836p-4f, 0x1.fec6fcp-1f},
    {0x1.a2e838p-13f, -0x1.ff5c78p-1f, 0x1.9916c6p-5f},
};
inline constexpr float kDividedBy3[3][3] = {
    {0x1.555556p-2f, 0x1.555556p-1f, 0x1p+0f},
    {-0x1.99999cp-4f, 0x1.dddddep-3f, 0x1.d55556p+1f},
    {0x1.5d867ep-12f, -0x1.aaaaacp+0f, 0x1.555556p-4f},
};

// Math::intersects(Ray, Sphere) for SimMathTests' 64 rays
struct RaySphere {
  bool Hit;
  float Distance;
};
inline constexpr RaySphere kRaySphere[64] = {
    {true, 0x1.079d86p-1f},
    {true, 0x1.f7cc2ap-2f},
    {true, 0x1.3d99fcp-1f},
    {true, 0x1.38decp-1f},
    {true, 0x1.5fc2dp-1f},
    {true, 0x1p+0f},
    {true, 0x1.9784f2p-1f},
    {true, 0x1.fffffp-1f},
    {true, 0x1.d930dcp-1f},
    {true, 0x1.ac9aa8p-1f},
    {true, 0x1.3826ap-1f},
    {true, 0x1.64bde8p-1f},
    {true, 0x1.7fc516p-1f},
    {true, 0x1.12bd36p+0f},
    {true, 0x1.d42fb8p-2f},
    {true, 0x1.00000ap+0f},
    {true, 0x1.906784p-1f},
    {true, 0x1.4928fap-1f},
    {true, 0x1.341b86p-1f},
    {true, 0x1.4985bap-1f},
    {true, 0x1.df524ap-2f},
    {true, 0x1.5632ep-1f},
    {true, 0x1.08157ap-1f},
    {true, 0x1.f8dbd2p-2f},
    {true, 0x1.23ccbp-1f},
    {true, 0x1.c1de8p-1f},
    {true, 0x1.9a231ap-1f},
    {true, 0x1.227f8ep-1f},
    {true, 0x1.0f72a8p+0f},
    {true, 0x1.fffffcp-1f},
    {true, 0x1.3261p-1f},
    {true, 0x1.478874p-1f},
    {true, 0x1.961c8ap-1f},
    {true, 0x1.a494fp-1f},
    {false, 0x0p+0f},
    {false, 0x0p+0f},
    {true, 0x1.a4db08p-1f},
    {true, 0x1.8769ccp-1f},
    {true, 0x1.7549c4p-1f},
    {true, 0x1.367b46p-1f},
    {true, 0x1.e501c2p-2f},
    {true, 0x1.258cb6p-1f},
    {true, 0x1.03e04cp-1f},
    {true, 0x1.c91664p-2f},
    {true, 0x1.dfd1ep-2f},
    {true, 0x1.b61d3ap-1f},
    {true, 0x1.8f28fep-1f},
    {true, 0x1.4e3644p-1f},
    {true, 0x1.25f9b6p-1f},
    {false, 0x0p+0f},
    {true, 0x1.8ad50cp-1f},
    {true, 0x1.385e52p-1f},
    {true, 0x1.23932ap-1f},
    {true, 0x1.625f1ep-1f},
    {true, 0x1.ffffe2p-1f},
    {true, 0x1.2b19fep+0f},
    {false, 0x0p+0f},
    {true, 0x1.814f2cp-1f},
    {true, 0x1.74a84ep-1f},
    {true, 0x1.933944p-1f},
    {true, 0x1.3df98p-1f},
    {true, 0x1.5464e4p-1f},
    {false, 0x0p+0f},
    {true, 0x1.58b4c4p-1f},
};

// an Ogre camera at OrbitCameraTests' four turns, each at aspect 16/9, 0.75
// and 1 in that order: view, projection, position
struct Camera {
  float View[16];
  float Projection[16];
  float Position[3];
};
inline constexpr Camera kCameras[12] = {
    {{0x1p+0f, 0x0p+0f, 0x0p+0f, -0x0p+0f, 0x0p+0f, 0x1p+0f, 0x0p+0f, -0x0p+0f,
        0x0p+0f, 0x0p+0f, 0x1p+0f, -0x1.2d0e56p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f,
        0x1p+0f},
     {0x1.5ba59p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x0p+0f, 0x0p+0f, 0x1.2d0e56p+1f}},
    {{0x1p+0f, 0x0p+0f, 0x0p+0f, -0x0p+0f, 0x0p+0f, 0x1p+0f, 0x0p+0f, -0x0p+0f,
        0x0p+0f, 0x0p+0f, 0x1p+0f, -0x1.2d0e56p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f,
        0x1p+0f},
     {0x1.9c0696p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x0p+0f, 0x0p+0f, 0x1.2d0e56p+1f}},
    {{0x1p+0f, 0x0p+0f, 0x0p+0f, -0x0p+0f, 0x0p+0f, 0x1p+0f, 0x0p+0f, -0x0p+0f,
        0x0p+0f, 0x0p+0f, 0x1p+0f, -0x1.2d0e56p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f,
        0x1p+0f},
     {0x1.3504f4p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x0p+0f, 0x0p+0f, 0x1.2d0e56p+1f}},
    {{0x1.64b6bcp-1f, 0x0p+0f, 0x1.6f4952p-1f, -0x1.8p-22f, -0x1.b22988p-3f,
        0x1.e921dcp-1f, 0x1.a5aa2ap-3f, -0x1.cp-23f, -0x1.5ee1d2p-1f,
        -0x1.2e9cep-2f, 0x1.54c81ep-1f, -0x1.2d0e58p+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.5ba59p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {-0x1.9ca324p+0f, -0x1.63df5ep-1f, 0x1.90c264p+0f}},
    {{0x1.64b6bcp-1f, 0x0p+0f, 0x1.6f4952p-1f, -0x1.8p-22f, -0x1.b22988p-3f,
        0x1.e921dcp-1f, 0x1.a5aa2ap-3f, -0x1.cp-23f, -0x1.5ee1d2p-1f,
        -0x1.2e9cep-2f, 0x1.54c81ep-1f, -0x1.2d0e58p+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.9c0696p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {-0x1.9ca324p+0f, -0x1.63df5ep-1f, 0x1.90c264p+0f}},
    {{0x1.64b6bcp-1f, 0x0p+0f, 0x1.6f4952p-1f, -0x1.8p-22f, -0x1.b22988p-3f,
        0x1.e921dcp-1f, 0x1.a5aa2ap-3f, -0x1.cp-23f, -0x1.5ee1d2p-1f,
        -0x1.2e9cep-2f, 0x1.54c81ep-1f, -0x1.2d0e58p+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.3504f4p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {-0x1.9ca324p+0f, -0x1.63df5ep-1f, 0x1.90c264p+0f}},
    {{-0x1.798bb8p-1f, -0x1p-25f, -0x1.59d652p-1f, 0x1p-23f, -0x1.425574p-1f,
        0x1.730de4p-2f, 0x1.5fe328p-1f, 0x1.2p-22f, 0x1.f54462p-3f,
        0x1.dd344p-1f, -0x1.119d08p-2f, -0x1.2d0e5ap+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.5ba59p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.26beb6p-1f, 0x1.18989p+1f, -0x1.41c4ep-1f}},
    {{-0x1.798bb8p-1f, -0x1p-25f, -0x1.59d652p-1f, 0x1p-23f, -0x1.425574p-1f,
        0x1.730de4p-2f, 0x1.5fe328p-1f, 0x1.2p-22f, 0x1.f54462p-3f,
        0x1.dd344p-1f, -0x1.119d08p-2f, -0x1.2d0e5ap+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.9c0696p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.26beb6p-1f, 0x1.18989p+1f, -0x1.41c4ep-1f}},
    {{-0x1.798bb8p-1f, -0x1p-25f, -0x1.59d652p-1f, 0x1p-23f, -0x1.425574p-1f,
        0x1.730de4p-2f, 0x1.5fe328p-1f, 0x1.2p-22f, 0x1.f54462p-3f,
        0x1.dd344p-1f, -0x1.119d08p-2f, -0x1.2d0e5ap+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.3504f4p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.26beb6p-1f, 0x1.18989p+1f, -0x1.41c4ep-1f}},
    {{-0x1.73ad6cp-1f, -0x1p-25f, -0x1.6022eap-1f, 0x1p-22f, -0x1.c5b478p-2f,
        0x1.879964p-1f, 0x1.dee1dcp-2f, 0x1.4p-22f, 0x1.0d542ap-1f,
        0x1.49d6eap-1f, -0x1.1c465p-1f, -0x1.2d0e5cp+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.5ba59p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.3cbb06p+0f, 0x1.83e424p+0f, -0x1.4e4e88p+0f}},
    {{-0x1.73ad6cp-1f, -0x1p-25f, -0x1.6022eap-1f, 0x1p-22f, -0x1.c5b478p-2f,
        0x1.879964p-1f, 0x1.dee1dcp-2f, 0x1.4p-22f, 0x1.0d542ap-1f,
        0x1.49d6eap-1f, -0x1.1c465p-1f, -0x1.2d0e5cp+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.9c0696p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.3cbb06p+0f, 0x1.83e424p+0f, -0x1.4e4e88p+0f}},
    {{-0x1.73ad6cp-1f, -0x1p-25f, -0x1.6022eap-1f, 0x1p-22f, -0x1.c5b478p-2f,
        0x1.879964p-1f, 0x1.dee1dcp-2f, 0x1.4p-22f, 0x1.0d542ap-1f,
        0x1.49d6eap-1f, -0x1.1c465p-1f, -0x1.2d0e5cp+1f, 0x0p+0f, 0x0p+0f,
        0x0p+0f, 0x1p+0f},
     {0x1.3504f4p+1f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, 0x1.3504f4p+1f,
         0x0p+0f, 0x0p+0f, 0x0p+0f, 0x0p+0f, -0x1.000d1ap+0f, -0x1.99a414p-3f,
         0x0p+0f, 0x0p+0f, -0x1p+0f, 0x0p+0f},
     {0x1.3cbb06p+0f, 0x1.83e424p+0f, -0x1.4e4e88p+0f}},
};

// Camera::getCameraToViewportRay through CursorRayTests' points, for the
// orbit camera at distance 5 turned (0.8, -0.3), clip 0.1 to 1000, aspect 1.5,
// whose matrices the Ogre camera was given
struct Ray {
  float Origin[3];
  float Direction[3];
};
inline constexpr Ray kRays[6] = {
    {{-0x1.add4ap+1f, -0x1.72b35cp+0f, 0x1.a17524p+1f}, {0x1.5ee1bcp-1f,
        0x1.2e9cap-2f, -0x1.54c83ap-1f}},
    {{-0x1.b47edp+1f, -0x1.689202p+0f, 0x1.9cd81ap+1f}, {0x1.0e25cep-3f,
        0x1.1b927cp-1f, -0x1.a4ea4ap-1f}},
    {{-0x1.a72a7p+1f, -0x1.7cd4b6p+0f, 0x1.a6123p+1f}, {0x1.eec0fp-1f,
        -0x1.48d356p-4f, -0x1.f4c5e8p-3f}},
    {{-0x1.b23f56p+1f, -0x1.7cd4b4p+0f, 0x1.9aa93p+1f}, {0x1.172afcp-2f,
        -0x1.48d366p-4f, -0x1.eae348p-1f}},
    {{-0x1.a969eap+1f, -0x1.689204p+0f, 0x1.a84116p+1f}, {0x1.a6b516p-1f,
        0x1.1b929ap-1f, -0x1.b9bf2cp-4f}},
    {{-0x1.b059bcp+1f, -0x1.76f49p+0f, 0x1.9deb1ap+1f}, {0x1.d3ddfep-2f,
        0x1.ef7e02p-4f, -0x1.c333ap-1f}},
};

// Camera::getCameraToViewportBoxVolume for CursorRayTests' boxes, same camera:
// five planes each, normal then d
struct Plane {
  float Normal[3];
  float D;
};
inline constexpr Plane kBoxPlanes[4][5] = {
    {{{0x1.48de2ap-2f, -0x1.c9d268p-1f, -0x1.3f673cp-2f}, 0x1.a27258p-1f},
        {{-0x1.058dd2p-1f, 0x1.23eedap-4f, -0x1.b6a2ecp-1f}, 0x1.34b8a2p+0f},
        {{0x1.d5ad8cp-7f, 0x1.ffe5d4p-1f, -0x1.c827e6p-7f}, 0x1.929fa2p+0f},
        {{0x1.c8cf1cp-1f, 0x1.a6d756p-4f, 0x1.c239dcp-2f}, 0x1.bf1d38p+0f},
        {{0x1.5ee1dp-1f, 0x1.2e9cdep-2f, -0x1.54c81cp-1f}, 0x1.39999cp+2f}, },
    {{{0x1.48de2ap-2f, -0x1.c9d268p-1f, -0x1.3f673cp-2f}, 0x1.a27258p-1f},
        {{-0x1.058dd2p-1f, 0x1.23eedap-4f, -0x1.b6a2ecp-1f}, 0x1.34b8a2p+0f},
        {{0x1.d5ad8cp-7f, 0x1.ffe5d4p-1f, -0x1.c827e6p-7f}, 0x1.929fa2p+0f},
        {{0x1.c8cf1cp-1f, 0x1.a6d756p-4f, 0x1.c239dcp-2f}, 0x1.bf1d38p+0f},
        {{0x1.5ee1dp-1f, 0x1.2e9cdep-2f, -0x1.54c81cp-1f}, 0x1.39999cp+2f}, },
    {{{0x1.d51c06p-2f, -0x1.89ff58p-1f, -0x1.c79afep-2f}, 0x1.e9d528p+0f},
        {{-0x1.d74446p-3f, 0x1.3f6adep-3f, -0x1.ebd1d2p-1f}, 0x1.51c22ap+1f},
        {{0x1.0ffbf8p-4f, 0x1.fdcd44p-1f, -0x1.08282p-4f}, 0x1.e9d588p+0f},
        {{0x1.e82baep-1f, 0x1.3f68d8p-3f, 0x1.08400ap-2f}, 0x1.51c2a6p+1f},
        {{0x1.5ee1dp-1f, 0x1.2e9cdep-2f, -0x1.54c81cp-1f}, 0x1.39999cp+2f}, },
    {{{0x1.aad034p-2f, -0x1.a0b5fap-1f, -0x1.9e8164p-2f}, 0x1.929fep+0f},
        {{-0x1.64bd8ap-1f, 0x1.bedc2p-14f, -0x1.6f42b2p-1f}, -0x1.898p-13f},
        {{-0x1.93ee7cp-2f, 0x1.aba5c4p-1f, 0x1.884852p-2f}, -0x1.647428p+0f},
        {{0x1.79cb9ep-1f, 0x1.2bacb8p-6f, 0x1.596ff4p-1f}, 0x1.3d932p-2f},
        {{0x1.5ee1dp-1f, 0x1.2e9cdep-2f, -0x1.54c81cp-1f}, 0x1.39999cp+2f}, },
};

// Font::getGlyphInfo(code).advance for the overlay font (verdana.ttf, 24 pt,
// 96 dpi), codes 33 to 126
inline constexpr float kGlyphAdvances[94] = {
    0x1.67c8a6p-2f,  // 33
    0x1.9f2298p-2f,  // 34
    0x1.67c8a6p-1f,  // 35
    0x1.14c1bap-1f,  // 36
    0x1.d67c8ap-1f,  // 37
    0x1.3e453p-1f,  // 38
    0x1.f22984p-3f,  // 39
    0x1.9f2298p-2f,  // 40
    0x1.9f2298p-2f,  // 41
    0x1.14c1bap-1f,  // 42
    0x1.67c8a6p-1f,  // 43
    0x1.4c1bacp-2f,  // 44
    0x1.9f2298p-2f,  // 45
    0x1.4c1bacp-2f,  // 46
    0x1.9f2298p-2f,  // 47
    0x1.14c1bap-1f,  // 48
    0x1.14c1bap-1f,  // 49
    0x1.14c1bap-1f,  // 50
    0x1.14c1bap-1f,  // 51
    0x1.14c1bap-1f,  // 52
    0x1.14c1bap-1f,  // 53
    0x1.14c1bap-1f,  // 54
    0x1.14c1bap-1f,  // 55
    0x1.14c1bap-1f,  // 56
    0x1.14c1bap-1f,  // 57
    0x1.9f2298p-2f,  // 58
    0x1.9f2298p-2f,  // 59
    0x1.67c8a6p-1f,  // 60
    0x1.67c8a6p-1f,  // 61
    0x1.67c8a6p-1f,  // 62
    0x1.d67c8ap-2f,  // 63
    0x1.bacf92p-1f,  // 64
    0x1.306eb4p-1f,  // 65
    0x1.306eb4p-1f,  // 66
    0x1.306eb4p-1f,  // 67
    0x1.59f22ap-1f,  // 68
    0x1.14c1bap-1f,  // 69
    0x1.f22984p-2f,  // 70
    0x1.59f22ap-1f,  // 71
    0x1.4c1bacp-1f,  // 72
    0x1.67c8a6p-2f,  // 73
    0x1.9f2298p-2f,  // 74
    0x1.306eb4p-1f,  // 75
    0x1.f22984p-2f,  // 76
    0x1.759f22p-1f,  // 77
    0x1.4c1bacp-1f,  // 78
    0x1.59f22ap-1f,  // 79
    0x1.06eb3ep-1f,  // 80
    0x1.59f22ap-1f,  // 81
    0x1.306eb4p-1f,  // 82
    0x1.306eb4p-1f,  // 83
    0x1.14c1bap-1f,  // 84
    0x1.3e453p-1f,  // 85
    0x1.306eb4p-1f,  // 86
    0x1.bacf92p-1f,  // 87
    0x1.306eb4p-1f,  // 88
    0x1.14c1bap-1f,  // 89
    0x1.306eb4p-1f,  // 90
    0x1.9f2298p-2f,  // 91
    0x1.9f2298p-2f,  // 92
    0x1.9f2298p-2f,  // 93
    0x1.67c8a6p-1f,  // 94
    0x1.14c1bap-1f,  // 95
    0x1.14c1bap-1f,  // 96
    0x1.06eb3ep-1f,  // 97
    0x1.14c1bap-1f,  // 98
    0x1.d67c8ap-2f,  // 99
    0x1.14c1bap-1f,  // 100
    0x1.06eb3ep-1f,  // 101
    0x1.306eb4p-2f,  // 102
    0x1.14c1bap-1f,  // 103
    0x1.14c1bap-1f,  // 104
    0x1.f22984p-3f,  // 105
    0x1.306eb4p-2f,  // 106
    0x1.06eb3ep-1f,  // 107
    0x1.f22984p-3f,  // 108
    0x1.acf914p-1f,  // 109
    0x1.14c1bap-1f,  // 110
    0x1.06eb3ep-1f,  // 111
    0x1.14c1bap-1f,  // 112
    0x1.14c1bap-1f,  // 113
    0x1.8375ap-2f,  // 114
    0x1.d67c8ap-2f,  // 115
    0x1.67c8a6p-2f,  // 116
    0x1.14c1bap-1f,  // 117
    0x1.06eb3ep-1f,  // 118
    0x1.67c8a6p-1f,  // 119
    0x1.06eb3ep-1f,  // 120
    0x1.06eb3ep-1f,  // 121
    0x1.d67c8ap-2f,  // 122
    0x1.14c1bap-1f,  // 123
    0x1.9f2298p-2f,  // 124
    0x1.14c1bap-1f,  // 125
    0x1.67c8a6p-1f,  // 126
};

}  // namespace OgreReference
