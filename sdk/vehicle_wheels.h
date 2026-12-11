// Vehicle-wheel Luau extension, currently mapped for Dirt Town 5c25db8fe242.
// Implemented by examples/vehicle_wheels, using MLApi.LuauFunction.
// The public MLApi ABI remains unchanged.
//
// Inside a native-format vehicle's step(dt):
//   vehicle.wheel_count()                   -> number of physical wheel hubs
//   vehicle.wheel_steer(index)               -> current angle in radians
//   vehicle.set_wheel_steer(index, radians)  -> applies physical steering
//
// Indices start at 1, in the same hub order as the rig (whose indices start at 0).
// Positive angles turn left. Angles must be finite and within +/- pi/2.
// Access is restricted by the game's own step/authority guard to the calling
// script's vehicle. No process pointers are accepted from Lua. These functions
// change wheel heading, not hub position or body rotation. Suspension, rolling
// rotation, brakes and traction remain the game's responsibility.
#pragma once
#define ML_VEHICLE_WHEELS_LIBRARY "vehicle"
#define ML_VEHICLE_WHEELS_BUILD "5c25db8fe242"
