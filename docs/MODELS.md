# Models: .mesh files

Dirt Town's 3D models are `.mesh` files (the format calls itself DIGM). There are no textures: every vertex has a
colour, and the game's light and paint do the rest. That keeps modelling simple: shapes and colours.

This page covers the format, the parts the game moves, and a Blender workflow with
[`tools/dt_mesh.py`](../tools/dt_mesh.py) and [`tools/dt_walk.py`](../tools/dt_walk.py).

## Contents

1. [The quick way](#1-the-quick-way)
2. [Coordinates and scale](#2-coordinates-and-scale)
3. [Parts](#3-parts)
4. [Colours and materials](#4-colours-and-materials)
5. [Blender, step by step](#5-blender-step-by-step)
6. [Walk files](#6-walk-files)
7. [Common problems](#7-common-problems)
8. [The format, byte by byte](#8-the-format-byte-by-byte)

## 1. The quick way

```
python dt_files.py get machines/hooklift.mesh                      the stock model, to start from
python dt_mesh.py info game_files\machines\hooklift.mesh           its parts, pivots and colours
python dt_mesh.py toobj game_files\machines\hooklift.mesh hooklift.obj      open it in Blender
    ... model your truck in Blender, export it as my_truck.obj ...
python dt_mesh.py obj my_truck.obj hooklift_mytruck.mesh --like game_files\machines\hooklift.mesh
python dt_walk.py make hooklift_mytruck.mesh --offset 0,-1.02,0.095 --box wheel_fl,wheel_fr,wheel_ml,wheel_mr,wheel_rl,wheel_rr
```

Then put `hooklift_mytruck.mesh` and `hooklift_mytruck.walk.toml` in your mod's `machines\` folder and point your
machine file at it:

```toml
[mesh]
file = "hooklift_mytruck.mesh"
```

## 2. Coordinates and scale

- **Metres**, real size. The stock hook truck's tyres have a radius of 0.54 m. Put a stock model next to yours in
  Blender to check the size.
- **Axes:** `x` = the machine's **left**, `y` = **up**, `z` = **forward**. The ground is `y = 0`, the model is
  centred on `x = 0`.
- The machine file's `[body] mesh_offset` moves the model against the physics body. Keep the stock value when your
  model sits like the stock one; the axle positions in `[wheels]` must line up with your wheels.

## 3. Parts

A model is made of **parts**, each with a name. The game finds parts by name and moves them: wheels turn and
steer, the hook arm slides, the tailgate swings. Everything that does not move can go in `body`.

Each part has a **pivot**: the point it turns about. A wheel's pivot is the centre of the wheel. A tailgate's is its
hinge. The geometry is stored relative to the pivot.

**Use the part names of your class.** `dt_mesh.py info` on the stock model lists them. The hook truck's:

```
body  leg  lock  ram_barrel_l  ram_barrel_r  ram_rod_l  ram_rod_r  slide  tip_frame
wheel_fl  wheel_fr  wheel_ml  wheel_mr  wheel_rl  wheel_rr  wiper_l  wiper_l_axis  wiper_r  wiper_r_axis
```

`fl` is front left, `mr` middle right, and so on. Left is `+x`.

The tractor and trailer models are not in the game's data. Heavy Haul's models have the parts the game needs, so
use them with `--like`:

| class | parts the game uses |
|---|---|
| `tractor` | `body`, `wheel_fl`, `wheel_fr`, `wheel_rl`, `wheel_rr`, `front_axle`, `fender_fl`, `fender_fr`, `wiper`, `wiper_axis`, `lower_link_l`, `lower_link_r`, `lift_arms`, `lift_rod_l`, `lift_rod_r`, `top_link` |
| `bale_trailer` | `frame`, `jack_leg`, `wheel_fl`, `wheel_fr`, `wheel_rl`, `wheel_rr` |
| `tipper` (dump body) | `tipper`, `tailgate`, `tailgate_lip`, `chain_link` |

**Extra parts the loader moves** on mod machines (put them in your model and they work):

| part | what moves it |
|---|---|
| `hh_steer` | the steering wheel, turns with the front wheels |
| `hh_needle_rpm`, `hh_needle_speed` | gauge needles |
| `hh_stage1` .. `hh_stage9` | telescopic hoist stages, spread between the rams `ram_barrel_l` and `ram_rod_l` (Long-hood dump truck) |
| `tandem_fl`, `tandem_fr`, `tandem_rl`, `tandem_rr` | on a tractor: drawn tandem wheels that turn with the physics rear wheels (Long-hood tractor) |

**Pivots with dt_mesh.py:** with `--like`, every part that has the same name as a part of the stock model gets
the stock pivot and parent. Parts the stock model has and your OBJ does not are written empty, so the game still
finds them. Your own new parts get their pivot at the origin, and wheels (`wheel*`, `tandem*`) at their centre.
Set any pivot by hand with `--pivot tailgate=0,1.12,-2.57`.

## 4. Colours and materials

Every vertex has a colour (RGB). Every part's triangles also have a **material** number, which tells the game how
to draw them:

| material | what it is |
|---|---|
| `10` | the vertex colour as it is. **Use this for almost everything.** The hook truck is 10 except its mirror |
| `11` | mirror. Only the mirror glass |
| `5` | glass (the game's own name for it; we called it "cab volume" before). On stock cabs it is one closed box around the inside of the cab: not drawn as a window, and it keeps rain and snow out of the cab |
| `0` to `4`, `6` to `9` | the game's own shaded surfaces: 0 paint (coloured by the paint shop), 1 trim, 2 rubber, 3 steel, 4 dark, 6 lamp, 7 beacon, 8 bark, 9 leaf. Copy them from a stock model only if you need that look |

These are the game's names for the 12 material slots. The game's own mod format picks a slot by a GLB material of
that name (`paint`, `steel`, `glass` ...), but a mod's GLB may not use 8 (bark) or 9 (leaf).

Windows: the stock trucks use opaque dark glass (material 10, a dark blue-grey like `#25323d`), drawn one-sided, so
you see out from inside.

With `dt_mesh.py obj` the colour comes from, in this order:

1. vertex colours in the OBJ (Blender's export option **Colors**, when you painted vertex colours), else
2. a colour in the material's name: a material called `red_ce1d21` gives `#ce1d21`, else
3. the material's base colour (`Kd` in the `.mtl`). Blender writes linear colours there; if they look too dark in
   the game, add `--linear-colours`

And the material number from the material's name: `mirror` in it gives 11, `glass` or `cab_volume` gives 5, `mat3` gives 3,
anything else 10.

## 5. Blender, step by step

Any 3D program that exports OBJ works. In Blender 4.x:

1. **Start from the stock model.** `python dt_mesh.py toobj game_files\machines\hooklift.mesh hooklift.obj`, then
   in Blender File > Import > Wavefront (.obj) with the default axes (Forward -Z, Up Y). Every part comes in as its
   own object with its stock name. Use it for size and part positions, or change it.
2. **Model facing Blender's -Y.** The Front view (numpad 1) looks at the machine's front. The ground is Blender's
   `Z = 0`. The machine's left side is Blender's `+X`.
3. **One object per part**, named exactly like the part (`body`, `wheel_fl`, ...). Join everything that does not
   move into `body`.
4. **Normals outward.** The game draws one side of each triangle only. In Blender: Overlays > Face Orientation, all
   blue from outside. Fix red faces with Mesh > Normals > Recalculate Outside.
5. **Colours:** one material per colour, named with its hex code (`paint_e8a317`, `tyre_1f2023`), or paint vertex
   colours.
6. **Export:** File > Export > Wavefront (.obj). Forward -Z, Up Y (the defaults), Apply Modifiers on, Normals on,
   Materials on, Colors on if you painted vertex colours. Object Groups off.
7. **Convert:** `python dt_mesh.py obj my_truck.obj hooklift_mytruck.mesh --like game_files\machines\hooklift.mesh`
   If your model came out backwards, add `--turn`. If it is in centimetres, `--scale 0.01`.
8. **Check it:** `python dt_mesh.py info hooklift_mytruck.mesh`. Look at the sizes: a hook truck is about 3 m wide
   and 9 m long.
9. **Walk file** (next section), then test in the game.

Keep the triangle count near the game's: the stock hook truck has about 113 000 triangles on public 9b728dc85f75
(0.2.0's has 96 parts and about 387 000, with its cab inside). Small parts (bolts,
lettering) cost the most for the least.

## 6. Walk files

`<model>.walk.toml` holds boxes: the surfaces the player stands on and that dirt and loads rest on. Its first line
is a hash of the `.mesh` it was made for:

```toml
mesh_hash = "c6407cad0963ba97"
[[hull]]
body = 0                     # which physics body (0 = the main one; moving parts like a tailgate have their own)
part = "body"
points = [ ... ]             # the corners, in body coordinates (mesh + mesh_offset)
```

**When the model changes, the hash must change too.** Otherwise the game says *walk surface: ... was fitted to
another mesh* and the model has no walk surface at all.

```
python dt_walk.py make hooklift_mytruck.mesh --offset 0,-1.02,0.095 --box wheel_fl,wheel_fr   a new walk file
python dt_walk.py rehash hooklift_mytruck.mesh hooklift_mytruck.walk.toml                      only fix its hash
python dt_walk.py check mods\my_truck\machines                                                 check every model
```

- `make` builds a height map of the `--main` part (default `body`; a trailer's is often `frame`, a dump body's
  `tipper`) and merges it into boxes. `--offset` is the model's `mesh_offset` from its machine file (`0,0,0` for
  trailers and boxes). `--box` adds one box per part (wheels). `--boxb tailgate:1` puts a part on its own physics
  body.
- A walk file you tuned by hand: after a model change run only `rehash`.
- Run `check` before you pack a release.
- No walk file at all is allowed (some stock machines have none): then nothing stands on the model.

## 7. Common problems

| you see | cause |
|---|---|
| see-through faces, a window that is red or missing | triangles facing inward. Recalculate normals outside, check Face Orientation |
| wheels turn around the wrong point, or fly off | a wheel's pivot is not at its centre: use `--like`, or `--pivot wheel_fl=x,y,z` |
| a part does not move | its name is not the one the class uses (`wheel_FL`, `Wheel.001`): rename the object |
| the model is backwards | export with Forward -Z, or convert with `--turn` |
| the model is 100 times too big | the scene is in centimetres: `--scale 0.01` |
| colours too dark | Blender's linear colours: `--linear-colours`, or name materials with hex codes |
| you fall through the deck, dirt falls through the bed | the walk file's hash is old (`dt_walk.py check`), or there is no walk file |
| a trailer's wheels show their back face on one side | `bale_trailer` turns one side's wheels around: make wheels that look the same from both faces |

## 8. The format, byte by byte

Little-endian. For anyone writing their own exporter; `dt_mesh.py` is the reference.

```
header, 24 bytes
  char[4]  magic        "DIGM"
  u32      version      2 (4 on some stock models: paint groups at the end)
  u32      parts
  u32      ranges
  u32      vertices
  u32      indices      (3 per triangle)

parts, 64 bytes each
  char[32] name         zero-padded
  i32      parent       -1 = none
  f32[3]   pivot        model coordinates
  f32[4]   rotation     quaternion x, y, z, w (0, 0, 0, 1 = none)

ranges, 20 bytes each   (one per part and material)
  u32      part
  u32      material
  u32      first index
  u32      index count
  u32      vertex base  (added to every index of the range)

vertices, 28 bytes each
  f32[3]   position     relative to the part's pivot
  f32[3]   normal       unit length
  u8[4]    colour       r, g, b, a (a = 255)

indices: u32 each, triangles wound counter-clockwise seen from outside

version 4 only, after the indices:
  u32 count, then count x char[32] group names, then one i32 group per range (the paint shop's groups)
```

The game reads version 2 for every class; write version 2.
