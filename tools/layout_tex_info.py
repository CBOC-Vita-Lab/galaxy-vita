#!/usr/bin/env python3
"""Lists each material's textures of a layout archive (Yaz0 / RARC with .brlyt and .tpl): size, GX format, wrap modes.
A line marked CLAMPED is a texture the port drew without its mirror before GXV_NPOT_MIRROR.
  python3 -I tools/layout_tex_info.py WipeKoopa.arc [more.arc ...]"""
import struct, sys
WRAP = ("clamp", "repeat", "mirror", "?")

def yaz0(d):
    if d[:4] != b"Yaz0": return d
    size, out, i = struct.unpack(">I", d[4:8])[0], bytearray(), 16
    while len(out) < size:
        code = d[i]; i += 1
        for b in range(7, -1, -1):
            if len(out) >= size: break
            if code >> b & 1: out.append(d[i]); i += 1; continue
            x, y = d[i], d[i + 1]; i += 2
            back, n = ((x & 15) << 8 | y) + 1, x >> 4
            if n == 0: n = d[i] + 18; i += 1
            else: n += 2
            for _ in range(n): out.append(out[-back])
    return bytes(out[:size])

def files(d):
    assert d[:4] == b"RARC", "not a RARC archive"
    data = struct.unpack(">I", d[12:16])[0] + 32
    count, off, _, names = struct.unpack(">4I", d[0x28:0x38])
    for k in range(count):
        e = 32 + off + 20 * k
        idx, _, tn, at, size = struct.unpack(">HHIII", d[e:e + 16])
        if tn >> 24 & 2: continue
        n = 32 + names + (tn & 0xFFFFFF)
        yield d[n:d.index(b"\0", n)].decode("ascii", "replace"), d[data + at:data + at + size]

def tpl(d):
    if d[:4] != b"\x00\x20\xaf\x30": return None
    hdr = struct.unpack(">I", d[struct.unpack(">I", d[8:12])[0]:][:4])[0]
    h, w, fmt = struct.unpack(">HHI", d[hdr:hdr + 8])
    return w, h, fmt

for path in sys.argv[1:]:
    with open(path, "rb") as f: all_ = dict(files(yaz0(f.read())))
    tex = {n.lower(): tpl(b) for n, b in all_.items() if n.lower().endswith(".tpl")}
    for name, d in all_.items():
        if d[:4] != b"RLYT": continue
        print(f"{path}: {name}")
        pos, textures = struct.unpack(">H", d[12:14])[0], []
        while pos + 8 <= len(d):
            kind, size = d[pos:pos + 4], struct.unpack(">I", d[pos + 4:pos + 8])[0]
            if size < 8: break
            s = d[pos:pos + size]; pos += size
            if kind == b"txl1":
                n = struct.unpack(">H", s[8:10])[0]
                for k in range(n):
                    o = 12 + struct.unpack(">I", s[12 + 8 * k:16 + 8 * k])[0]
                    textures.append(s[o:s.index(b"\0", o)].decode("ascii", "replace"))
            elif kind == b"mat1":
                n = struct.unpack(">H", s[8:10])[0]
                for off in struct.unpack(f">{n}I", s[12:12 + 4 * n]):
                    m = s[off:]
                    for t in range(struct.unpack(">I", m[60:64])[0] & 15):
                        idx, ws, wt = struct.unpack(">HBB", m[64 + 4 * t:68 + 4 * t])
                        w, h, fmt = tex.get(textures[idx].lower()) or (0, 0, -1)
                        ws &= 3; wt &= 3
                        p2 = lambda v: v and not v & (v - 1)
                        bad = " CLAMPED" if (ws == 2 or wt == 2) and not (p2(w) and p2(h)) else ""
                        print(f"  {m[:20].split(bytes(1))[0].decode()}: {textures[idx]} {w}x{h} GX format {fmt} S {WRAP[ws]} T {WRAP[wt]}{bad}")
