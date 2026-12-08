r"""Dirt Town .mesh files (DIGM): look inside one, or make one from an OBJ exported by Blender.

Python 3.8 or newer, nothing to install.

    python dt_mesh.py info game_files\machines\hooklift.mesh
        parts (the names the game moves), their pivots, size, materials, colours

    python dt_mesh.py obj my_truck.obj hooklift_mytruck.mesh --like game_files\machines\hooklift.mesh
        an OBJ into a .mesh. --like takes the part list, pivots and parents from a stock model of the
        same class, so wheel_fl turns about its axle like the game's. Parts of the stock model that
        your OBJ does not have are written empty, so the game still finds every name it asks for.

    python dt_mesh.py toobj game_files\machines\hooklift.mesh hooklift.obj
        a .mesh out to OBJ + MTL, to open the game's own model in Blender as a reference or start

Options for obj:
    --like FILE.mesh        copy part order, pivots and parents from this model (recommended)
    --pivot NAME=X,Y,Z      the pivot of one part, in game coordinates (can be given many times)
    --scale S               multiply every position (Blender in centimetres: --scale 0.01)
    --turn                  turn the model 180 degrees (it came out facing backwards)
    --linear-colours        the MTL colours are linear (Blender's base colour): convert them to sRGB

How the OBJ maps to the game (see docs/MODELS.md):
    - every object (o) or group (g) is a part, by its name: body, wheel_fl, wheel_fr, ...
    - game axes: x = the machine's left, y = up, z = forward, in metres, ground at y = 0. A model that
      faces Blender's -Y (the Front view looks at its front), exported with Blender's default OBJ axes
      (Forward -Z, Up Y), comes out right.
    - colour: vertex colours when the OBJ has them (Blender's export option "Colors"), else a material
      called like "red_ce1d21" (6 hex digits) is that colour, else the MTL's Kd
    - material: a material name with "mirror" is the game's mirror (11), "glass" (or "cab_volume") the
      game's glass slot, the closed cab box that keeps rain out (5), "mat3" (any number) that game material, everything else 10
      (plain colour, what you want almost everywhere)
"""
import math
import os
import re
import struct
import sys
from collections import Counter, OrderedDict

HEAD = struct.Struct("<4sIIIII")
PART = struct.Struct("<32si7f")
RANGE = struct.Struct("<5I")
VERT = struct.Struct("<3f3f4B")


# ------------------------------------------------------------------------------------------ reading
def load(fn):
    d = open(fn, "rb").read()
    magic, ver, nparts, nranges, nverts, nidx = HEAD.unpack_from(d, 0)
    if magic != b"DIGM":
        sys.exit("%s is not a Dirt Town .mesh" % fn)
    p = HEAD.size
    parts = []
    for _ in range(nparts):
        name, parent, *f = PART.unpack_from(d, p)
        parts.append(dict(name=name.split(b"\0")[0].decode(), parent=parent, pivot=tuple(f[:3]), quat=tuple(f[3:])))
        p += PART.size
    ranges = [RANGE.unpack_from(d, p + RANGE.size * i) for i in range(nranges)]
    p += RANGE.size * nranges
    verts_at = p
    p += VERT.size * nverts
    idx = struct.unpack_from("<%dI" % nidx, d, p)
    return dict(version=ver, parts=parts, ranges=ranges, nverts=nverts, verts_at=verts_at, idx=idx, data=d,
                tail=len(d) - p - 4 * nidx)


def info(fn):
    m = load(fn)
    d, at = m["data"], m["verts_at"]
    print("%s: version %d, %d parts, %d ranges, %d vertices, %d triangles%s" % (
        fn, m["version"], len(m["parts"]), len(m["ranges"]), m["nverts"], len(m["idx"]) // 3,
        ", %d bytes of paint groups after the triangles" % m["tail"] if m["tail"] else ""))
    tris, box, mats, cols = Counter(), {}, Counter(), Counter()
    for (pi, mat, i0, ic, v0) in m["ranges"]:
        tris[pi] += ic // 3
        mats[mat] += ic // 3
        piv = m["parts"][pi]["pivot"]
        for k in range(i0, i0 + ic, max(1, ic // 400)):          # a sample is enough for sizes and colours
            x, y, z, _, _, _, r, g, b, _ = VERT.unpack_from(d, at + VERT.size * (m["idx"][k] + v0))
            q = (x + piv[0], y + piv[1], z + piv[2])
            lo, hi = box.get(pi, (q, q))
            box[pi] = (tuple(map(min, lo, q)), tuple(map(max, hi, q)))
            if mat == 10:
                cols["#%02x%02x%02x" % (r, g, b)] += 1
    print("  #  part                         parent  pivot (x, y, z)            triangles  size (from the sample)")
    for i, pt in enumerate(m["parts"]):
        size = ""
        if i in box:
            lo, hi = box[i]
            size = "x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f" % (lo[0], hi[0], lo[1], hi[1], lo[2], hi[2])
        print("  %-2d %-28s %6d  (%6.3f, %6.3f, %6.3f)  %9d  %s" % (i, pt["name"], pt["parent"], *pt["pivot"], tris[i], size))
    print("  materials (triangles):", ", ".join("%d: %d" % kv for kv in sorted(mats.items())))
    if cols:
        print("  most used colours on material 10:", ", ".join(c for c, _ in cols.most_common(10)))


# ------------------------------------------------------------------------------------------ OBJ out
def mesh_to_obj(src, dst):
    """every part as an object, in model coordinates; one material per colour (named by its hex, plus the
    game material when it is not 10), so the file comes back through `obj` the same"""
    m = load(src)
    d, at = m["data"], m["verts_at"]
    mtl_name = os.path.splitext(os.path.basename(dst))[0] + ".mtl"
    out = ["# from %s" % os.path.basename(src), "mtllib %s" % mtl_name]
    colours, nv = OrderedDict(), 0
    for pi, p in enumerate(m["parts"]):
        piv = p["pivot"]
        faces = []
        for (rp, mat, i0, ic, v0) in m["ranges"]:
            if rp != pi:
                continue
            for t in range(i0, i0 + ic, 3):
                tri = []
                for k in range(3):
                    x, y, z, nx, ny, nz, r, g, b, _ = VERT.unpack_from(d, at + VERT.size * (m["idx"][t + k] + v0))
                    tri.append(((x + piv[0], y + piv[1], z + piv[2]), (nx, ny, nz), (r, g, b)))
                r, g, b = tri[0][2]
                name = "c_%02x%02x%02x" % (r, g, b) + ("" if mat == 10 else ("_mirror" if mat == 11 else
                                                                            "_glass" if mat == 5 else "_mat%d" % mat))
                colours[name] = (r, g, b)
                faces.append((name, tri))
        out.append("o %s" % p["name"])
        cur = None
        for name, tri in faces:
            if name != cur:
                out.append("usemtl %s" % name); cur = name
            for (q, n, c) in tri:
                out.append("v %.5f %.5f %.5f %.4f %.4f %.4f" % (q + tuple(x / 255 for x in c)))
                out.append("vn %.4f %.4f %.4f" % n)
            out.append("f %d//%d %d//%d %d//%d" % (nv + 1, nv + 1, nv + 2, nv + 2, nv + 3, nv + 3))
            nv += 3
    open(dst, "w", newline="\n").write("\n".join(out) + "\n")
    mtl = []
    for name, (r, g, b) in colours.items():
        mtl += ["newmtl %s" % name, "Kd %.4f %.4f %.4f" % (r / 255, g / 255, b / 255), ""]
    open(os.path.join(os.path.dirname(os.path.abspath(dst)), mtl_name), "w", newline="\n").write("\n".join(mtl))
    print("wrote %s and %s: %d parts, %d triangles" % (dst, mtl_name, len(m["parts"]), nv // 3))
    print("in Blender: File > Import > Wavefront (.obj) with Forward -Z, Up Y (the defaults)")


# ------------------------------------------------------------------------------------------ OBJ in
def srgb(c):
    c = max(0.0, min(1.0, c))
    return 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055


def read_mtl(fn, linear):
    out, cur = {}, None
    if not os.path.isfile(fn):
        return out
    for line in open(fn, encoding="utf-8", errors="replace"):
        w = line.split()
        if not w:
            continue
        if w[0] == "newmtl":
            cur = " ".join(w[1:])
        elif w[0] == "Kd" and cur is not None:
            rgb = [float(x) for x in w[1:4]]
            if linear:
                rgb = [srgb(c) for c in rgb]
            out[cur] = tuple(int(round(max(0, min(1, c)) * 255)) for c in rgb)
    return out


def material_of(name):
    n = name.lower()
    if "mirror" in n:
        return 11
    if "cab_volume" in n or "glass" in n:            # slot 5, the game's "glass" (older files: cab_volume)
        return 5
    m = re.search(r"mat(\d+)", n)
    return int(m.group(1)) if m else 10


def colour_of(name, mtl):
    m = re.search(r"([0-9a-fA-F]{6})(?![0-9a-fA-F])", name)
    if m:
        h = m.group(1)
        return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))
    return mtl.get(name, (200, 200, 200))


def read_obj(fn, scale, turn, linear):
    V, N, VC = [], [], []
    parts = OrderedDict()               # part -> list of (material name, [(v, n) * 3])
    mtl, cur_part, cur_mat = {}, "body", ""
    base = os.path.dirname(os.path.abspath(fn))
    text = open(fn, encoding="utf-8", errors="replace").read().splitlines()
    part_key = "o" if any(t.startswith("o ") for t in text) else "g"     # objects win over Blender's object groups
    for line in text:
        w = line.split()
        if not w:
            continue
        k = w[0]
        if k == "v":
            x, y, z = (float(t) * scale for t in w[1:4])
            V.append((-x, y, -z) if turn else (x, y, z))
            VC.append(tuple(int(round(max(0.0, min(1.0, float(t))) * 255)) for t in w[4:7]) if len(w) >= 7 else None)
        elif k == "vn":
            x, y, z = (float(t) for t in w[1:4])
            N.append((-x, y, -z) if turn else (x, y, z))
        elif k == "mtllib":
            mtl.update(read_mtl(os.path.join(base, " ".join(w[1:])), linear))
        elif k == part_key and len(w) > 1:
            cur_part = w[1]
        elif k == "usemtl":
            cur_mat = " ".join(w[1:])
        elif k == "f":
            corners = []
            for t in w[1:]:
                s = t.split("/")
                vi = int(s[0]); vi = vi - 1 if vi > 0 else len(V) + vi
                ni = None
                if len(s) > 2 and s[2]:
                    ni = int(s[2]); ni = ni - 1 if ni > 0 else len(N) + ni
                corners.append((vi, ni))
            for j in range(1, len(corners) - 1):          # a fan: Blender's faces are convex
                parts.setdefault(cur_part, []).append((cur_mat, (corners[0], corners[j], corners[j + 1])))
    return V, N, VC, parts, mtl


def face_normal(a, b, c):
    u = [b[i] - a[i] for i in range(3)]
    v = [c[i] - a[i] for i in range(3)]
    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    ln = math.sqrt(sum(x * x for x in n))
    return tuple(x / ln for x in n) if ln > 1e-12 else (0.0, 1.0, 0.0)


def norm(n):
    ln = math.sqrt(sum(x * x for x in n))
    return tuple(x / ln for x in n) if ln > 1e-12 else (0.0, 1.0, 0.0)


def obj_to_mesh(src, dst, like=None, pivots=None, scale=1.0, turn=False, linear=False):
    V, N, VC, parts, mtl = read_obj(src, scale, turn, linear)
    if not parts:
        sys.exit("%s has no faces" % src)

    # the part list: the stock model's first (same order, pivots, parents), then the OBJ's own parts
    plist = []
    if like:
        for p in load(like)["parts"]:
            plist.append(dict(name=p["name"], parent=p["parent"], pivot=p["pivot"], quat=p["quat"]))
    known = {p["name"] for p in plist}
    for name, faces in parts.items():
        if name in known:
            continue
        pts = [V[c[0]] for _, tri in faces for c in tri]
        lo = [min(p[i] for p in pts) for i in range(3)]
        hi = [max(p[i] for p in pts) for i in range(3)]
        centre = tuple((lo[i] + hi[i]) / 2 for i in range(3))
        spins = name.startswith(("wheel", "tandem", "hh_tandem"))
        plist.append(dict(name=name, parent=-1, pivot=centre if spins else (0.0, 0.0, 0.0), quat=(0.0, 0.0, 0.0, 1.0)))
    for name, xyz in (pivots or {}).items():
        for p in plist:
            if p["name"] == name:
                p["pivot"] = xyz
    for p in plist:
        if len(p["name"].encode()) > 31:
            sys.exit("part name %r is longer than 31 characters" % p["name"])
    if like and any(p["quat"] != (0.0, 0.0, 0.0, 1.0) for p in plist):
        print("note: the stock model has turned parts; your geometry is written unturned, relative to the pivot")

    vbuf, ibuf, ranges = bytearray(), bytearray(), []
    nverts = nidx = ntris = 0
    for pi, p in enumerate(plist):
        faces = parts.get(p["name"], [])
        by_mat = OrderedDict()
        for mname, tri in faces:
            by_mat.setdefault(material_of(mname), []).append((mname, tri))
        for mat, items in sorted(by_mat.items()):
            weld, local = {}, []
            for mname, tri in items:
                col = colour_of(mname, mtl)
                pos = [V[c[0]] for c in tri]
                fn_ = face_normal(*pos)
                for (vi, ni), q in zip(tri, pos):
                    n = norm(N[ni]) if ni is not None and ni < len(N) else fn_
                    vc = VC[vi] or col
                    rel = tuple(round(q[i] - p["pivot"][i], 5) for i in range(3))
                    key = (rel, tuple(round(x, 3) for x in n), vc)
                    if key not in weld:
                        weld[key] = len(weld)
                        vbuf += VERT.pack(*rel, *n, *vc, 255)
                    local.append(weld[key])
            ranges.append((pi, mat, nidx, len(local), nverts))
            ibuf += struct.pack("<%dI" % len(local), *local)
            nverts += len(weld); nidx += len(local); ntris += len(local) // 3

    out = bytearray(HEAD.pack(b"DIGM", 2, len(plist), len(ranges), nverts, nidx))
    for p in plist:
        out += PART.pack(p["name"].encode().ljust(32, b"\0"), int(p["parent"]), *p["pivot"], *p["quat"])
    for r in ranges:
        out += RANGE.pack(*r)
    out += vbuf + ibuf
    open(dst, "wb").write(out)

    print("wrote %s: %d parts, %d triangles, %d vertices, %d bytes" % (dst, len(plist), ntris, nverts, len(out)))
    if like:
        empty = [p["name"] for p in plist if p["name"] not in parts]
        if empty:
            print("parts of the stock model your OBJ does not have (written empty): " + ", ".join(empty))
    extra = [n for n in parts if like and n not in {p["name"] for p in load(like)["parts"]}]
    if extra:
        print("your own parts (pivot at the origin, wheels at their centre): " + ", ".join(extra))
    print("next: make its walk file, python dt_walk.py make %s" % dst)


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ("info", "obj", "toobj"):
        print(__doc__)
        sys.exit(1)
    if a[0] == "info":
        for f in a[1:]:
            info(f)
        return
    if a[0] == "toobj":
        if len(a) != 3:
            sys.exit("usage: python dt_mesh.py toobj <in.mesh> <out.obj>")
        mesh_to_obj(a[1], a[2])
        return
    opts = dict(like=None, pivots={}, scale=1.0, turn=False, linear=False)
    pos, i = [], 1
    while i < len(a):
        t = a[i]
        if t == "--like":
            opts["like"] = a[i + 1]; i += 2
        elif t == "--pivot":
            name, xyz = a[i + 1].split("=", 1)
            opts["pivots"][name] = tuple(float(x) for x in xyz.split(","))
            i += 2
        elif t == "--scale":
            opts["scale"] = float(a[i + 1]); i += 2
        elif t == "--turn":
            opts["turn"] = True; i += 1
        elif t in ("--linear-colours", "--linear-colors"):
            opts["linear"] = True; i += 1
        else:
            pos.append(t); i += 1
    if len(pos) != 2:
        sys.exit("usage: python dt_mesh.py obj <in.obj> <out.mesh> [--like stock.mesh] [options]")
    obj_to_mesh(pos[0], pos[1], **opts)


if __name__ == "__main__":
    main()
