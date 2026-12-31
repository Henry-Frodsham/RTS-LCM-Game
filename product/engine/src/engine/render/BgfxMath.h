// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/render/OrbitCamera.h"

// bgfx wants a matrix column by column, the transpose of Mat4's rows
inline void ToBgfx(const Mat4& M, float Out[16]) {
  for (int Row = 0; Row < 4; ++Row) {
    for (int Col = 0; Col < 4; ++Col) {
      Out[Col * 4 + Row] = M.M[Row][Col];
    }
  }
}
