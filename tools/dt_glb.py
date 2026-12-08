r"""A Dirt Town .mesh (ours, made for the mod loader, or the game's own) out to a GLB in the shape the game's
official mod format wants, so the game's own packer (tools/mod_build.py in the official mods zip) makes the
.mesh an official mod uses. The .mesh format is the same one both ways (DIGM version 2, the same material
slots); what changes is how the parts are bound: in an official mod a [[body]] mesh names the node that draws
it, and one wheel node, at the root and unturned, is drawn at every wheel.

Python 3.8 or newer, nothing to install.

    python dt_glb.py my_trailer.mesh my_trailer.glb --wheel wheel_fl --drop "wheel_??" --drop "lash_*"
    python mod_build.py my_mod_folder          (the game's packer: GLB -> .mesh, with the game's checks)

Options (each can be given many times, applied in this order):
    --drop PATTERN          leave out parts whose name matches (fnmatch: * ? [..]); their children too
    --merge NEW=A,B,C       parts A, B, C into one part NEW (where A stands), e.g. a ram's stages
    --parent CHILD=PARENT   hang CHILD from PARENT, keeping where it stands in the model
    --rename OLD=NEW        a part's new name (a [[body]] mesh, a cylinder's barrel, ...)
    --wheel PART[=NAME]     PART is the wheel: made a root node, unturned, nothing under it, named NAME
                            (default "wheel"); it must be built as the LEFT wheel stands (outer face +x)
    --node NAME=PARENT@X,Y,Z  an empty node at model point X,Y,Z under PARENT (a link's or cylinder's pin)
    --keep-empty            keep parts with no triangles (left out by default unless something hangs under them)

What the game's packer checks (and refuses): no textures, unique node names up to 31 bytes, at most 1024 parts
and 2048 primitives (256 and 1024 before game 0.2.0), no node scale, every node within 20 m of its parent, every closed piece wound outward.
"""
import fnmatch
import json
import math
import struct
import sys

HEAD = struct.Struct("<4sIIIII")
PART = struct.Struct("<32si7f")
RANGE = struct.Struct("<5I")
VERT = struct.Struct("<3f3f4B")

# The game's material slots, by number (the official packer's list; 8 and 9 are the trees').
SLOTS = ["paint", "trim", "rubber", "steel", "dark", "glass", "lamp", "beacon", "bark", "leaf", "baked", "mirror"]


# ------------------------------------------------------------------------------------------ maths
def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def qconj(q):
    return (-q[0], -q[1], -q[2], q[3])


def qrot(q, v):
    x, y, z, w = q
    tx = 2 * (y * v[2] - z * v[1])
    ty = 2 * (z * v[0] - x * v[2])
    tz = 2 * (x * v[1] - y * v[0])
    return (v[0] + w * tx + (y * tz - z * ty),
            v[1] + w * ty + (z * tx - x * tz),
            v[2] + w * tz + (x * ty - y * tx))


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


IDENT = (0.0, 0.0, 0.0, 1.0)


# ------------------------------------------------------------------------------------------ the model
class Part:
    def __init__(self, name, parent, t, q):
        self.name, self.parent, self.t, self.q = name, parent, tuple(t), tuple(q)
        self.prims = []            # (slot, [(pos, nrm, rgba)], [i, ...]) in the part's own frame


class Model:
    def __init__(self, fn):
        d = open(fn, "rb").read()
        magic, ver, nparts, nranges, nverts, nidx = HEAD.unpack_from(d, 0)
        if magic != b"DIGM":
            sys.exit("%s is not a Dirt Town .mesh" % fn)
        p = HEAD.size
        raw = []
        for _ in range(nparts):
            name, parent, *f = PART.unpack_from(d, p)
            raw.append((name.split(b"\0")[0].decode(), parent, f[:3], f[3:]))
            p += PART.size
        ranges = [RANGE.unpack_from(d, p + RANGE.size * i) for i in range(nranges)]
        p += RANGE.size * nranges
        vat = p
        p += VERT.size * nverts
        idx = struct.unpack_from("<%dI" % nidx, d, p)
        self.parts = [Part(n, None, t, q) for n, _, t, q in raw]
        for (n, par, _, _), pt in zip(raw, self.parts):
            pt.parent = self.parts[par] if par >= 0 else None
        for (pi, mat, i0, ic, v0) in ranges:
            ii = idx[i0:i0 + ic]
            if not ii:
                continue
            lo, hi = min(ii), max(ii)
            verts = []
            for k in range(lo, hi + 1):
                x, y, z, nx, ny, nz, r, g, b, a = VERT.unpack_from(d, vat + VERT.size * (v0 + k))
                verts.append(((x, y, z), (nx, ny, nz), (r, g, b, a)))
            self.parts[pi].prims.append((mat, verts, [i - lo for i in ii]))

    # -- lookups
    def get(self, name):
        for p in self.parts:
            if p.name == name:
                return p
        sys.exit("no part %r in the model (parts: %s)" % (name, ", ".join(p.name for p in self.parts)))

    def world(self, p):
        """(t, q) of the part in the model's frame"""
        t, q = p.t, p.q
        while p.parent is not None:
            p = p.parent
            t = add(qrot(p.q, t), p.t)
            q = qmul(p.q, q)
        return t, q

    def children(self, p):
        return [c for c in self.parts if c.parent is p]

    # -- operations
    def drop(self, pattern):
        gone = {p for p in self.parts if fnmatch.fnmatchcase(p.name, pattern)}
        if not gone:
            print("  --drop %s: no part matches" % pattern)
        changed = True
        while changed:
            changed = False
            for p in self.parts:
                if p not in gone and p.parent in gone:
                    gone.add(p); changed = True
        self.parts = [p for p in self.parts if p not in gone]

    def reparent(self, child, parent):
        c = self.get(child)
        np_ = self.get(parent) if parent else None
        wt, wq = self.world(c)
        if np_ is None:
            c.t, c.q = wt, wq
        else:
            pt, pq = self.world(np_)
            iq = qconj(pq)
            c.t, c.q = qrot(iq, sub(wt, pt)), qmul(iq, wq)
        c.parent = np_

    def move_geometry(self, src, dst):
        """src's triangles into dst's frame"""
        st, sq = self.world(src)
        dt, dq = self.world(dst)
        idq = qconj(dq)
        for slot, verts, ii in src.prims:
            nv = []
            for pos, nrm, col in verts:
                w = add(qrot(sq, pos), st)
                nv.append((qrot(idq, sub(w, dt)), qrot(idq, qrot(sq, nrm)), col))
            dst.prims.append((slot, nv, ii))
        src.prims = []

    def merge(self, new, names):
        first = self.get(names[0])
        for n in names[1:]:
            p = self.get(n)
            self.move_geometry(p, first)
            for c in self.children(p):
                self.reparent(c.name, first.name)
            self.parts.remove(p)
        first.name = new

    def rename(self, old, new):
        self.get(old).name = new

    def make_wheel(self, part, name):
        w = self.get(part)
        for c in self.children(w):
            self.reparent(c.name, w.parent.name if w.parent else None)
        wt, wq = self.world(w)
        if any(abs(a - b) > 1e-4 for a, b in zip(wq, IDENT)):
            # bake the turn into the vertices, about the hub
            prims = []
            for slot, verts, ii in w.prims:
                prims.append((slot, [(qrot(wq, p), qrot(wq, n), c) for p, n, c in verts], ii))
            w.prims = prims
        w.parent, w.t, w.q, w.name = None, wt, IDENT, name

    def add_node(self, name, parent, at):
        p = Part(name, None, at, IDENT)
        p.keep = True
        if parent:
            par = self.get(parent)
            pt, pq = self.world(par)
            p.t, p.parent = qrot(qconj(pq), sub(at, pt)), par
        self.parts.append(p)

    def reframe(self, name, at, q=None, parent=None):
        """put the part's origin at model point `at` (and its turn to model turn `q`, or keep it), optionally
        under another parent, its triangles staying where they are in the model"""
        p = self.get(name)
        if parent is not None:
            self.reparent(name, parent)
        st, sq = self.world(p)
        q = tuple(q) if q is not None else sq
        prims = []
        iq = qconj(q)
        for slot, verts, ii in p.prims:
            nv = []
            for pos, nrm, col in verts:
                w = add(qrot(sq, pos), st)
                nv.append((qrot(iq, sub(w, at)), qrot(iq, qrot(sq, nrm)), col))
            prims.append((slot, nv, ii))
        p.prims = prims
        kids = [(c, self.world(c)) for c in self.children(p)]
        if p.parent is None:
            p.t, p.q = tuple(at), q
        else:
            pt, pq = self.world(p.parent)
            ipq = qconj(pq)
            p.t, p.q = qrot(ipq, sub(at, pt)), qmul(ipq, q)
        for c, (wt, wq) in kids:
            c.t, c.q = qrot(iq, sub(wt, at)), qmul(iq, wq)

    def drop_empty(self):
        changed = True
        while changed:
            changed = False
            for p in list(self.parts):
                if not p.prims and not self.children(p) and not getattr(p, "keep", False):
                    self.parts.remove(p); changed = True

    # -- out
    def write_glb(self, fn):
        bin_ = bytearray()
        views, accs, meshes, mats, nodes = [], [], [], [], []
        mat_index = {}

        def view(data, target):
            while len(bin_) % 4:
                bin_.append(0)
            views.append(dict(buffer=0, byteOffset=len(bin_), byteLength=len(data), target=target))
            bin_.extend(data)
            return len(views) - 1

        def acc(data, ctype, count, typ, target, mn=None, mx=None, normalized=False):
            a = dict(bufferView=view(data, target), componentType=ctype, count=count, type=typ)
            if mn is not None:
                a["min"], a["max"] = mn, mx
            if normalized:
                a["normalized"] = True
            accs.append(a)
            return len(accs) - 1

        index = {id(p): i for i, p in enumerate(self.parts)}
        for p in self.parts:
            node = dict(name=p.name)
            if any(abs(v) > 1e-7 for v in p.t):
                node["translation"] = [round(v, 6) for v in p.t]
            if any(abs(a - b) > 1e-7 for a, b in zip(p.q, IDENT)):
                n = math.sqrt(sum(v * v for v in p.q))
                node["rotation"] = [v / n for v in p.q]
            kids = [index[id(c)] for c in self.children(p)]
            if kids:
                node["children"] = kids
            if p.prims:
                prims = []
                for slot, verts, ii in p.prims:
                    if slot not in mat_index:
                        mat_index[slot] = len(mats)
                        mats.append(dict(name=SLOTS[slot] if slot < len(SLOTS) else "baked",
                                         pbrMetallicRoughness=dict(baseColorFactor=[1, 1, 1, 1],
                                                                   metallicFactor=0.0, roughnessFactor=0.8)))
                    pos = [v[0] for v in verts]
                    mn = [min(c[k] for c in pos) for k in range(3)]
                    mx = [max(c[k] for c in pos) for k in range(3)]
                    attrs = dict(
                        POSITION=acc(b"".join(struct.pack("<3f", *v[0]) for v in verts), 5126, len(verts), "VEC3", 34962, mn, mx),
                        NORMAL=acc(b"".join(struct.pack("<3f", *v[1]) for v in verts), 5126, len(verts), "VEC3", 34962),
                        COLOR_0=acc(b"".join(struct.pack("<4B", *v[2]) for v in verts), 5121, len(verts), "VEC4", 34962,
                                    normalized=True))
                    ind = acc(struct.pack("<%dI" % len(ii), *ii), 5125, len(ii), "SCALAR", 34963)
                    prims.append(dict(attributes=attrs, indices=ind, material=mat_index[slot], mode=4))
                meshes.append(dict(name=p.name, primitives=prims))
                node["mesh"] = len(meshes) - 1
            nodes.append(node)
        while len(bin_) % 4:
            bin_.append(0)
        doc = dict(asset=dict(version="2.0", generator="dt_glb.py"), scene=0,
                   scenes=[dict(nodes=[index[id(p)] for p in self.parts if p.parent is None])],
                   nodes=nodes, meshes=meshes, materials=mats, accessors=accs, bufferViews=views,
                   buffers=[dict(byteLength=len(bin_))])
        js = json.dumps(doc, separators=(",", ":")).encode()
        while len(js) % 4:
            js += b" "
        out = struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(bin_))
        out += struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", len(bin_), b"BIN\0") + bytes(bin_)
        open(fn, "wb").write(out)
        tris = sum(len(ii) // 3 for p in self.parts for _, _, ii in p.prims)
        print("wrote %s: %d nodes, %d triangles" % (fn, len(self.parts), tris))
        for p in self.parts:
            depth, q = 0, p
            while q.parent is not None:
                depth += 1; q = q.parent
            print("  %s%s%s" % ("  " * depth, p.name, "" if p.prims else "  (empty)"))


def xyz(s):
    v = tuple(float(x) for x in s.split(","))
    if len(v) != 3:
        raise ValueError(s)
    return v


def main(argv):
    pos, ops, keep_empty = [], [], False
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ("--drop", "--merge", "--parent", "--rename", "--wheel", "--node"):
            ops.append((a, argv[i + 1])); i += 2
        elif a == "--keep-empty":
            keep_empty = True; i += 1
        elif a.startswith("--"):
            sys.exit("unknown option %s\n%s" % (a, __doc__))
        else:
            pos.append(a); i += 1
    if len(pos) != 2:
        print(__doc__)
        sys.exit(1)
    m = Model(pos[0])
    order = ["--drop", "--merge", "--parent", "--rename", "--node", "--wheel"]
    for kind in order:
        for k, v in ops:
            if k != kind:
                continue
            if k == "--drop":
                m.drop(v)
            elif k == "--merge":
                new, names = v.split("=", 1)
                m.merge(new, names.split(","))
            elif k == "--parent":
                c, p = v.split("=", 1)
                m.reparent(c, p or None)
            elif k == "--rename":
                o, n = v.split("=", 1)
                m.rename(o, n)
            elif k == "--node":
                name, rest = v.split("=", 1)
                par, at = rest.split("@", 1)
                m.add_node(name, par or None, xyz(at))
            elif k == "--wheel":
                part, _, name = v.partition("=")
                m.make_wheel(part, name or "wheel")
    if not keep_empty:
        m.drop_empty()
    m.write_glb(pos[1])


if __name__ == "__main__":
    main(sys.argv[1:])
