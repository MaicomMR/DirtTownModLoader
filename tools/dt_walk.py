r"""Dirt Town walk files (<model>.walk.toml): the surfaces of a model you can walk on and that dirt rests on.

The game checks that a walk file was made for its .mesh: its first line, mesh_hash, is a hash of the .mesh
file. When the .mesh changes and the hash does not, the game says "walk surface: ... was fitted to another
mesh" and the model gets no walk surface. Python 3.8 or newer, nothing to install.

    python dt_walk.py hash hooklift_mytruck.mesh
        prints the hash of a .mesh

    python dt_walk.py rehash hooklift_mytruck.mesh hooklift_mytruck.walk.toml
        puts the mesh's hash into a walk file you made by hand or copied (only that line changes)

    python dt_walk.py check machines
        every .mesh in the folder: is there a walk file, and does its hash match

    python dt_walk.py make hooklift_mytruck.mesh --main body --offset 0,-1.02,0.095 --box wheel_fl,wheel_fr
        a new walk file: columns from the ground to the top of the main part (a height map, merged into as
        few boxes as it can), plus one box for each part in --box. Written next to the mesh as
        hooklift_mytruck.walk.toml (or give --out).

Options for make:
    --main PART         the part to walk on (default body; a trailer's is often frame, a box's tipper)
    --into PART,PART    more parts drawn into the main height map (drawn tandem wheels, for example)
    --box PART,PART     one box each, on body 0 (wheels, a jack leg)
    --boxb PART:N,...   one box each on physics body N (a part that moves on its own, like a tailgate)
    --offset X,Y,Z      the model's mesh_offset from its machine file ([body] mesh_offset); 0,0,0 for trailers
                        and boxes, whose mesh sits in their own coordinates
    --cell S            the height map's cell size in metres (default 0.25; bigger = fewer, coarser boxes)
"""
import os
import struct
import sys


def fnv1a64(data):
    h = 0xcbf29ce484222325
    for x in data:
        h = ((h ^ x) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return "%016x" % h


def mesh_hash(fn):
    return fnv1a64(open(fn, "rb").read())


def rehash(mesh, walk):
    h = mesh_hash(mesh)
    lines = open(walk, encoding="utf-8").read().splitlines()
    for i, line in enumerate(lines):
        if line.startswith("mesh_hash"):
            old = line
            lines[i] = 'mesh_hash = "%s"' % h
            break
    else:
        old = None
        lines.insert(0, 'mesh_hash = "%s"' % h)
    open(walk, "w", encoding="utf-8", newline="\n").write("\n".join(lines) + "\n")
    print("%s: %s -> %s" % (walk, old or "(no hash)", h))


def check(folder):
    bad = 0
    for f in sorted(os.listdir(folder)):
        if not f.endswith(".mesh"):
            continue
        mesh = os.path.join(folder, f)
        walk = mesh[:-5] + ".walk.toml"
        if not os.path.isfile(walk):
            print("no walk file  %s" % f)
            continue
        want = mesh_hash(mesh)
        have = None
        for line in open(walk, encoding="utf-8"):
            if line.startswith("mesh_hash"):
                have = line.split('"')[1] if '"' in line else None
                break
        ok = have == want
        bad += not ok
        print("%s  %s" % ("ok           " if ok else "WRONG HASH   ", f) + ("" if ok else "  (python dt_walk.py rehash %s %s)" % (mesh, walk)))
    return bad


# ------------------------------------------------------------------------------------------ make
def part_points(fn):
    """triangles of every part in model coordinates: {part: [(a, b, c), ...]}"""
    d = open(fn, "rb").read()
    magic, ver, nparts, nranges, nverts, nidx = struct.unpack_from("<4sIIIII", d, 0)
    if magic != b"DIGM":
        sys.exit("%s is not a Dirt Town .mesh" % fn)
    p, parts = 24, []
    for _ in range(nparts):
        name = d[p:p + 32].split(b"\0")[0].decode()
        piv = struct.unpack_from("<3f", d, p + 36)
        parts.append((name, piv))
        p += 64
    ranges = [struct.unpack_from("<5I", d, p + 20 * i) for i in range(nranges)]
    p += 20 * nranges
    vat = p
    iat = p + 28 * nverts
    out = {}
    for (pi, mat, i0, ic, v0) in ranges:
        if mat == 5:                                  # the cab volume is not a surface
            continue
        name, piv = parts[pi]
        idx = struct.unpack_from("<%dI" % ic, d, iat + 4 * i0)
        pts = []
        for k in idx:
            x, y, z = struct.unpack_from("<3f", d, vat + 28 * (k + v0))
            pts.append((x + piv[0], y + piv[1], z + piv[2]))
        tris = out.setdefault(name, [])
        for t in range(0, len(pts) - 2, 3):
            tris.append((pts[t], pts[t + 1], pts[t + 2]))
    return [n for n, _ in parts], out


def make(mesh, out, main="body", into=(), boxes=(), boxb=(), off=(0.0, 0.0, 0.0), cell=0.25, step=0.02):
    names, tris = part_points(mesh)
    for n in [main, *into, *boxes, *[b for b, _ in boxb]]:
        if n not in names:
            sys.exit("%s has no part %r (it has: %s)" % (mesh, n, ", ".join(names)))
    ground = off[1]
    top = {}
    for n in [main, *into]:
        for a, b, c in tris.get(n, []):
            for i in range(9):                          # sample each triangle, keep the highest point per cell
                u = i / 8
                m = max(1, int(9 * (1 - u)))
                for j in range(m):
                    v = (1 - u) * j / max(1, m - 1) if m > 1 else 0.0
                    x = a[0] + (b[0] - a[0]) * u + (c[0] - a[0]) * v + off[0]
                    y = a[1] + (b[1] - a[1]) * u + (c[1] - a[1]) * v + off[1]
                    z = a[2] + (b[2] - a[2]) * u + (c[2] - a[2]) * v + off[2]
                    k = (int(x // cell), int(z // cell))
                    if y > top.get(k, -1e9):
                        top[k] = y
    q = lambda y: round((y - ground) / step) * step + ground        # flat decks merge into one box
    rows = {}
    for (i, j), y in top.items():
        if y - ground > 0.05:
            rows.setdefault(j, {})[i] = q(y)
    segs = {}
    for j, r in rows.items():
        s = []
        for i in sorted(r):
            if s and s[-1][1] == i - 1 and abs(s[-1][2] - r[i]) < 1e-6:
                s[-1][1] = i
            else:
                s.append([i, i, r[i]])
        segs[j] = [tuple(x) for x in s]
    done, hulls = set(), []
    for j in sorted(segs):
        for s in segs[j]:
            if (j, s) in done:
                continue
            j1 = j
            while s in segs.get(j1 + 1, []):
                j1 += 1
                done.add((j1, s))
            i0, i1, y = s
            hulls.append((main, (i0 * cell, ground, j * cell), ((i1 + 1) * cell, y, (j1 + 1) * cell), 0))

    def bbox(n):
        pts = [tuple(p[k] + off[k] for k in range(3)) for t in tris.get(n, []) for p in t]
        if not pts:
            return None
        return tuple(min(p[k] for p in pts) for k in range(3)), tuple(max(p[k] for p in pts) for k in range(3))
    for n in boxes:
        bb = bbox(n)
        if bb:
            hulls.append((n, (bb[0][0], ground, bb[0][2]), bb[1], 0))
    for n, body in boxb:
        bb = bbox(n)
        if bb:
            hulls.append((n, bb[0], bb[1], body))

    lines = ['mesh_hash = "%s"' % mesh_hash(mesh)]
    for n, lo, hi, body in hulls:
        c = [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
        lines += ["[[hull]]", "body = %d" % body, 'part = "%s"' % n,
                  "points = [" + ", ".join("%.3f, %.3f, %.3f" % v for v in c) + "]"]
    open(out, "w", encoding="utf-8", newline="\n").write("\n".join(lines) + "\n")
    print("wrote %s: %d boxes" % (out, len(hulls)))


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ("hash", "rehash", "check", "make"):
        print(__doc__)
        sys.exit(1)
    if a[0] == "hash":
        for f in a[1:]:
            print("%s  %s" % (mesh_hash(f), f))
    elif a[0] == "rehash":
        if len(a) != 3:
            sys.exit("usage: python dt_walk.py rehash <model.mesh> <model.walk.toml>")
        rehash(a[1], a[2])
    elif a[0] == "check":
        sys.exit(1 if check(a[1] if len(a) > 1 else ".") else 0)
    else:
        opt = lambda k, d: a[a.index(k) + 1] if k in a else d
        lst = lambda k: [p for p in opt(k, "").split(",") if p]
        mesh = a[1]
        out = opt("--out", mesh[:-5] + ".walk.toml" if mesh.endswith(".mesh") else mesh + ".walk.toml")
        make(mesh, out, main=opt("--main", "body"), into=lst("--into"), boxes=lst("--box"),
             boxb=[(p.split(":")[0], int(p.split(":")[1])) for p in lst("--boxb")],
             off=tuple(float(x) for x in opt("--offset", "0,0,0").split(",")), cell=float(opt("--cell", "0.25")))


if __name__ == "__main__":
    main()
