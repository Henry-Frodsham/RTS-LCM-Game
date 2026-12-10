// Copyright (c) 2026 Henry Frodsham
#pragma once

// inverse trigonometry that gives the same bits on every platform. the
// standard library's are each platform's own approximations, so code the
// simulation runs uses these instead. they are built only from + - * / and
// sqrt, which IEEE 754 rounds exactly, so they agree wherever the compiler
// leaves float arithmetic alone (msvc/Common.props, CMakeLists.txt).
// worked in double and accurate to about 1e-11 radians, far finer than a
// float can hold
namespace DetMath {

inline constexpr double kPi = 3.14159265358979323846;

double Atan(double X);
// the angle of (X, Y) from the X axis, in [-pi, pi]. 0 for (0, 0)
double Atan2(double Y, double X);
// NaN outside [-1, 1], as std::asin
double Asin(double X);
double Acos(double X);

inline float Atan2(float Y, float X) {
  return static_cast<float>(Atan2(static_cast<double>(Y),
                                  static_cast<double>(X)));
}
inline float Asin(float X) {
  return static_cast<float>(Asin(static_cast<double>(X)));
}
inline float Acos(float X) {
  return static_cast<float>(Acos(static_cast<double>(X)));
}

}  // namespace DetMath
