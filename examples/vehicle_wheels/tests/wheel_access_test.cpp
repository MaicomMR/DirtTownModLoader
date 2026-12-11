#include "../src/wheel_access.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>

#ifdef NDEBUG
#error These checks must be compiled with assertions enabled.
#endif

int main() {
    using namespace vehicle_wheels;
    std::array<unsigned char, 4 * stride> wheels;
    wheels.fill(0xa5);
    const auto before = wheels;
    const float left = 0.43f;
    write_angle(wheels.data(), 0, left);
    write_angle(wheels.data(), 1, -left);
    assert(read_angle(wheels.data(), 0) == left);
    assert(read_angle(wheels.data(), 1) == -left);
    // All hub positions, radii, spin, suspension and rear wheels must be untouched.
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const bool angle_byte = (i >= angle_offset && i < angle_offset + 4)
            || (i >= stride + angle_offset && i < stride + angle_offset + 4);
        if (!angle_byte) assert(wheels[i] == before[i]);
    }
    std::size_t count = 999;
    assert(valid_vector(0x1000, 0x1000 + 4 * stride, count) && count == 4);
    assert(!valid_vector(0, 4 * stride, count));
    assert(!valid_vector(0x1000, 0xfff, count));
    assert(!valid_vector(0x1000, 0x1001, count));
    assert(!valid_vector(0x1000, 0x1000, count));
    assert(valid_vector(0x1000, 0x1000 + 32 * stride, count) && count == 32);
    assert(!valid_vector(0x1000, 0x1000 + 33 * stride, count));
    assert(valid_index(1, 4) && valid_index(4, 4) && valid_index(32, 32));
    assert(!valid_index(-1, 4) && !valid_index(0, 4) && !valid_index(5, 4)
        && !valid_index(1, 0) && !valid_index(1, 33));
    assert(valid_angle(0.0) && valid_angle(-0.6) && valid_angle(0.6));
    assert(!valid_angle(2.0) && !valid_angle(std::numeric_limits<double>::infinity())
        && !valid_angle(std::numeric_limits<double>::quiet_NaN()));
    assert(valid_angle(half_pi) && valid_angle(-half_pi));
    assert(!valid_angle(std::nextafter(double(half_pi), std::numeric_limits<double>::infinity())));
    // Exercise each hub separately, including the last valid wheel. Guard bytes
    // before and after the wheel block catch off-by-one writes across its ends.
    std::array<unsigned char, 16 + 4 * stride + 16> guarded;
    for (std::size_t hub = 0; hub < 4; ++hub) {
        guarded.fill(0x7b);
        auto* block = guarded.data() + 16;
        write_angle(block, hub, 0.6f);
        assert(read_angle(block, hub) == 0.6f);
        for (std::size_t i = 0; i < guarded.size(); ++i) {
            const auto field = 16 + hub * stride + angle_offset;
            if (i < field || i >= field + sizeof(float)) assert(guarded[i] == 0x7b);
        }
    }
    std::puts("wheel access: front-only writes, unchanged hub coordinates and guards passed");
}
