# Physical wheel steering: Luau SDK extension

An experimental code-mod example for **Dirt Town build `5c25db8fe242`**, using the
loader's existing `MLApi.LuauFunction`. It exposes the physical steering angle of
each wheel of a native-format machine. This lets a truck steer at its wheel hubs
instead of rotating an entire axle body around an articulation.

This is an opt-in companion DLL, not a change to the format-2 parser or the public
`MLApi` ABI. It adds no new code hooks and does not replace the game's executable
or packed data. Unsupported builds leave the library unavailable and log why.

**Status:** compiled with MSVC x64 and tested on synthetic wheel blocks. The build
guards were compared with a local copy of the target executable. Integrated game
behavior, saves and multiplayer synchronization are still unverified. These are
not runtime-acceptance tests, and this example is not a general port to newer builds.

## Build and install

From the repository root, with MSVC C++ x64 installed:

```powershell
.\examples\vehicle_wheels\build.bat
```

The script runs the memory-access tests and builds `mod/vehicle_wheels.dll`, with
warnings treated as errors. It needs neither the game nor extracted assets.
Generated binaries stay ignored by Git.

Copy the **contents** of `mod/` into `<Dirt Town>/mods/vehicle_wheels/` and restart
the game. This is the loader's directory beside the game, not the native vehicle
directory under AppData. Requires Mod Loader 2.3.0 or newer with its Luau API
resolved; it does not require the loader's general tick/frame events to be ported.

Copy [steering.luau](steering.luau) beside a native-format vehicle's item TOML and
set `[scripts] step = "steering.luau"`. The example expects a `turn` axis control
and four hubs on a rigid chassis, with the front axle declared first. Remove the
old steering articulation from that vehicle; do not apply both mechanisms.

## API

All three functions run **only inside `step(dt)`** on the game simulating the
calling script's machine. The native step guard enforces that phase and authority.
No machine names, foreign handles or raw pointers are accepted from Luau.

| Function | Result |
|---|---|
| `vehicle.wheel_count()` | Number of physical wheel hubs |
| `vehicle.wheel_steer(index)` | Current heading angle, radians |
| `vehicle.set_wheel_steer(index, radians)` | Set the physical heading angle |

Indices start at **1**, in physical hub order; add one to the corresponding rig
index. Positive angles steer left. The setter rejects out-of-range indices,
non-finite angles and angles outside ±π/2. Callers should use smaller limits and
rate-limit movement to suit their vehicle. [sdk/vehicle_wheels.h](../../sdk/vehicle_wheels.h)
documents the contract for SDK users.

The setter writes heading alone. It does not move a hub, rotate its axle body,
alter rolling rotation, or change suspension, radius, traction or brake fields.
The example applies equal angles to the two front wheels with a 35° limit and
70°/s rate, returning to center when the axis is released. The API also permits
different angles, but the example does not add an Ackermann calculation.

## How this build was mapped

These RVAs are specific to `5c25db8fe242`; they are not portable signatures:

- `0xC2E0E0`: native pickup input update, calling the shared wheel-drive helper
  at `0x346000`.
- `0x34658D` and `0x346596`: the helper writes the same steering angle to its
  first two hubs, one wheel stride apart.
- `Machine + 0xEF8/+0xF00`: wheel block begin/end. A wheel is `0x1A0` bytes and
  its heading field is at `+0xB4`.
- `0x3481F9`: common wheel-contact calculation consumes that heading field.
  This is why the extension affects physical steering rather than only a mesh.
- `0x396C00`: the native `step(dt)` guard used by `machine.lever`. It returns
  the current script's interface, whose `+8` machine pointer is also used by
  the loader's existing `world.info` implementation.

Registration checks the game build id, PE timestamp and image size, plus the
instruction bytes of the step guard, angle writer and contact consumer. Each
call then checks the wheel-block length and index; memory faults are converted
to Lua errors. Native calls that may raise Lua errors are kept outside SEH.

The implementation uses the game's traced wheel field, not a guessed object
layout based on physics-library type names. It never calls the whole pickup
update with a generic machine pointer.

## Validation and limitations

The C++ tests exercise vector boundaries, invalid angles, all hub indices and
isolated writes. They check every other byte of the wheel block, including hub
positions, rear wheels and suspension state. They do not simulate terrain or
execute the native game functions.

For manual validation, spawn a fresh empty vehicle on level ground. Confirm that
the wheels steer in place, the axle stays fixed, wheel rolling still works, and
both forward/reverse and brake release work. Also test save/reload and multiplayer
handover before relying on those paths: a locally changed wheel angle is not by
itself proof that the generic machine streams it to other players.

The loader log should show `wheel API registration: count 1, get 1, set 1` and,
after the first setter call, `first physical wheel steering applied through step(dt)`.
If the extension is absent or refused, the sample script logs one message and
leaves steering disabled. It does not restore an old articulation automatically.

To remove the example, close the game and move its folder outside `mods/`.
Restore the vehicle's former configuration too if it depended on this library.
