r"""List and copy out Dirt Town's own data files, so you can see how the game does it and start from its files.

It only reads data.pack, it never writes it. Python 3.8 or newer, nothing to install.

    python dt_files.py list                         every file in the game's data
    python dt_files.py list machines/hooklift       only paths with this text in them
    python dt_files.py get machines/hooklift.toml   copy one file out to .\game_files\machines\hooklift.toml
    python dt_files.py get "machines/*.toml"        copy every file that matches (* and ? work)
    python dt_files.py get ui/machines --out C:\dt  everything under ui/machines, into C:\dt

The game folder is found by itself when this script is in the game folder or below it (for example
Dirt Town\tools\dt_files.py). Otherwise give it: --game "C:\Program Files (x86)\Steam\steamapps\common\Dirt Town".

Use the files for reference and as a starting point. Ship only the files your mod changes or adds,
never a copy of the whole game data.
"""
import argparse
import fnmatch
import os
import struct
import sys
import zlib

KEY = bytes.fromhex("13d27a8adf022f76cac10a0a53bec444b6d5165d27bff9685ee55d3fecd6f75a")


def unmask(buf, off):
    """data.pack is masked with a 32 byte key that runs on with the file offset"""
    k = KEY[off % 32:] + KEY[:off % 32]
    full = (k * (len(buf) // 32 + 1))[:len(buf)]
    return bytes(a ^ b for a, b in zip(buf, full))


def read_index(pack):
    with open(pack, "rb") as f:
        head = f.read(32)
        if len(head) < 32 or head[:4] != b"DIGP":
            sys.exit("%s is not a Dirt Town data.pack" % pack)
        ver, index_off, index_len = struct.unpack_from("<IQQ", unmask(head[4:24], 4))
        if ver != 1:
            sys.exit("unknown data.pack version %d (this script knows version 1)" % ver)
        f.seek(index_off)
        b = unmask(f.read(index_len), index_off)
    files = {}
    (count,), q = struct.unpack_from("<I", b), 4
    for _ in range(count):
        (n,) = struct.unpack_from("<H", b, q); q += 2
        name = b[q:q + n].decode("utf-8", "replace").replace("\\", "/"); q += n
        packed = b[q]; q += 1
        off, raw, stored = struct.unpack_from("<QQQ", b, q); q += 24
        files[name.lower()] = (name, packed, off, raw, stored)
    return files


def read_file(pack, entry):
    name, packed, off, raw, stored = entry
    with open(pack, "rb") as f:
        f.seek(off)
        d = unmask(f.read(stored), off)
    if packed:
        d = zlib.decompress(d, -15)          # raw deflate
    if len(d) != raw:
        raise ValueError("%s: size %d, expected %d" % (name, len(d), raw))
    return d


def find_game(start):
    d = os.path.abspath(start)
    for _ in range(6):
        if os.path.isfile(os.path.join(d, "data.pack")):
            return d
        d = os.path.dirname(d)
    return None


def pick(files, pattern):
    p = pattern.lower().replace("\\", "/").strip("/")
    if any(c in p for c in "*?["):
        return [k for k in files if fnmatch.fnmatchcase(k, p)]
    if p in files:
        return [p]
    return [k for k in files if k.startswith(p + "/")]     # a folder


def main():
    ap = argparse.ArgumentParser(description="List and copy out Dirt Town's data files (read only).")
    ap.add_argument("what", choices=["list", "get"])
    ap.add_argument("pattern", nargs="?", default="")
    ap.add_argument("--game", help="the Dirt Town folder (the one with dirttown.exe and data.pack)")
    ap.add_argument("--out", default="game_files", help="where get puts the files (default .\\game_files)")
    a = ap.parse_args()

    game = a.game or find_game(os.path.dirname(os.path.abspath(__file__))) or find_game(os.getcwd())
    if not game or not os.path.isfile(os.path.join(game, "data.pack")):
        sys.exit("cant find data.pack, give the game folder with --game")
    pack = os.path.join(game, "data.pack")
    files = read_index(pack)

    if a.what == "list":
        p = a.pattern.lower().replace("\\", "/")
        shown = 0
        for k in sorted(files):
            if p in k:
                print("%10d  %s" % (files[k][3], files[k][0]))
                shown += 1
        print("%d of %d files" % (shown, len(files)), file=sys.stderr)
        return

    if not a.pattern:
        sys.exit("get needs a path, a folder or a pattern, for example machines/hooklift.toml")
    keys = pick(files, a.pattern)
    if not keys:
        sys.exit("nothing matches %r, try: python dt_files.py list %s" % (a.pattern, a.pattern.split("/")[0]))
    for k in sorted(keys):
        dest = os.path.join(a.out, *files[k][0].split("/"))
        os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
        with open(dest, "wb") as f:
            f.write(read_file(pack, files[k]))
        print(dest)
    print("%d file(s) copied to %s" % (len(keys), os.path.abspath(a.out)), file=sys.stderr)


if __name__ == "__main__":
    main()
