"""Host unit tests for BrightObj / LensFlare map-collision occlusion (issues #16/#17)."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
BRIGHT_CPP = ROOT / "decomp/src/Game/MapObj/BrightObj.cpp"
LENSFLARE_CPP = ROOT / "decomp/src/Game/Screen/LensFlare.cpp"

HARNESS = r'''
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include "port/bright_occlude.h"

static void Require(bool ok, const char* msg) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

int main() {
    using port::bright::CoarseVerdict;
    using port::bright::DecideCoarseSamples;
    using port::bright::MakeOcclusionRay;
    using port::bright::MakeReverseOcclusionRay;
    using port::bright::RaySegment;

    // 1. Distant BrightSun (100,000 units away): clamped to 20,000 units, offset 10 units ahead of camera, reversible for two-sided KCL.
    {
        const RaySegment s = MakeOcclusionRay(0.0f, 100.0f, 0.0f, 0.0f, 100.0f, 100000.0f);
        Require(s.valid, "distant sun ray is valid");
        Require(std::fabs(s.sx) < 1e-4f && std::fabs(s.sy - 100.0f) < 1e-4f && std::fabs(s.sz - 10.0f) < 1e-4f, "start offset 10 units along ray");
        Require(std::fabs(s.dx) < 1e-4f && std::fabs(s.dy) < 1e-4f && std::fabs(s.dz - 20000.0f) < 1e-2f, "distant sun clamped to 20000 units");
        const RaySegment rev = MakeReverseOcclusionRay(s);
        Require(rev.valid, "reverse ray valid");
        Require(std::fabs(rev.sz - 20010.0f) < 1e-2f && std::fabs(rev.dz + 20000.0f) < 1e-2f, "reverse ray exact opposite");
    }

    // 2. Local BrightObj (500 units away with endMargin=100): stops outside lamp fixture radius so it never self-occludes.
    {
        const RaySegment s = MakeOcclusionRay(10.0f, 20.0f, 30.0f, 510.0f, 20.0f, 30.0f, 10.0f, 100.0f);
        Require(s.valid, "local bright object ray is valid");
        Require(std::fabs(s.sx - 20.0f) < 1e-4f, "starts 10 units from camera");
        Require(std::fabs(s.dx - 390.0f) < 1e-3f && std::fabs(s.dy) < 1e-4f && std::fabs(s.dz) < 1e-4f, "stops 100 units before target");
    }

    // 3. Target right at camera / within near+end margin -> invalid (treated as unoccluded, no zero-length raycast).
    {
        Require(!MakeOcclusionRay(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f).valid, "coincident camera and target");
        Require(!MakeOcclusionRay(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 19.5f).valid, "within start+end margin");
        Require(!MakeReverseOcclusionRay(RaySegment{0, 0, 0, 0, 0, 0, false}).valid, "invalid forward gives invalid reverse");
    }

    // 4. Non-finite coordinates are rejected safely.
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        Require(!MakeOcclusionRay(nan, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f).valid, "NaN camera rejected");
        Require(!MakeOcclusionRay(0.0f, 0.0f, 0.0f, inf, 0.0f, 0.0f).valid, "Inf target rejected");
    }

    // 5. Diagonal 3D ray preserves exact unit direction.
    {
        const RaySegment s = MakeOcclusionRay(0.0f, 0.0f, 0.0f, 300.0f, 400.0f, 0.0f);
        Require(s.valid, "diagonal ray valid");
        Require(std::fabs(s.sx - 6.0f) < 1e-3f && std::fabs(s.sy - 8.0f) < 1e-3f, "diagonal start offset");
        const float len = std::sqrt(s.dx * s.dx + s.dy * s.dy + s.dz * s.dz);
        Require(std::fabs(len - 480.0f) < 1e-2f, "diagonal length equals dist - 20");
    }

    // 6. Coarse-to-fine 5-point decision short-circuits only on unanimous on-screen agreement.
    {
        Require(DecideCoarseSamples(5, 0) == CoarseVerdict::AllOccluded, "5/5 occluded short-circuits");
        Require(DecideCoarseSamples(5, 5) == CoarseVerdict::AllVisible, "5/5 visible short-circuits");
        Require(DecideCoarseSamples(5, 3) == CoarseVerdict::Refine, "partial occlusion refines to 17");
        Require(DecideCoarseSamples(4, 0) == CoarseVerdict::Refine, "partially off-screen refines to 17");
        Require(DecideCoarseSamples(4, 4) == CoarseVerdict::Refine, "4/5 on-screen refines to 17");
    }

    std::puts("ok");
    return 0;
}
'''


class BrightOccludeTests(unittest.TestCase):
    def test_ray_segment_geometry(self):
        cxx = os.environ.get("CXX", "clang++")
        if not shutil.which(cxx):
            raise unittest.SkipTest("host C++17 compiler required")
        with tempfile.TemporaryDirectory(prefix="bright-occlude-") as td:
            src = Path(td) / "test.cpp"
            exe = Path(td) / "test"
            src.write_text(HARNESS)
            subprocess.run([cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                            "-I" + str(ROOT / "platform/include"), str(src), "-o", str(exe)],
                           check=True, capture_output=True, text=True)
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=" + ("0" if sys.platform == "darwin" else "1"),
                       UBSAN_OPTIONS="halt_on_error=1")
            res = subprocess.run([str(exe)], env=env, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(res.stdout.strip(), "ok")

    def test_lensflare_evaluates_occlusion_on_main_thread_only_when_vgx_peek_is_const(self):
        bright = BRIGHT_CPP.read_text()
        flare = LENSFLARE_CPP.read_text()
        self.assertIn("GXV_BRIGHT_OCCLUDE", bright)
        self.assertIn("__PortGXPeekConst", bright)
        self.assertIn("Collision::checkStrikeLineToMap", bright)
        self.assertIn("CollisionFloorCode_Glass", bright)
        self.assertIn("MakeReverseOcclusionRay", bright)
        self.assertIn("DecideCoarseSamples", bright)
        self.assertIn("vec.z >= -1e-3f", bright)
        self.assertIn("MR::isExistSceneObj(SceneObj_CollisionDirector)", bright)
        self.assertIn("empty.mMaxBrightness = 1;", bright)
        self.assertIn("fallbackAxis", bright)
        self.assertIn("calcPortSunPos", bright)
        self.assertIn("calcBrightInfoByMapCollision", flare)
        self.assertIn("portBrightOccludeEnabled()", flare)

    def test_issue43_ab_switches_default_to_the_shipped_behaviour(self):
        # GXV_BRIGHT_GLASS and GXV_LENSFLARE are testers' switches: unset (or any value but 0) keeps glass see-through and the flare on.
        bright = BRIGHT_CPP.read_text()
        flare = LENSFLARE_CPP.read_text()
        self.assertIn('getenv("GXV_BRIGHT_GLASS")', bright)
        self.assertIn("(e && *e && std::atoi(e) == 0) ? 0 : 1", bright)
        self.assertIn("if (!portBrightGlassThrough() || port::glarebisect::Is(port::glarebisect::kGlassWall)) {", bright)
        self.assertIn('getenv("GXV_LENSFLARE")', flare)
        self.assertIn("(e && *e && std::atoi(e) == 0) ? 0 : 1", flare)
        self.assertIn('"glare: flare area', flare)

    def test_issue50_cold_water_is_one_copy_and_batched_quads(self):
        # The cold-water strip loop (115 EFB copies and 456 line draws a picture) must stay out of the port build.
        src = (ROOT / "decomp/src/Game/Player/MarioActorSpecialDraw.cpp").read_text()
        start = src.index("void MarioActor::drawColdWaterDamage() const {")
        end = src.index("void MarioActor::setRasterScroll")
        body = src[start:end]
        port = body[:body.index("#else")]
        self.assertEqual(port.count("GXCopyTex("), 1)
        self.assertNotIn("GXDrawDone", port)
        self.assertNotIn("GX_LINES", port)
        self.assertIn("GX_QUADS", port)


if __name__ == "__main__":
    unittest.main()
