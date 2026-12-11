#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vehicle_wheels {
constexpr std::size_t stride = 0x1a0;
constexpr std::size_t angle_offset = 0xb4;
constexpr std::size_t vector_offset = 0xef8;
constexpr float half_pi = 1.5707963267948966f;

inline bool valid_vector(std::uintptr_t begin, std::uintptr_t end, std::size_t& count) {
    count = 0;
    if (!begin || end < begin || (end - begin) % stride) return false;
    count = (end - begin) / stride;
    return count >= 1 && count <= 32;
}

inline bool valid_angle(double radians) {
    return std::isfinite(radians) && std::abs(radians) <= double(half_pi);
}

inline bool valid_index(int one_based, std::size_t count) {
    return count >= 1 && count <= 32 && one_based >= 1 && std::size_t(one_based) <= count;
}

inline float read_angle(const unsigned char* begin, std::size_t zero_based) {
    float angle;
    std::memcpy(&angle, begin + zero_based * stride + angle_offset, sizeof angle);
    return angle;
}

inline void write_angle(unsigned char* begin, std::size_t zero_based, float angle) {
    std::memcpy(begin + zero_based * stride + angle_offset, &angle, sizeof angle);
}
}
