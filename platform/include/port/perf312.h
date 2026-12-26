#pragma once
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace port::perf312 {

// The private 3.1.2 candidate runs the CPU changes together. Individual env
// overrides win, including zero. Do not promote these to release defaults
// without the matched hardware test. Early GPU submission is a separate arm.
inline int Bundle() {
    const char* v = std::getenv("GXV_PERF312");
    if (!v) return 1;
    return std::strcmp(v, "2") == 0 ? 2 : std::strcmp(v, "1") == 0 ? 1 : 0;
}

// GXV_PERF_LITE (lite312; default 0): the owner's "barely noticeable" Performance-only set for the CPU-bound and GPU-bound heavy views. 0 off. 1 the three
// render-only cuts below. 2 level 1 plus the hub's existing level-3 draw cuts as the stage presets' base class (vgx_stagepreset.h LoadLite). Never in Quality, never
// when the picture mode, the target or the cap says the 60 mode is not in force (the same test as every other Performance-only default here), and every key it writes
// is setenv(...,0): env.txt wins, and a stage preset that names the key still wins over the environment. All three level-1 items are render-only (no game state), so
// they are the same in a lockstep session. The effective level is written to GXV_PERF_LITE_EFF for the back end and the log.
inline int Lite() {
    const char* v = std::getenv("GXV_PERF_LITE");
    if (!v) return 0;
    return std::strcmp(v, "2") == 0 ? 2 : std::strcmp(v, "1") == 0 ? 1 : 0;
}

inline void Apply(int mode) {
    if (!mode) return;
    const char* compare = mode == 2 ? "2" : "1";
    setenv("GXV_BCK_ACTIVE", compare, 0);
    // anim312: key-animation joint transforms shared by models at the same animation and frame within a turn. Exact (a pure function of
    // its inputs; verified by tools/test_bck_share.sh); a window with fewer than 1 repeat in 10 pauses the table. 2 compares every hit.
    setenv("GXV_BCK_SHARE", compare, 0);
    // Join complete, identical water rows. Verification builds retain
    // the original submissions and compare every indexed vertex.
    setenv("GXV_OCEAN_GRID", compare, 0);
    // The ocean's 625 points sent once, as one grid, instead of 24 strips (port/ocean_mesh.h; host: tools/test_ocean_mesh.sh and
    // tools/test_vgx_ocean_grid_stream.sh: the same vertex bytes and triangle list). 2: the strips, and the seams are checked.
    // The marine snow's quads of a cell in one primitive (never above the front end's CPU-transform limit; host:
    // tools/test_marine_clip.sh and tools/test_vgx_marine_batch_stream.sh: the same records). Verification keeps the single quads.
    // Off until asked for: the cut of unseen columns (the test costs more than it saves on the host) and the folded water tail
    // (shader text: needs the console's compiler).
    setenv("GXV_OCEAN_MESH", compare, 0);
    setenv("GXV_MARINE_BATCH", mode == 1 ? "1" : "0", 0);
    setenv("GXV_OCEAN_VIS", "0", 0);
    // The snow with no colour channel (one record instead of one a cell; pictures equal on Mesa, tools/test_vgx_marine_snow_gl.sh):
    // another shader pair than the snow's own, so off until a console comparison.
    setenv("GXV_MARINE_FOLD", "0", 0);
    setenv("GXV_SL_BANK", compare, 0);
    setenv("GXV_DECODE_X4", compare, 0);
    setenv("GXV_MARINE_CULL", compare, 0);
    setenv("GXV_TEXUP_WC", compare, 0);
    // Exact: a grey RGBA8 texture (a palette with an IA8 palette, grey 565 / 5A3 / RGBA8) is stored as LA88, which samples (L, L, L, A). Half the bytes.
    setenv("GXV_GREY_LA88", compare, 0);
    // Join only cold, rigid strips that share state. Keep original
    // submissions in verification mode to compare with the decoder.
    setenv("GXV_DL_STRIP_RUN", mode == 1 ? "1" : "0", 0);
    for (const char* name : {"GXV_OCEAN_PACK", "GXV_DYN_EARLY", "GXV_STATE_BURST", "GXV_MERGE_FAST", "GXV_UNI_SMALL", "GXV_HUDRETAIN"})
        setenv(name, compare, 0);
    // Publishing twice would not be a valid FIFO oracle.
    setenv("GXV_SEG_TRYDRAW", "1", 0);
    setenv("GXV_SEG_CARRY", compare, 0);
    setenv("GXV_MSAA_CORNER_GUARD", "1", 0);
    // Off by default (3.1.2 review): GXV_DEPTH_ONLY_KILL never fired on the console (0 accepted clears in 22 windows) and drops the depth
    // load with no fallback when the clear quad is skipped; GXV_REALTIME312 cuts the speed guard's grace after a screen opens from 3000 to
    // 750 ms, so more pictures are left out during first-use work. Both stay available by env for an A/B.
    setenv("GXV_DEPTH_ONLY_KILL", "0", 0);
    // rgraph (vgx_rgraph.h, vgx_backend_gl.cpp namespace rg): the game's proven constant depth clears count as whole-depth overwrites in the EFB depth plan
    // wherever they are in the picture (the scene an image effect's capture begins before MR::clearZBuffer loads no depth, the scene before it stores none), with
    // the stencil's span kept whole and a fallback clear when the quad is not drawn. Host-proven (tools/test_rgraph.sh, tools/test_rgraph_backend.sh); off until
    // the console A/B (GXV_RG_ZCLEAR=1). The compare bundle counts what it would do and writes the "rgraph:" census.
    setenv("GXV_RG_ZCLEAR", mode == 2 ? "2" : "0", 0);
    setenv("GXV_RGRAPH", mode == 2 ? "1" : "0", 0);
    setenv("GXV_TALLY_REUSE", "1", 0);
    setenv("GXV_REALTIME312", "0", 0);
    setenv("GXV_SPLIT_PHASED", "1", 0);
    if (mode == 2) setenv("GXV_STAGEBUILD_VERIFY", "1", 0);
}

// Apply only after the saved settings and any launch overrides are known.
// A single-sample surface is NOT evidence of Performance: Quality may
// have stepped down, including during the uncapped diagnostic.
inline void ApplyPicture(int mode) {
    const char* picture = std::getenv("GXV_PICTURE_MODE");
    const char* target = std::getenv("GXV_AUTOQ_TARGET");
    const char* cap = std::getenv("GXV_FPS_LIMIT");
    const bool perf = mode && picture && !std::strcmp(picture, "60") &&
                      target && !std::strcmp(target, "60") &&
                      (!cap || !std::strcmp(cap, "0") || !std::strcmp(cap, "60"));
    // The larger batches and particle worker passed parity but did not
    // establish a Performance win. Keep the 4-strip path at 60. In
    // Quality an undrawn turn can supersede the last wave projection.
    const bool quality = mode && picture && !std::strcmp(picture, "30");
    setenv("GXV_OCEAN_ROWS", quality || mode == 2 ? "24" : "4", 0);
    // Off by default (3.1.2 review): the Quality water deferral and the particle look on the worker have no Quality console result yet.
    setenv("GXV_OCEAN_DEFER", "0", 0);
    setenv("GXV_PTCL_LOOKPAR", mode == 2 ? "2" : "0", 0);
    setenv("GXV_TILESAVE", perf ? (mode == 2 ? "2" : "1") : "0", 0);
    // pace312b deadline model (hrw_mp.h): still only plain 60 or an even 30, but a failed trial no longer waits out a 20 s back-off when the measured costs fit,
    // and a first use / stall second is no evidence. ab7 console (Beach Bowl, 2 rounds): 47.8 fps against 42.5, the other stages unchanged. env.txt =0 restores the old rules.
    setenv("GXV_EVEN60_DEADLINE", perf ? "1" : "0", 0);
    // pace2 / pace312 together: a turn is left out as late only when a refresh was really lost (GXV_SIM_EXACT=1), and a front-end spike that costs no
    // picture gets one more queue slot instead of a dropped turn (GXV_SPIKE_ABSORB=2, credit only, no added latency). Neither runs in Quality, at an even 30
    // or in a lockstep session. Console (Beach Bowl): with both, 4 of 4 runs held about 48-50 fps (ab7 N5T x2, ab9 B8SE x2); without, 2 of 8 runs did (the
    // rest sat at the even 30 for 10-20 s). Honey Hive and the other stages unchanged.
    setenv("GXV_SIM_EXACT", perf ? "1" : "0", 0);
    setenv("GXV_SPIKE_ABSORB", perf ? "2" : "0", 0);
    // A late picture at plain 60 is paid for with one turn without a picture, not with 32 pictures at the back end's old limit (frame_pace.h PresentSync::PayAllowance; tests/pending_pay_model.cpp:
    // one long GPU picture 18 missed refreshes -> 1; a GPU at 17.5 ms 48.8 -> 57.1 fps, at 19 ms 46.2 -> 52.6; up to 0.7 of a refresh more latency while the GPU is over). 0 = as before.
    setenv("GXV_PENDING_PAY", perf ? "1" : "0", 0);
    // A turn one refresh late draws and takes no retrace while the display has room for it (perf.cpp TurnElasticWanted; tests/turn_elastic_model.cpp). 0 = left out as before.
    setenv("GXV_TURN_ELASTIC", perf ? "1" : "0", 0);
    // Trials, off by default (3.1.2 review: no matched console win; the R18 pacing pair measured lower than R17). Each can be turned on
    // by env for an A/B: the 60 <-> 30 recheck rules, the flat mip filter (no console picture comparison yet) and the particle resume.
    setenv("GXV_TRIAL_RECHECK", "0", 0);
    setenv("GXV_TRIAL_STALL", "0", 0);
    setenv("GXV_FLAT_MIP", "0", 0);
    setenv("GXV_PTCL_RESUME", "0", 0);
    // lite312: what the level means is written once, here. The entry's own "0" defaults for these keys were removed so that a setenv(...,0) here is not shadowed
    // (the code defaults are the same 0).
    const int lite = perf ? Lite() : 0;
    setenv("GXV_PERF_LITE_EFF", lite == 2 ? "2" : lite == 1 ? "1" : "0", 1);
    if (lite) {
        setenv("GXV_TINYRUN", "1", 0);       // the front end leaves out a rigid static run whose box projects under 2 px^2 of the 640x456 picture (a speck)
        setenv("GXV_FUR25", "1", 0);         // fur shells closer than 0.75 px merged with their alpha kept; full detail within 15 m of the camera and 7 m of the player
        setenv("GXV_WATER_HALFCAP", "perf", 0);   // the underwater filter's capture at 480x272 (decided when the stage's filter is made)
    }
    (void)perf;
}

// Request the entire Quality fan-out BEFORE Settings, never just the AA rung
// over Performance. This diagnostic is process-only, not a third menu mode.
inline bool Probe() {
    const char* value = std::getenv("GXV_Q60_PROBE");
    if (!value || std::strcmp(value, "1") != 0) return false;
    setenv("GXV_PICTURE_MODE", "30", 1);
    setenv("GXV_AUTOQ_TARGET", "60", 1);
    setenv("GXV_AUTOQ_START", "7", 1);
    setenv("GXV_AUTOQ_MAX", "7", 1);
    setenv("GXV_ANISO", "4", 1);
    for (const char* name : {"GXV_AUTOQ", "GXV_AUTOQ_MSAA", "GXV_Q30_MSAA", "GXV_Q30_FULLFX", "GXV_STAGE_PRESETS"})
        setenv(name, "1", 1);
    for (const char* name : {"GXV_FPS_LIMIT", "GXV_PACE", "GXV_STEADY30", "GXV_HRW", "GXV_HRW_EVEN60",
                             "GXV_Q30_LOCK", "GXV_PERF_BUDGET", "GXV_AUTOQ_OVERLOAD", "GXV_AUTOQ_SHED",
                             "GXV_AUTOQ_FAST60", "GXV_AUTOQ_ANISO", "GXV_AUTOQ_FXSTEP", "GXV_FXHALF",
                             "GXV_PASSHALF", "GXV_AUTOQ_CYCLE"})
        setenv(name, "0", 1);
    unsetenv("GXV_AUTOQ_LEVEL"); // a forced level disables the GPU timing clock
    return true;
}
} // namespace port::perf312
