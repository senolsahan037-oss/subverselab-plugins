// splitmix32, identical to engine/rng.js (32-bit unsigned wrap-around == Math.imul / | 0 / >>> 0).
#pragma once
#include <cstdint>
#include <cmath>

namespace sensei {

inline uint32_t mix32(uint32_t x) {
  x += 0x9e3779b9u;
  uint32_t z = x;
  z = (z ^ (z >> 16)) * 0x85ebca6bu;
  z = (z ^ (z >> 13)) * 0xc2b2ae35u;
  return z ^ (z >> 16);
}

// tags are JS ints (tag | 0)
inline uint32_t subSeed(uint32_t seed, int t1) {
  uint32_t h = mix32(seed);
  h = mix32(h ^ (((uint32_t)(int32_t)t1 + 0x7f4a7c15u) * 0x9e3779b1u));
  return h;
}
inline uint32_t subSeed(uint32_t seed, int t1, int t2) {
  uint32_t h = mix32(seed);
  h = mix32(h ^ (((uint32_t)(int32_t)t1 + 0x7f4a7c15u) * 0x9e3779b1u));
  h = mix32(h ^ (((uint32_t)(int32_t)t2 + 0x7f4a7c15u) * 0x9e3779b1u));
  return h;
}
inline uint32_t subSeed(uint32_t seed, int t1, int t2, int t3) {
  uint32_t h = mix32(seed);
  h = mix32(h ^ (((uint32_t)(int32_t)t1 + 0x7f4a7c15u) * 0x9e3779b1u));
  h = mix32(h ^ (((uint32_t)(int32_t)t2 + 0x7f4a7c15u) * 0x9e3779b1u));
  h = mix32(h ^ (((uint32_t)(int32_t)t3 + 0x7f4a7c15u) * 0x9e3779b1u));
  return h;
}

class Rng {
 public:
  explicit Rng(uint32_t seed) : s_(mix32(seed)) {}
  uint32_t u32() {
    s_ += 0x9e3779b9u;
    uint32_t z = s_;
    z = (z ^ (z >> 16)) * 0x85ebca6bu;
    z = (z ^ (z >> 13)) * 0xc2b2ae35u;
    return z ^ (z >> 16);
  }
  double float_() { return (double)(u32() >> 8) / 16777216.0; }
  int int_(int n) { return (int)std::floor(float_() * (double)n); }
 private:
  uint32_t s_;
};

}  // namespace sensei
