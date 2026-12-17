# Building

How to build the game executable and the VPK from this source. Players don't need any of this.

## 1. vitaGL

The 3.2 port links a patched vitaGL (`vdeps-32`). [tools/vitagl](../tools/vitagl/README.md) builds it cleanly from an upstream [Rinnegatamante/vitaGL](https://github.com/Rinnegatamante/vitaGL) clone (`9bf3e3f4e55efd1f4a191b179144f7f9a98cd925` + patches `0001`–`0060` + `LAZY_CLEAR` and Wave 7 defines) and produces a complete `VGL_DEPS` folder:

```sh
git clone https://github.com/Rinnegatamante/vitaGL vitagl-upstream
VITASDK=/opt/vitasdk VGL_UPSTREAM=vitagl-upstream VGL_LIBS=/path/to/vita-libs \
  tools/vitagl/build-release.sh vdeps-32  # -> build/vitagl/vdeps-32 (default variant)
```

`build/vitagl/vdeps-32/lib/libvitaGL.a` compiles in `GXV_SHADER_CACHE_READER` (`port_vgx_shader_cache_reader_driver_v1`) directly.

## 2. eboot.bin

[tools/vgx_build](../tools/vgx_build/README.md) builds the game (ThinLTO), the runtime and renderer,
and links `eboot.bin`. Pass `--shader-reader "$VGL_DEPS/lib/libvitaGL.a"` (or set `VGL_SHADER_READER_ARCHIVE="$VGL_DEPS/lib/libvitaGL.a"`):

```sh
export VITASDK=/opt/vitasdk VGL_DEPS=$PWD/build/vitagl/vdeps-32
python3 -I tools/vgx_build/build.py check
python3 -I tools/vgx_build/build.py all --build-dir /build --jobs 4 \
  --shader-reader "$VGL_DEPS/lib/libvitaGL.a"
```

The result is `/build/vita-vgx-game/eboot.bin`, the player build (no diagnostics or log file).
Toolchain: Clang, `ld.lld` and `llvm-ar` 18.1.3 for the game and runtime, VitaSDK GCC 15.2.0 for
the link. On a case-sensitive file system the driver adds a small include shim for the dozen
`#include` lines whose case differs from the file name; nothing in `decomp/` is edited.

## Packaging

The release VPK (`Galaxy-Vita.vpk`, title ID `SMGV00001`) holds:

| Member | Where it comes from |
| --- | --- |
| `eboot.bin` | the build above |
| `sce_sys/param.sfo`, `sce_sys/livearea/contents/template.xml` | `vita/vgx-game` (CMake, `vita_create_vpk`) |
| `sce_sys/icon0.png`, `pic0.png`, `livearea/contents/bg.png`, `startup.png`, `settings.png` | C182: use the five chosen contributor PNGs directly from `vita/vgx-game/sce_sys/`. Do not regenerate them; see [ASSETS.md](ASSETS.md). |
| `shadercache/` | the compiled-shader seed: the shaders the port generates, compiled once with the Vita's own compiler, so the first launch has less to do. Its top folder also holds the two learned lists, copied from a console that has played the game: `shadercache/vgx_shaderlist.bin` (the programs linked behind the title) and `shadercache/vgx_stagewarm.bin` (per galaxy, the programs it draws; copy it from `ux0:data/smg/shadercache/` of the same console and build, so it matches the seed's `<key>`). The stage list is optional: without it the first visit to each galaxy has no load-time warm-up; the console merges it with its own (`GXV_STAGEWARM_PKG=0` ignores it). seedrun31/31b: the first-visit priorities and the old player seed are data in this file now, not code. `tools/pack24/refill_pack.py` puts them in every list it writes (with a stamp record); for a list or VPK made before, run `python3 -I tools/seedrun/stagetags.py vpk <in.vpk> <out.vpk>` (or `legacy <in> <out>` on the file). `stagetags.py check <file>` fails an untagged list, and the game logs `WARNING: the package's ... has no stagetags stamp` at start-up |

`cmake --build /build/vita-vgx-game` makes `smg-vgx.vpk` from the first three. The release adds
the seed to it, always through the tagging step (fix31): `python3 -I tools/vgx_build/build.py link --seed <seed VPK or
shadercache folder>` makes `<build-dir>/Galaxy-Vita.vpk` and fails unless `tools/seedrun/stagetags.py checkvpk` passes on it
(by hand: `stagetags.py package <smg-vgx.vpk> <seed> <out.vpk>`, then `stagetags.py checkvpk <out.vpk>`). A VPK without the seed works too; the console then compiles the shaders as the game
meets them and keeps them in `ux0:data/smg/shadercache/`.

## Developer Checks

- `python3 -m unittest discover -s tests`: release files, checksums, the build driver, the cooker
  layout and the install checker. These run anywhere with Python 3.
- `tools/test_*.sh`: host suites for the renderer, the automatic quality, the front-end split,
  the HD texture cache, the shader cache, the scheduler and more. Each script says what it needs
  in its header; several build against the VitaSDK headers or a matching vitaGL folder
  (`VITASDK`, `VGL_DEPS`), and a few run in an ARM container image.

None of these checks touch a Vita or game data. Gameplay checks happen on a console.

## Layout

| Path | What it is |
| --- | --- |
| `decomp/` | the Petari decompilation (game, JSystem, NW4R, RVL SDK) |
| `platform/` | the Wii SDK replacement, the GX layer and the vgx renderer (`platform/vgx/`) |
| `vita/runtime/` | Vita input, audio, memory and handheld controls |
| `vita/vgx-game/` | the `SMGV00001` link and package target |
| `vita/CMakeLists.txt` | the game-source build (`galaxy_vita_sources`) |
| `tools/cook/` | the game-data converter |
| `tools/vgx_build/`, `tools/vitagl/` | the build driver and the vitaGL recipe |
| `tools/hdtex/` | the optional HD texture pack builder |
| `tests/` | host tests |

`platform/desktop/`, `platform/android/`, `platform/src/xr/`, `armhf/` and the root `CMakeLists.txt`
are the desktop, Android/VR and ARM-harness builds the port grew from. They stay as reference
source and are not part of the Vita release.
