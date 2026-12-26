// The screen-capture texture and what reads it: tools/test_capture_stale.sh builds this with the game's own CaptureScreenDirector.cpp and CameraCover.cpp; everything they call is a stub here.
// A "picture" is a number: g_efb is what the EFB holds, g_tex what the capture texture holds.
//  (1) GXV_CAPTURE_FRESH: a scene destroyed inside a camera cover, then the file select, then another save. With 0 the old scene's picture is read; with 1 never.
//  (2) a control: a normal hop still covers the screen with the picture before the hop.
#include "Game/Camera/CameraCover.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Screen/CaptureScreenDirector.hpp"
#include "Game/Screen/ImageEffectLocalUtil.hpp"
#include "Game/Util.hpp"
#include <JSystem/JUtility/JUTTexture.hpp>
#include <JSystem/JUtility/JUTVideo.hpp>
#include <new>

static int g_efb = 0, g_tex = -1, g_covered = -1, g_logs = 0;
static CaptureScreenDirector* g_dir = nullptr;
static CameraCover* g_cover = nullptr;
static CaptureScreenActor* g_camActor = nullptr;

NameObj::NameObj(const char* n) : mName(n), mFlag(0), mExecutorIdx(-1) {}
NameObj::~NameObj() {}
void NameObj::init(const JMapInfoIter&) {}
void NameObj::initAfterPlacement() {}
void NameObj::movement() {}
void NameObj::draw() const {}
void NameObj::calcAnim() {}
void NameObj::calcViewAndEntry() {}
void NameObj::initWithoutIter() {}
alignas(16) static unsigned char g_video[4096];
static GXRenderModeObj g_mode;
JUTVideo* JUTVideo::sManager = reinterpret_cast< JUTVideo* >(g_video);
JUTTexture::JUTTexture(int, int, GXTexFmt) {}
JUTTexture::~JUTTexture() {}
void JUTTexture::storeTIMG(const ResTIMG*, u8) {}
void JUTTexture::capture(int, int, GXTexFmt, bool, GXBool) { g_tex = g_efb; }
extern "C" {
void GXSetCopyFilter(GXBool, const u8[12][2], GXBool, const u8[7]) {}
void port_gx_marker(u32) {}
}
void port_log_summary(const char*, ...) { ++g_logs; }
void CategoryList::execute(MR::DrawType) { g_camActor->draw(); }  // (only CameraCover::movement calls it here: DrawType_CaptureScreenCamera)
namespace ImageEffectLocalUtil {
void setupDrawTexture() {}
void drawTexture(JUTTexture*, s32, s32, u8, ETexDrawType) { g_covered = g_tex; }
}
namespace MR {
CurrentHeapRestorer::CurrentHeapRestorer(JKRHeap*) {}
CurrentHeapRestorer::~CurrentHeapRestorer() {}
JKRExpHeap* getStationedHeapGDDR3() { return nullptr; }
const char* getCurrentStageName() { return "Stage"; }
s32 getCurrentScenarioNo() { return 1; }
void connectToScene(NameObj* o, int, int, int, int) { if (CaptureScreenActor* a = dynamic_cast< CaptureScreenActor* >(o)) g_camActor = a; }
NameObjGroup* joinToNameObjGroup(NameObj*, const char*) { return nullptr; }
const ResTIMG* getScreenResTIMG() { return nullptr; }
void startToCaptureScreen(const char* n) { g_dir->requestCaptureTiming(n); }
void endToCaptureScreen(const char* n) { g_dir->invalidateCaptureTiming(n); }
void captureScreenIfAllow(const char* n) { g_dir->captureIfAllow(n); }
alignas(16) static unsigned char g_mtx[sizeof(TPos3f)];
const TPos3f& getCameraInvViewMtx() { return *reinterpret_cast< const TPos3f* >(g_mtx); }
}

static int g_scene = 0, g_turn = 0, g_worstReader = 0, g_worstCover = 0;
// One turn: the picture (scene * 1000 + turn) with its Indirect capture and a refraction reader, the cover, then the update.
static void Turn(bool hop) {
    const int now = g_scene * 1000 + ++g_turn;
    g_efb = now;
    g_dir->captureIfAllow("Indirect");
    if (g_tex / 1000 != g_scene) ++g_worstReader;  // (haze, water and IndDummy models sample it here)
    g_covered = -1;
    g_cover->draw();
    if (g_covered >= 0 && g_covered / 1000 != g_scene) ++g_worstCover;
    if (hop) g_cover->cover(2);
    g_cover->movement();
}
static void NewScene(int n) {
    if (g_cover) { g_dir->portSceneGone(); delete g_cover; }
    g_scene = n; g_turn = 0;
    g_cover = new CameraCover("c");
}
int main() {
    GXRenderModeObj* mode = &g_mode;
    memcpy(g_video + sizeof(void*), &mode, sizeof mode);  // (JUTVideo::mRenderObj, right after the vtable pointer)
    g_dir = new CaptureScreenDirector();
    // control: a normal hop shows the picture before it, while it lasts
    NewScene(1);
    for (int i = 0; i < 5; ++i) Turn(false);
    Turn(true);
    const int before = g_efb;
    Turn(false);
    const int shown = g_covered;
    for (int i = 0; i < 5; ++i) Turn(false);
    const bool control = shown == before && g_covered == -1 && g_worstReader == 0 && g_worstCover == 0;
    // the save A scene goes one turn after a hop; file select; save B with a hop
    Turn(true);
    NewScene(2);
    for (int i = 0; i < 30; ++i) Turn(false);
    const int readFileSelect = g_worstReader;
    NewScene(3);
    g_worstReader = 0;
    for (int i = 0; i < 20; ++i) Turn(i == 10);
    const char* e = getenv("GXV_CAPTURE_FRESH");
    const bool off = e && *e == '0';
    const bool stale = readFileSelect > 0 && g_worstReader > 0 && g_worstCover > 0;
    const bool clean = readFileSelect == 0 && g_worstReader == 0 && g_worstCover == 0;
    printf("GXV_CAPTURE_FRESH=%s: control %s; old scene's picture read: file select %d turns, next save %d turns, full-screen covers %d; log lines %d; texture ends with scene %d\n",
           off ? "0" : "1", control ? "ok" : "BAD", readFileSelect, g_worstReader, g_worstCover, g_logs, g_tex / 1000);
    return control && (off ? stale : clean && g_logs == 1) ? 0 : 1;
}
