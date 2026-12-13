// GXV_WARM_NOCHURN (platform/vgx/src/vgx_backend_gl.cpp WarmNoChurn): the generic deferred warm-up stops at its reserve of vitaGL's
// program slots instead of having the capacity service delete old programs, 4 a quiet frame, to link more of a list that never fits.
// Host build against the GL stub, as the console builds it (__VGX_VITA__: vitaGL's finite program table, simulated here). The switch
// is read once, so each setting is its own run: `vgx_warm_nochurn churn` (unset: the deletes happen) and `vgx_warm_nochurn nochurn`.
//   tools/test_vgx_warm_nochurn.sh
// Reuse the stage warm-up's current Vita GL, program-table and scene stubs.
#define main stage_warm_fixture_main
#include "vgx_stage_warm.cpp"
#undef main

static CmdBuf WarmList(uint64_t frame, unsigned count) {
    CmdBuf b = Frame(frame, 0, 0);
    for (unsigned i = 0; i < count; ++i) b.warm.push_back({CMD_PROGRAM, (static_cast<uint32_t>(i / 64) << 16) | (i % 64)});
    return b;
}

int main(int argc, char** argv) {
    Require(argc == 2, "usage: vgx_warm_nochurn churn|nochurn");
    const bool nochurn = std::strcmp(argv[1], "nochurn") == 0;
    if (nochurn) setenv("GXV_WARM_NOCHURN", "1", 1); else unsetenv("GXV_WARM_NOCHURN");
    setenv("GXV_STAGEWARM", "0", 1);
    setenv("GXV_WARM_RESERVE", "8", 1);
    setenv("GXV_MAXPROGRAMS", "1000", 1);  // (a map limit above the table: only the warm-up's capacity service deletes)
    setenv("GXV_WARM_BACKOFF", "0", 1);
    tableSize = 64;
    Require(Init(32, 32), "back end initialised against the GL stub");
    RegisterAll();
    SetWarmBudget(1000.0);
    uint64_t frame = 1;
    scene = 0xA; loading = 0; quiet = 1;
    // A generic warm-up list of 200 programs (4 vertex x 50 fragment shaders), far more than the 64 - 8 slots it may use.
    Execute(WarmList(frame++, 200));
    const unsigned linkedFirst = static_cast<unsigned>(g_programs.size());
    Require(linkedFirst == 64 - 8, "the warm-up links up to its reserve");
    // 800 quiet frames later (the programs are 600 frames old: victims of the capacity service).
    unsigned deletes = 0;
    for (int i = 0; i < 800; ++i) {
        Execute(Frame(frame++, 0, 0));
        deletes += g_stQuiet.deletes;
        g_stQuiet = StutterCosts{};
    }
    std::printf("%s: %u programs linked at first, %u deletes in 800 quiet frames, %u linked now, warm-up units left %u\n", argv[1], linkedFirst,
                deletes, static_cast<unsigned>(g_programs.size()), WarmPending());
    if (nochurn) {
        Require(deletes == 0, "no program deleted for the generic warm-up");
        Require(vglGetFreeProgramSlots() == 8, "the reserve stays free");
    } else {
        Require(deletes > 0, "without the switch the capacity service churns (the behaviour the switch removes)");
    }
    // A draw still gets its program at once (the reserve), and with the table full a draw still reclaims (unchanged).
    quiet = 0;
    Execute(Frame(frame++, 0, 4));
    for (unsigned i = 0; i < 4; ++i) Require(g_programs.count((1u << 16) | i) && g_programs.at((1u << 16) | i).ok, "a draw's program is linked");
    std::printf("PASS warm-up %s\n", argv[1]);
    return 0;
}
