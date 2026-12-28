#pragma once

#include <array>
#include <cmath>

namespace doax2 {

inline float GimbalSumSquares(float a, float b) {
  return float(float(b * b) + float(a * a));
}

inline bool SnapGimbalEdgeComponent(float u, float& v) {
  if (GimbalSumSquares(u, v) != 0.5f || v == 0.0f) return false;
  float t = v;
  for (int i = 0; i < 16; ++i) {
    t = std::nextafter(t, 0.0f);
    if (GimbalSumSquares(u, t) < 0.5f) {
      v = t;
      return true;
    }
  }
  return false;
}

inline bool SnapGimbalQuaternion(std::array<float, 4>& q) {
  const float x0 = q[0], y0 = q[1];
  if (!SnapGimbalEdgeComponent(q[0], q[1]) && !SnapGimbalEdgeComponent(q[1], q[0])) {
    return false;
  }
  if (q[3] == y0) q[3] = q[1];
  if (q[2] == x0) q[2] = q[0];
  return true;
}

}
