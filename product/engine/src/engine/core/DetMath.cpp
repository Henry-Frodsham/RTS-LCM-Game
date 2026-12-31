// Copyright (c) 2026 Henry Frodsham
#include "engine/core/DetMath.h"

#include <cmath>

namespace DetMath {
namespace {
constexpr double kSqrt3 = 1.7320508075688772935;
// tan(pi / 12): past it, the argument is shifted by pi / 6 first
constexpr double kTanPiOver12 = 0.26794919243112270647;

// atan's Taylor series, for |T| <= tan(pi / 12). the first term left out,
// T^17 / 17, is under 2e-11 there
double AtanSeries(double T) {
  const double T2 = T * T;
  double Sum = -1.0 / 15.0;
  Sum = Sum * T2 + 1.0 / 13.0;
  Sum = Sum * T2 - 1.0 / 11.0;
  Sum = Sum * T2 + 1.0 / 9.0;
  Sum = Sum * T2 - 1.0 / 7.0;
  Sum = Sum * T2 + 1.0 / 5.0;
  Sum = Sum * T2 - 1.0 / 3.0;
  Sum = Sum * T2 + 1.0;
  return T * Sum;
}

// atan for 0 <= X <= 1
double AtanUnit(double X) {
  if (X <= kTanPiOver12) {
    return AtanSeries(X);
  }
  // atan(X) = pi / 6 + atan((X sqrt3 - 1) / (sqrt3 + X))
  return kPi / 6.0 + AtanSeries((X * kSqrt3 - 1.0) / (kSqrt3 + X));
}
}  // namespace

double Atan(double X) {
  if (std::isnan(X)) {
    return X;
  }
  const double Magnitude = std::fabs(X);
  const double Angle = Magnitude <= 1.0 ? AtanUnit(Magnitude)
                                        : kPi / 2.0 - AtanUnit(1.0 / Magnitude);
  return X < 0.0 ? -Angle : Angle;
}

double Atan2(double Y, double X) {
  if (std::isnan(X) || std::isnan(Y)) {
    return X + Y;
  }
  if (X == 0.0) {
    return Y > 0.0 ? kPi / 2.0 : (Y < 0.0 ? -kPi / 2.0 : 0.0);
  }
  const double Angle = Atan(Y / X);
  if (X > 0.0) {
    return Angle;
  }
  return Y >= 0.0 ? Angle + kPi : Angle - kPi;
}

double Asin(double X) {
  if (!(X >= -1.0 && X <= 1.0)) {
    return std::nan("");
  }
  return Atan2(X, std::sqrt((1.0 - X) * (1.0 + X)));
}

double Acos(double X) {
  if (!(X >= -1.0 && X <= 1.0)) {
    return std::nan("");
  }
  return Atan2(std::sqrt((1.0 - X) * (1.0 + X)), X);
}

}  // namespace DetMath
