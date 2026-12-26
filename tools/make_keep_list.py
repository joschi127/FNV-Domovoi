"""Builds the [SellingKeep] section of FNV-Domovoi.ini from the game's masters (read only).

Usage: python -I tools/make_keep_list.py "<Fallout New Vegas>/Data" > keep.ini

Which items it lists (each master's own records, not its overrides of other masters' records; playable only):
- weapons and armor whose editor ID or model path contains "unique": the game's unique variants (Lucky, Maria,
  Ratslayer, the Gun Runners' Arsenal uniques, Christine's COS Recon Armor, ...);
- misc items that matter beyond their value although the game does not mark them as quest items (MISC_KEEP below):
  bobby pins, NCR and Legion money, dogtags and ears (traded in for reputation), schematics and recipes, house
  upgrades of the Lucky 38 and the Novac motel, Gun Runners' Arsenal ammo boxes (ammo is never sold), and items of
  side quests (editor IDs V.., MS.., FF.., HV.., NVCC..), Sink upgrades of Old World Blues, Roughin' It! kits of
  Lonesome Road, pass cards, and parts that quests and repairs ask for (sensor module, fission battery, conductor,
  pilot light; kept even where no recipe takes them).
Items with a base value of fRareValue (1000) or more and quest items are kept anyway and need no line.
"""
import os
import re
import struct
import sys
import zlib

MASTERS = ["FalloutNV.esm", "DeadMoney.esm", "HonestHearts.esm", "OldWorldBlues.esm", "LonesomeRoad.esm",
           "GunRunnersArsenal.esm", "ClassicPack.esm", "MercenaryPack.esm", "TribalPack.esm", "CaravanPack.esm"]
UNIQUE = re.compile(r"unique", re.I)
MISC_KEEP = [re.compile(p, re.I) for p in (
    r"^(Schematics|Recipes|L38Upgrade|HD00|BoxAmmo)", r"^Lockpick$", r"Dogtag|Holotag", r"^(Legion)?Ear$",
    r"^(NCR|Legion)Money", r"^(HV|NVCC|MS\d|FF)", r"Keycard|Passport|PlatinumChip|Token|Lottery|Ledger|Journal|Holodisk",
    r"SinkUpgrade|RoughinIt|PassCard", r"^(SensorModule|FissionBattery|Conductor|PilotLight)$")]
MISC_KEEP_CASE = [re.compile(r"^V[A-Z]{2}")]  # Vegas quest props (VMS.., VRRC.., VFS.., VHD..), case matters


def records(path):
    d = open(path, "rb").read()
    hdr = struct.unpack_from("<I", d, 4)[0]
    masters, i, body = 0, 0, d[24:24 + hdr]
    while i + 6 <= len(body):
        t, n = body[i:i + 4], struct.unpack_from("<H", body, i + 4)[0]
        masters += t == b"MAST"
        i += 6 + n

    def walk(start, end):
        i = start
        while i < end:
            t = d[i:i + 4]
            size = struct.unpack_from("<I", d, i + 4)[0]
            if t == b"GRUP":
                yield from walk(i + 24, i + size)
                i += size
                continue
            flags, fid = struct.unpack_from("<II", d, i + 8)
            if t in (b"WEAP", b"ARMO", b"MISC") and fid >> 24 == masters:
                body = d[i + 24:i + 24 + size]
                if flags & 0x40000:
                    body = zlib.decompress(body[4:])
                yield t.decode(), fid & 0xFFFFFF, flags, subs(body)
            i += 24 + size

    yield from walk(24 + hdr, len(d))


def subs(body):
    out, i = {}, 0
    while i + 6 <= len(body):
        t, n = body[i:i + 4], struct.unpack_from("<H", body, i + 4)[0]
        out.setdefault(t, body[i + 6:i + 6 + n])
        i += 6 + n
    return out


def text(s, key):
    return s.get(key, b"").rstrip(b"\0").decode("latin1")


def playable(kind, s):
    if kind == "WEAP" and len(s.get(b"DNAM", b"")) > 12:
        return not s[b"DNAM"][12] & 0x80
    if kind == "ARMO" and len(s.get(b"BMDT", b"")) > 4:
        return not s[b"BMDT"][4] & 0x40
    return True


def main():
    data = sys.argv[1]
    print("[SellingKeep]")
    for master in MASTERS:
        path = os.path.join(data, master)
        if not os.path.exists(path):
            continue
        lines, seen = [], set()
        for kind, fid, flags, s in records(path):
            if fid in seen:
                continue  # a master may hold a record twice; one line is enough
            seen.add(fid)
            edid, name = text(s, b"EDID"), text(s, b"FULL")
            if flags & 0x400 or not playable(kind, s) or not name:
                continue  # quest items are never sold anyway; unplayable or nameless items are no inventory items
            if kind in ("WEAP", "ARMO"):
                keep = UNIQUE.search(edid) or UNIQUE.search(text(s, b"MODL"))
            else:
                value = struct.unpack_from("<i", s[b"DATA"])[0] if len(s.get(b"DATA", b"")) >= 4 else 0
                keep = value > 0 and (any(p.search(edid) for p in MISC_KEEP) or any(p.search(edid) for p in MISC_KEEP_CASE))
            if keep:
                lines.append(f"{master}:{fid:06X}={name.replace('=', '-').replace(';', ',')}")
        if lines:
            print(f"; {master}")
            print("\n".join(lines))


if __name__ == "__main__":
    main()
