#!/usr/bin/env python3
"""dt_check.py - check a mod in the game's own format (format 2) before you start the game.

The game reads its mods only when it starts, and refuses a mod for one wrong key. This tool finds most of those
refusals in a second, without the game: the files and their sizes, ids and names, the tables an item may have and how
many, which body hangs from which joint, the state slots, signals that name no unit, the rows that need each other
(the 2026-12-10 staging rules: wheels, axles, bogies, articulations, steers, roll springs, wheel drive, container,
tailgate) and the WAV files (mono 16-bit PCM).

    python dt_check.py <mod folder> [<mod folder> ...]
    python dt_check.py --all <mods folder>       every folder under it that has a mod.toml

Exit code 0 when nothing is wrong (warnings allowed), 1 when the game would refuse something.
It is not the game: a mod it passes can still be refused for a range or a key it does not know. The game's own line
on the Mods page is the last word.
"""
import os
import re
import struct
import sys

try:
    import tomllib
except ImportError:  # Python < 3.11
    sys.exit("dt_check needs Python 3.11 or newer (tomllib)")

ID = re.compile(r"^[a-z][a-z0-9_]{0,31}$")
TAIL = re.compile(r"_\d+$")
GAME_ITEMS = {"dozer", "bucket", "none", "excavator", "loader", "hauler", "truck", "trailer", "grader", "roller",
              "skid_steer", "backhoe", "compactor", "blade", "forks", "ripper", "hammer"}

LIMITS = {".toml": 256 * 1024, ".luau": 64 * 1024, ".mesh": 16 << 20, ".coarse": 8 << 20, ".wav": 4 << 20}
ITEM_TABLES = {
    # name: (array?, most)
    "scripts": (False, 1), "tune": (False, 1), "body": (True, 33), "joint": (True, None), "seat": (True, 1),
    "engine": (True, 1), "control": (True, 33), "filter": (True, None), "pump": (True, 1), "ram": (True, None),
    "steer": (True, None), "roll_spring": (True, None), "track_pair": (True, 1), "wheels": (False, 1),
    "axle": (True, 16), "bogie": (True, 8), "hydrostatic_drive": (True, 1), "wheel_drive": (True, 1),
    "grade_hold": (True, 1), "hitch": (True, 1), "container": (True, 1), "tailgate": (True, 1),
    "recovery": (True, 16), "model": (False, 1), "lamp": (True, 64), "wipers": (False, 1), "exhaust": (False, 1),
    "warning_light": (False, 1), "tell_tale": (True, 64), "key_fob": (True, 1), "driver": (True, 1),
    "screen": (True, 1), "light_bar": (True, 16), "engine_voice": (True, 1), "pump_voice": (True, 1),
    "track_voice": (True, 1), "klonk": (True, 1), "horn": (True, 1), "bed_voice": (True, 1),
    "jolt_voice": (True, 1), "drive_voice": (True, 1),
}
UNIT_ROWS = ["ram", "track_pair", "seat", "control", "filter", "engine", "pump", "hydrostatic_drive", "wheel_drive",
             "grade_hold", "hitch", "container", "tailgate", "steer", "roll_spring"]
# inputs that take a signal "<unit>.<output>" (or a number)
SIGNAL_KEYS = {"ask", "demand", "left", "right", "throttle", "steer", "range", "input", "lever", "brake", "pedal",
               "releases", "x", "y", "value", "hold"}


class Report:
    def __init__(self, where):
        self.where, self.errors, self.warnings = where, [], []

    def err(self, msg):
        self.errors.append(msg)

    def warn(self, msg):
        self.warnings.append(msg)


def load_toml(path, rep):
    try:
        with open(path, "rb") as f:
            return tomllib.load(f)
    except FileNotFoundError:
        rep.err(f"{os.path.basename(path)}: missing")
    except tomllib.TOMLDecodeError as e:
        rep.err(f"{os.path.basename(path)}: not valid TOML: {e}")
    return None


def check_id(rep, what, v):
    if not isinstance(v, str) or not ID.match(v):
        rep.err(f"{what} {v!r}: 1 to 32 of a-z 0-9 _, starting with a letter")
    elif TAIL.search(v):
        rep.err(f"{what} {v!r}: may not end in _ and digits (the game names a second machine kind_2)")


def check_wav(path, rep):
    name = os.path.basename(path)
    try:
        with open(path, "rb") as f:
            head = f.read(12)
            if head[:4] != b"RIFF" or head[8:12] != b"WAVE":
                rep.err(f"{name}: not a WAV"); return
            while True:
                ch = f.read(8)
                if len(ch) < 8:
                    rep.err(f"{name}: no fmt chunk"); return
                cid, n = ch[:4], struct.unpack("<I", ch[4:])[0]
                if cid == b"fmt ":
                    fmt, chans, rate, _, _, bits = struct.unpack("<HHIIHH", f.read(16))
                    if fmt != 1: rep.err(f"{name}: format {fmt}: a mod's sound is PCM")
                    if chans != 1: rep.err(f"{name}: {chans} channels: a mod's sound is mono")
                    if bits != 16: rep.err(f"{name}: {bits}-bit: a mod's sound is 16-bit")
                    return
                f.seek(n + (n & 1), 1)
    except OSError as e:
        rep.err(f"{name}: {e}")


def names_of(rows):
    return [r.get("name") for r in rows if isinstance(r, dict)]


def check_item(folder, file, rep):
    path = os.path.join(folder, file)
    doc = load_toml(path, rep)
    if doc is None:
        return
    tag = file
    for k, v in doc.items():
        if k == "name":
            if not isinstance(v, str) or not 1 <= len(v.encode()) <= 64:
                rep.err(f"{tag}: name: text of 1 to 64 bytes")
            continue
        if k not in ITEM_TABLES:
            rep.err(f"{tag}: unknown table '{k}'" + (" (format belongs in mod.toml)" if k == "format" else ""))
            continue
        arr, most = ITEM_TABLES[k]
        if arr and not isinstance(v, list):
            rep.err(f"{tag}: '{k}' is written [[{k}]]")
        if not arr and not isinstance(v, dict):
            rep.err(f"{tag}: '{k}' is written [{k}]")
        if arr and isinstance(v, list) and most and len(v) > most:
            rep.err(f"{tag}: {len(v)} [[{k}]] rows, at most {most}")
    if "name" not in doc:
        rep.err(f"{tag}: name is missing")

    rows = {k: (doc.get(k) if isinstance(doc.get(k), list) else []) for k, (a, _) in ITEM_TABLES.items() if a}

    # names
    for k, lst in rows.items():
        for i, r in enumerate(lst):
            if not isinstance(r, dict): continue
            if "name" in r: check_id(rep, f"{tag}: [[{k}]]", r["name"])
            elif k in UNIT_ROWS or k in ("body", "joint", "axle", "bogie"):
                rep.err(f"{tag}: [[{k}]] #{i + 1} has no name")
    bodies = names_of(rows["body"])
    joints = rows["joint"]
    for what, lst in (("[[body]]", bodies), ("[[joint]]", names_of(joints))):
        seen = set()
        for n in lst:
            if n in seen: rep.err(f"{tag}: two {what} named '{n}'")
            seen.add(n)
    units = {}
    for k in UNIT_ROWS:
        for n in names_of(rows[k]):
            if n is None: continue
            if n in units: rep.err(f"{tag}: unit name '{n}' used by [[{units[n]}]] and [[{k}]]")
            units[n] = k

    # bodies and joints: order, children, slots
    if not bodies:
        rep.err(f"{tag}: no [[body]]")
    hung = {bodies[0]} if bodies else set()
    children = {}
    slots = 0
    axis_names = {}   # "joint.axis" -> kind / motored
    for j in joints:
        if not isinstance(j, dict): continue
        jn, kind = j.get("name"), j.get("kind")
        p, c = j.get("parent"), j.get("child")
        if p not in bodies: rep.err(f"{tag}: [[joint]] '{jn}' parent = '{p}' is no [[body]]")
        elif p not in hung: rep.err(f"{tag}: [[joint]] '{jn}' parent = '{p}' is neither the root nor the child of a joint written before it")
        if c not in bodies: rep.err(f"{tag}: [[joint]] '{jn}' child = '{c}' is no [[body]]")
        elif c in children: rep.err(f"{tag}: [[body]] '{c}' is the child of two joints ('{children[c]}', '{jn}')")
        elif bodies and c == bodies[0]: rep.err(f"{tag}: [[joint]] '{jn}': the first body is the root, no joint's child")
        else: children[c] = jn; hung.add(c)
        axes = j.get("axes") or []
        if kind in ("hinge", "slider"):
            slots += 1
        elif kind == "gimbal":
            if not 1 <= len(axes) <= 4: rep.err(f"{tag}: gimbal '{jn}' has {len(axes)} axes (1 to 4)")
            slots += sum(1 for a in axes if isinstance(a, dict) and not a.get("set") and not a.get("reads")) or len(axes)
        elif kind == "articulation":
            if len(axes) != 2: rep.err(f"{tag}: articulation '{jn}' needs exactly 2 axes")
            slots += 2
        else:
            rep.err(f"{tag}: [[joint]] '{jn}' kind = {kind!r}: hinge, slider, gimbal or articulation")
        for a in axes:
            if isinstance(a, dict) and a.get("name"):
                axis_names[f"{jn}.{a['name']}"] = (kind, "hz" in a)
                if "hz" in a and "damping" not in a:
                    rep.err(f"{tag}: '{jn}.{a['name']}' has hz and no damping")
    slots += 2 * len(rows["bogie"])
    for b in bodies[1:]:
        if b not in children: rep.err(f"{tag}: [[body]] '{b}' is no [[joint]]'s child")
    if slots > 32:
        rep.err(f"{tag}: {slots} state slots (joint axes, 2 an articulation, 2 a bogie): at most 32")

    # signals
    def signal(row_kind, rn, key, v):
        if isinstance(v, (int, float)) or v is None: return
        if not isinstance(v, str) or "." not in v:
            return
        u = v.split(".", 1)[0]
        if u not in units and u not in [n for n in names_of(joints)]:
            rep.err(f"{tag}: [[{row_kind}]] '{rn}' {key} = '{v}' names no unit")
    for k in UNIT_ROWS + ["lamp", "tell_tale", "light_bar"]:
        for r in rows.get(k, []):
            if not isinstance(r, dict): continue
            for key, v in r.items():
                if key in SIGNAL_KEYS: signal(k, r.get("name"), key, v)

    # what the rows need of each other
    has = lambda k: bool(rows.get(k)) or (k in doc and not ITEM_TABLES[k][0])
    scripts = doc.get("scripts") if isinstance(doc.get("scripts"), dict) else {}
    if has("seat"):
        if not has("engine"): rep.err(f"{tag}: a [[seat]] needs an [[engine]]")
        if not (has("track_pair") or has("wheel_drive")): rep.err(f"{tag}: a [[seat]] needs the tracks or a [[wheel_drive]]")
    else:
        rep.warn(f"{tag}: no [[seat]]: the machine is not offered at the station")
        for k in ("engine", "hitch", "control"):
            if has(k): rep.err(f"{tag}: [[{k}]] needs the seat")
    if has("track_pair") and has("axle"): rep.err(f"{tag}: tracks and axles: a machine rolls on one or the other")
    if has("track_pair") and not has("hydrostatic_drive"): rep.err(f"{tag}: [[track_pair]] with no [[hydrostatic_drive]]")
    if has("hydrostatic_drive") and has("wheel_drive"): rep.err(f"{tag}: a hydrostatic drive and a wheel drive: one drive a machine")
    if has("axle") and "wheels" not in doc: rep.err(f"{tag}: [[axle]] rows need the [wheels] table")
    if has("wheel_drive"):
        for e in rows["engine"]:
            if isinstance(e, dict) and "governor" in e: rep.err(f"{tag}: an engine on a wheel drive has no governor")
    axles = {a.get("name"): a for a in rows["axle"] if isinstance(a, dict)}
    for a in axles.values():
        if a.get("body") not in bodies: rep.err(f"{tag}: [[axle]] '{a.get('name')}' body = '{a.get('body')}' is no [[body]]")
        if a.get("mount", "strut") not in ("strut", "tyre"): rep.err(f"{tag}: [[axle]] '{a.get('name')}' mount: strut or tyre")
    on_bogie = set()
    for bg in rows["bogie"]:
        if not isinstance(bg, dict): continue
        ax = bg.get("axles") or []
        if len(ax) != 2: rep.err(f"{tag}: [[bogie]] '{bg.get('name')}' names {len(ax)} axles (2)"); continue
        for a in ax:
            if a not in axles: rep.err(f"{tag}: [[bogie]] '{bg.get('name')}' axle '{a}' is no [[axle]]")
            elif a in on_bogie: rep.err(f"{tag}: axle '{a}' is on two bogies")
            on_bogie.add(a)
        if all(a in axles for a in ax):
            A, B = axles[ax[0]], axles[ax[1]]
            for key in ("body", "y", "track", "mount"):
                if A.get(key, "strut" if key == "mount" else None) != B.get(key, "strut" if key == "mount" else None):
                    rep.err(f"{tag}: [[bogie]] '{bg.get('name')}': its axles differ in {key}")
    if axles:
        lines = len([a for a in axles if a not in on_bogie]) + len(rows["bogie"])
        if lines != 2: rep.err(f"{tag}: the axles stand on {lines} lines (each lone axle one, each bogie one): a machine on axles has exactly 2")
    for st in rows["steer"]:
        if not isinstance(st, dict): continue
        j = st.get("joint")
        if j not in axis_names or axis_names[j][0] != "articulation" or not axis_names[j][1]:
            rep.err(f"{tag}: [[steer]] '{st.get('name')}' joint = '{j}' is no motored articulation axis (one with hz)")
        if "ask" in st and "engine" not in st: rep.err(f"{tag}: [[steer]] '{st.get('name')}' has an ask and no engine")
    for k, mot in (("steer", True), ("roll_spring", False)):
        seen = set()
        for r in rows[k]:
            if isinstance(r, dict):
                if r.get("joint") in seen: rep.err(f"{tag}: two [[{k}]] on '{r.get('joint')}'")
                seen.add(r.get("joint"))
    for ax_name, (kind, motored) in axis_names.items():
        if kind == "articulation" and motored and ax_name not in [s.get("joint") for s in rows["steer"] if isinstance(s, dict)]:
            rep.err(f"{tag}: motored articulation axis '{ax_name}' has no [[steer]]")
    for rs in rows["roll_spring"]:
        if not isinstance(rs, dict): continue
        j = rs.get("joint")
        if j not in axis_names or axis_names[j][0] != "articulation" or axis_names[j][1]:
            rep.err(f"{tag}: [[roll_spring]] '{rs.get('name')}' joint = '{j}' is no free articulation axis")
        if rs.get("body") not in bodies: rep.err(f"{tag}: [[roll_spring]] '{rs.get('name')}' body is no [[body]]")
        if rs.get("axle") not in axles: rep.err(f"{tag}: [[roll_spring]] '{rs.get('name')}' axle is no [[axle]]")
    for r in rows["ram"]:
        if not isinstance(r, dict): continue
        if "ask" in r and "pump" not in r: rep.err(f"{tag}: [[ram]] '{r.get('name')}' has an ask and no pump")
        if "revs" in r and not has("wheel_drive"): rep.err(f"{tag}: [[ram]] '{r.get('name')}' revs needs a [[wheel_drive]]")
        if isinstance(r.get("load"), dict) and r["load"].get("container") not in names_of(rows["container"]):
            rep.err(f"{tag}: [[ram]] '{r.get('name')}' load names no [[container]]")
    if has("tailgate"):
        for t in rows["tailgate"]:
            if isinstance(t, dict) and t.get("container") not in names_of(rows["container"]):
                rep.err(f"{tag}: [[tailgate]] '{t.get('name')}' names no [[container]]")
    for jn, (kind, _) in axis_names.items():
        pass
    for j in joints:
        if isinstance(j, dict):
            for a in j.get("axes") or []:
                if isinstance(a, dict) and a.get("set") and "step" not in scripts:
                    rep.err(f"{tag}: '{j.get('name')}.{a.get('name')}' is set = true and there is no [scripts] step")
    if has("grade_hold") and "step" not in scripts: rep.err(f"{tag}: [[grade_hold]] needs a [scripts] step")
    if has("screen") and not has("grade_hold"): rep.err(f"{tag}: [[screen]] needs the [[grade_hold]]")
    if has("light_bar") and not has("screen"): rep.err(f"{tag}: [[light_bar]] needs the [[screen]]")
    if has("jolt_voice") and has("klonk"): rep.err(f"{tag}: a jolt voice and a klonk are never both on a machine")
    needs_model = any(has(k) for k in ("lamp", "key_fob", "driver", "screen")) or "wipers" in doc or "exhaust" in doc
    if needs_model and "model" not in doc: rep.err(f"{tag}: lamps, wipers, exhaust, key fob, driver and screen need [model]")
    tune = doc.get("tune") if isinstance(doc.get("tune"), dict) else {}
    if len(tune) > 64: rep.err(f"{tag}: [tune] has {len(tune)} entries, at most 64")

    # files it names
    named = []
    for k in ("step", "render", "cab"):
        if k in scripts: named.append(scripts[k])
    model = doc.get("model") if isinstance(doc.get("model"), dict) else {}
    for k in ("file", "rig", "walk", "coarse"):
        if isinstance(model.get(k), str): named.append(model[k])
    wavs = set()

    def walk(v):
        if isinstance(v, str) and v.lower().endswith(".wav"): wavs.add(v)
        elif isinstance(v, dict): [walk(x) for x in v.values()]
        elif isinstance(v, list): [walk(x) for x in v]
    for k in ("engine_voice", "pump_voice", "track_voice", "klonk", "horn", "bed_voice", "jolt_voice", "drive_voice"):
        walk(doc.get(k))
    if len(wavs) > 64: rep.err(f"{tag}: the voice rows name {len(wavs)} WAV files: at most 64")
    for f in named + sorted(wavs):
        if os.path.basename(f) != f: rep.err(f"{tag}: '{f}': plain file names only, no folders"); continue
        p = os.path.join(folder, f)
        if not os.path.isfile(p): rep.err(f"{tag}: names '{f}', which is not in the folder"); continue
        ext = os.path.splitext(f)[1].lower()
        lim = 1 << 20 if f.endswith(".walk.toml") or "rig" in f else LIMITS.get(ext)
        if lim and os.path.getsize(p) > lim: rep.err(f"{f}: {os.path.getsize(p)} bytes, at most {lim}")
        if ext == ".wav": check_wav(p, rep)
        if ext == ".mesh":
            with open(p, "rb") as fh:
                if fh.read(4) != b"DIGM": rep.err(f"{f}: not a packed mesh (no DIGM): build it with tools/mod_build.py")


def check_mod(folder):
    rep = Report(folder)
    man = os.path.join(folder, "mod.toml")
    if os.path.isfile(man) and os.path.getsize(man) > 64 * 1024: rep.err("mod.toml: over 64 KB")
    doc = load_toml(man, rep)
    if doc is None: return rep
    for k in doc:
        if k not in ("format", "id", "name", "author", "version", "item"):
            rep.err(f"mod.toml: unknown key '{k}'")
    fmt = doc.get("format")
    if fmt != 2: rep.err(f"mod.toml: format = {fmt}: this game reads 2" if fmt is not None else "mod.toml: format is missing")
    check_id(rep, "mod.toml: id", doc.get("id"))
    if not isinstance(doc.get("name"), str) or not 1 <= len(doc["name"].encode()) <= 64:
        rep.err("mod.toml: name: text of 1 to 64 bytes")
    items = doc.get("item") or []
    if not 1 <= len(items) <= 32: rep.err(f"mod.toml: {len(items)} [[item]] rows, 1 to 32")
    seen = set()
    for it in items:
        iid, f = it.get("id"), it.get("file")
        check_id(rep, "mod.toml: item id", iid)
        if iid in GAME_ITEMS: rep.err(f"mod.toml: item id '{iid}' is the game's own")
        if iid in seen: rep.err(f"mod.toml: item id '{iid}' twice")
        seen.add(iid)
        if not isinstance(f, str) or not f.endswith(".toml") or os.path.basename(f) != f:
            rep.err(f"mod.toml: item '{iid}' file = {f!r}: a plain name ending in .toml"); continue
        check_item(folder, f, rep)
        if not os.path.isfile(os.path.join(folder, f"{iid}.jpg")):
            rep.warn(f"no {iid}.jpg: the station shows no picture")
    for e in os.scandir(folder):
        if e.is_dir(): rep.warn(f"subfolder '{e.name}' is ignored by the game")
    return rep


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__); return 0
    folders = []
    if argv[0] == "--all":
        for root in argv[1:]:
            for dp, dn, fn in os.walk(root):
                if "mod.toml" in fn:
                    folders.append(dp)
    else:
        folders = argv
    bad = 0
    for f in folders:
        rep = check_mod(f)
        status = "REFUSED" if rep.errors else "ok"
        print(f"{f}: {status}")
        for e in rep.errors: print(f"  error: {e}")
        for w in rep.warnings: print(f"  note:  {w}")
        bad += bool(rep.errors)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
