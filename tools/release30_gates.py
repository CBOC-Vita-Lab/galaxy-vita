#!/usr/bin/env python3
"""release30_gates.py: the file-level release gates of tools/release30.sh (release31). Pure Python 3, no network, no build, prints no secrets.

  tree   --root R                         the version strings of the tree R agree with each other: the release version is read from R's cboc-release.json (3.0, 3.1, ...),
                                          and docs/RELEASE.json, the VPK VERSION (3.1 -> 03.10) and releaseId (galaxy-v<version>) must match it. The service-visible app
                                          version (SMG_APP_VERSION, np_app_version.h, the service's LATEST_APP_VERSION / SMG_TIME_BUILDS) stays COMPAT_APP_VERSION 3.0.0
  info   --root R --field F               print one derived release value (version, vpk, label, id, tag, message) for the shell scripts
  vpk    --vpk V --eboot E --root R      ... param.sfo carries the VPK version that R's cboc-release.json implies
  art    --root R [--vpk V]               the five contributor PNGs of R are the approved files (sha256, the same table as tests/test_player_settings_assets.py);
                                          with --vpk the four that the package carries are byte-identical to them
  vpk    --vpk V --eboot E [--root R]     the VPK is a sound zip; its members are on the allow list (eboot, sce_sys bubble files, the compact shader seed, nothing else:
                                          no libshacccg, firmware, game data, HD pack, disc image, Nintendo file); its eboot.bin is E byte for byte; param.sfo says
                                          SMGV00001 and the VPK version of the tree (--root: 03.10 for 3.1)
  strings --elf F                         no build machine path (/home/claude, /Users/, C:\\Users) in the ELF
  rtdb   IN OUT                           the renderer's compile database (ninja -t compdb of vita-vgx-runtime) with the rule's "> log 2>&1 || {...}" tail cut off,
                                          so release_gates.py wformat can run its commands (shlex would read the redirection as arguments)

Exit 0 pass, 1 a gate failed, 2 unusable input (not a pass).
"""
import argparse, hashlib, re, struct, sys, zipfile
from pathlib import Path

APPROVED = {  # sha256 of the approved bubble & LiveArea PNGs (PR #46; tests/test_player_settings_assets.py APPROVED)
    "icon0.png": "e359aaab21bd454bbf431bf466daa820941c63c0ef12b54732934401f89c06a6",
    "pic0.png": "2363aef76499f0f5a6f3c5c5134f6fa51dc7743147e0a571fe72780f1fe4959e",
    "livearea/contents/bg.png": "438a2ca57b7f6e86b952687c52d3cedfffc5558e06ae8c3cb94f29353168870e",
    "livearea/contents/startup.png": "750fccf12a5cc9310fc8d4c88e65c39d7b5a53e8f1208e7e9f8fa3ccacaa1a42",
    "livearea/contents/settings.png": "3ed8b34c9e5dcee4df2dcd75728641c577b12fa2affe0e6ee3eca1c7451796ed",
}
# The service-visible app version AND the multiplayer build id of every 3.x release. Galaxy 3.1 plays with 3.0 - 3.0.4 consoles (the build id is part of the multiplayer
# fingerprint, platform/src/mp/mp_core.cpp) and the production service's allow lists (MIN/LATEST_APP_VERSION, SMG_TIME_BUILDS) name 3.0.0: SMG_APP_VERSION is the X-Msc-App
# header, the update-notice comparison and the star-time build, so a 3.1 that said 3.1.0 would be refused star times until the service were redeployed. It is NOT the release
# version: that is cboc-release.json's.
COMPAT_APP_VERSION = "3.0.0"
SYS = "vita/vgx-game/sce_sys/"
IN_VPK = {"icon0.png": "sce_sys/icon0.png", "pic0.png": "sce_sys/pic0.png", "livearea/contents/bg.png": "sce_sys/livearea/contents/bg.png",
          "livearea/contents/startup.png": "sce_sys/livearea/contents/startup.png"}   # settings.png stays in the tree, it is not packaged (owner, 17 Nov)
ALLOWED = [re.compile(p) for p in (
    r"eboot\.bin", r"sce_sys/param\.sfo", r"sce_sys/icon0\.png", r"sce_sys/pic0\.png",
    r"sce_sys/livearea/contents/(bg\.png|startup\.png|template\.xml)",
    r"shadercache/vgx_shaderlist\.bin", r"shadercache/vgx_stagewarm\.bin",
    r"shadercache/[0-9a-f]{8}/stages\.pack", r"shadercache/[0-9a-f]{8}/v3/seed\.c182")]
FORBIDDEN = re.compile(r"shacccg|\.suprx|\.skprx|firmware|\.rvz|\.wbfs|\.iso$|\.gcm$|\.arc$|\.brres$|\.szs$|\.bcsv$|\.bin\.gz$|hdtex|hd_pack|\.dol$|rmge01|libshacc", re.I)
MAX_MEMBERS = 64   # stagetags checkvpk's own limit for the compact layout


def sha(b): return hashlib.sha256(b).hexdigest()


def fails(name, bad):
    for b in bad: print(f"{name} FAIL: {b}")
    if not bad: return 0
    return 1


def release_version(root):
    """The release version of the tree: cboc-release.json "version" (e.g. "3.1", "3.1.1"). Raises ValueError when it is missing or malformed."""
    import json
    try: v = json.loads((Path(root) / "cboc-release.json").read_text())["version"]
    except (OSError, ValueError, KeyError) as e: raise ValueError(f"cboc-release.json: {e}")
    if not re.fullmatch(r"\d{1,2}\.\d(\.\d)?", str(v)): raise ValueError(f'cboc-release.json version "{v}" is not <major>.<minor> or <major>.<minor>.<patch>')
    return str(v)


def vpk_version(v):
    """3.1 -> 03.10, 3.0 -> 03.00, 3.1.1 -> 03.11, 3.0.2 -> 03.02 (the param.sfo / vita_create_vpk VERSION: two digits each, the minor is the
    tens and the patch the units, as the 3.0.x releases did)."""
    parts = v.split(".")
    major, minor = parts[0], parts[1]
    patch = int(parts[2]) if len(parts) > 2 else 0
    return f"{int(major):02d}.{int(minor) * 10 + patch:02d}"


def cmd_info(a):
    try: v = release_version(a.root)
    except ValueError as e: print(f"info: {e}"); return 2
    # label: the build label the renderer logs and BUILD-INFO.txt carries (the release version); id: the multiplayer build id (COMPAT_APP_VERSION, see above)
    vals = {"version": v, "vpk": vpk_version(v), "label": v, "id": COMPAT_APP_VERSION, "tag": f"v{v}" if v.count(".") == 2 else f"v{v}.0", "message": f"Galaxy Vita {v}"}
    print(vals[a.field])
    return 0


def cmd_tree(a):
    r, bad = Path(a.root), []
    try: ver = release_version(r)
    except ValueError as e: print(f"tree FAIL: {e}"); return 1
    vpk = vpk_version(ver)
    def has(rel, pat, what):
        try: t = (r / rel).read_text(errors="replace")
        except OSError as e: bad.append(f"{rel}: {e}"); return
        if not re.search(pat, t): bad.append(f"{rel}: {what}")
    app = re.escape(COMPAT_APP_VERSION)
    has("platform/src/mp/mp_service.cpp", rf'#define SMG_APP_VERSION "{app}"', f'SMG_APP_VERSION is not "{COMPAT_APP_VERSION}" (the service-visible app version of every 3.x build)')
    has("net/src/online/np_app_version.h", rf'"{app}"', f'np_app_version.h does not carry "{COMPAT_APP_VERSION}"')
    has("vita/vgx-game/CMakeLists.txt", rf"vita_create_vpk\([^\n]*VERSION {re.escape(vpk)}\b", f"vita_create_vpk is not VERSION {vpk} (release {ver})")
    has("cboc-release.json", rf'"releaseId":\s*"galaxy-v{re.escape(ver)}"', f"cboc-release.json releaseId is not galaxy-v{ver}")
    has("docs/RELEASE.json", rf'"version":\s*"{re.escape(ver)}"', f"docs/RELEASE.json version is not {ver} (cboc-release.json says it)")
    has("docs/RELEASE.json", rf'"releaseId":\s*"galaxy-v{re.escape(ver)}"', f"docs/RELEASE.json releaseId is not galaxy-v{ver}")
    has("server/wrangler.smg.toml", rf'LATEST_APP_VERSION\s*=\s*"{app}"', f"LATEST_APP_VERSION is not {COMPAT_APP_VERSION}")
    has("server/wrangler.smg.toml", rf'SMG_TIME_BUILDS\s*=\s*"{app}"', f'SMG_TIME_BUILDS is not exactly "{COMPAT_APP_VERSION}" (test ids must stay out)')
    for rel in ("README.md", "CHANGELOG.md", "KNOWN-ISSUES.md", "START-HERE.txt", "docs/TECHNICAL.md"):  # (review311: no unfilled [[NAME]] placeholder ships)
        try: t = (r / rel).read_text(errors="replace")
        except OSError: continue
        left = sorted(set(re.findall(r"\[\[[A-Z0-9_]+\]\]", t)))
        if left: bad.append(f"{rel}: unfilled placeholder(s) {', '.join(left)}")
    rc = fails("tree", bad)
    if not rc: print(f"tree ok: release {ver} (cboc-release.json, docs/RELEASE.json, galaxy-v{ver}), VPK VERSION {vpk}, SMG_APP_VERSION / np_app_version / service allow-lists {COMPAT_APP_VERSION}")
    return rc


def cmd_art(a):
    r, bad = Path(a.root), []
    for rel, want in APPROVED.items():
        try: got = sha((r / SYS / rel).read_bytes())
        except OSError as e: bad.append(f"{SYS}{rel}: {e}"); continue
        if got != want: bad.append(f"{SYS}{rel}: not the approved file (sha256 {got[:12]}, approved {want[:12]}): never regenerate the contributor artwork")
    if a.vpk:
        try: z = zipfile.ZipFile(a.vpk)
        except Exception as e: print(f"art: cannot open {a.vpk}: {e}"); return 2
        for rel, member in IN_VPK.items():
            try: got = sha(z.read(member))
            except KeyError: bad.append(f"VPK has no {member}"); continue
            if got != APPROVED[rel]: bad.append(f"VPK {member} is not the approved file (sha256 {got[:12]})")
    rc = fails("art", bad)
    if not rc: print("art ok: the five contributor PNGs are the approved files" + (" and the four in the VPK are byte-identical" if a.vpk else ""))
    return rc


def cmd_vpk(a):
    bad = []
    try:
        z = zipfile.ZipFile(a.vpk)
        t = z.testzip()
    except Exception as e:
        print(f"vpk: cannot open {a.vpk}: {e}"); return 2
    if t: bad.append(f"damaged member {t}")
    names = [i.filename for i in z.infolist() if not i.filename.endswith("/")]
    if len(names) != len(set(names)): bad.append("duplicate members")
    if len(names) > MAX_MEMBERS: bad.append(f"{len(names)} members (the compact layout has at most {MAX_MEMBERS}): a loose shader seed")
    for n in names:
        if FORBIDDEN.search(n): bad.append(f"forbidden member {n}")
        elif not any(p.fullmatch(n) for p in ALLOWED): bad.append(f"member {n} is not on the allow list")
    for need in ("eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png", "sce_sys/pic0.png", "sce_sys/livearea/contents/template.xml",
                 "shadercache/vgx_stagewarm.bin"):
        if need not in names: bad.append(f"missing member {need}")
    if not any(re.fullmatch(r"shadercache/[0-9a-f]{8}/v3/seed\.c182", n) for n in names): bad.append("missing the compact seed shadercache/<key>/v3/seed.c182")
    if "eboot.bin" in names:
        try:
            if z.read("eboot.bin") != Path(a.eboot).read_bytes(): bad.append(f"the VPK's eboot.bin is not {a.eboot} (the package was made from another eboot)")
        except OSError as e: print(f"vpk: {e}"); return 2
    if "sce_sys/param.sfo" in names:
        sfo = z.read("sce_sys/param.sfo")
        if b"SMGV00001" not in sfo: bad.append("param.sfo: title id is not SMGV00001")
        if a.root:
            try: want = vpk_version(release_version(a.root))
            except ValueError as e: print(f"vpk: {e}"); return 2
            if want.encode() + b"\0" not in sfo: bad.append(f"param.sfo: no {want} version (the tree's cboc-release.json says {release_version(a.root)})")
        else: want = "?"
    rc = fails("vpk", bad)
    if not rc:
        total = sum(i.file_size for i in z.infolist())
        print(f"vpk ok: {len(names)} members, all on the allow list (no libshacccg, firmware, game data, HD pack, disc or Nintendo file), eboot.bin = {a.eboot}, "
              f"SMGV00001 / {want}, {Path(a.vpk).stat().st_size} bytes packed, {total} unpacked")
        for n in sorted(names): print(f"  member {n}")
    return rc


def cmd_strings(a):
    try: d = Path(a.elf).read_bytes()
    except OSError as e: print(f"strings: {e}"); return 2
    bad = []
    for pat in (rb"/home/claude", rb"/home/[a-z][a-z0-9_-]+/", rb"/Users/[A-Za-z]", rb"C:\\Users\\[A-Za-z]", rb"C:/Users/[A-Za-z]", rb"claude\.ai", rb"session_01"):
        n = len(re.findall(pat, d))
        if n: bad.append(f"{n} occurrence(s) of {pat.decode()} in {a.elf}")
    rc = fails("strings", bad)
    if not rc: print("strings ok: no build-machine home path, no session link in the ELF")
    return rc


def cmd_rtdb(a):
    import json
    try: db = json.load(open(a.inp))
    except (OSError, ValueError) as e: print(f"rtdb: {e}"); return 2
    for e in db:
        if "command" in e: e["command"] = e["command"].split(" > ")[0]
    json.dump(db, open(a.out, "w"))
    print(f"rtdb: {len(db)} entries -> {a.out}")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = ap.add_subparsers(dest="cmd", required=True)
    t = s.add_parser("tree"); t.add_argument("--root", required=True)
    t = s.add_parser("art"); t.add_argument("--root", required=True); t.add_argument("--vpk")
    t = s.add_parser("vpk"); t.add_argument("--vpk", required=True); t.add_argument("--eboot", required=True); t.add_argument("--root")
    t = s.add_parser("info"); t.add_argument("--root", required=True); t.add_argument("--field", required=True, choices=("version", "vpk", "label", "id", "tag", "message"))
    t = s.add_parser("strings"); t.add_argument("--elf", required=True)
    t = s.add_parser("rtdb"); t.add_argument("inp"); t.add_argument("out")
    a = ap.parse_args()
    return {"tree": cmd_tree, "art": cmd_art, "vpk": cmd_vpk, "info": cmd_info, "strings": cmd_strings, "rtdb": cmd_rtdb}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
