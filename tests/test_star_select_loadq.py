#!/usr/bin/env python3
"""The star select's part of GXV_AUDIO_LOADQ_SELECT: compiles isExecForeground, isScenarioSelecting and portIsHoldingForChoice as they stand
in ScenarioSelectScene.cpp and the condition of GameSystemSceneController.cpp, and runs them over every state of the star select."""
import os, re, shutil, subprocess, tempfile, unittest

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NERVES = ["Deactive", "InvalidScenarioSelect", "WaitStartScenarioSelect", "StartScenarioSelect", "WaitScenarioSelect", "WaitResumeInitializeThread",
          "WaitInitializeEnd", "WaitDisappearLayout", "WaitResumeInitializeThreadIfRequestedReset", "WaitResumeInitializeThreadIfCanceledSelect"]
HARNESS = r"""
#include <cstdio>
#include <cstdlib>
#include "port/audio_load_scene.h"
enum { %(enum)s, GameSystemSceneControllerNormal, Other, Count };
#define GET_NERVE(scene, name) name
static bool gSuspended; static int gHints;
namespace MR { static bool isSuspendedAsyncExecuteThread(const char*) { return gSuspended; } }
extern "C" void port_audio_load_hint(void) { ++gHints; }
struct ScenarioSelectScene {
    int _14, _15, nerve;
    bool isNerve(int n) const { return n == nerve; }
    bool isExecForeground() const; bool isScenarioSelecting() const; bool portIsHoldingForChoice() const;
};
%(scene)s
struct Controller {
    int nerve; ScenarioSelectScene* mScenarioSelectScene;
    bool isCurrentNerve(int n) const { return n == nerve; }
    void turn() {
%(rule)s
    }
};
int main(int argc, char** argv) {
    const bool fix = std::atoi(argv[1]) != 0; int bad = 0, cases = 0;
    for (int n = 0; n < GameSystemSceneControllerNormal; ++n) for (int made = 0; made < 2; ++made) for (int back = 0; back < 2; ++back)
    for (int susp = 0; susp < 2; ++susp) for (int play = 0; play < 2; ++play) {
        ScenarioSelectScene s{made, back, n}; gSuspended = susp; gHints = 0;
        Controller c{play ? GameSystemSceneControllerNormal : Other, &s}; c.turn();
        const bool shown = made && !back && n != ScenarioSelectSceneNrvDeactive;
        const bool asks = n == ScenarioSelectSceneNrvInvalidScenarioSelect || n == ScenarioSelectSceneNrvWaitStartScenarioSelect ||
                          n == ScenarioSelectSceneNrvStartScenarioSelect || n == ScenarioSelectSceneNrvWaitScenarioSelect;
        // 3.2.4: none while the star select is up. Fixed: none while it waits for the player and the load is suspended.
        const bool none = play || (fix ? shown && asks && susp : shown && n != ScenarioSelectSceneNrvWaitDisappearLayout);
        ++cases;
        if ((gHints != 0) == none) { ++bad; std::printf("nerve %%d made %%d background %%d suspended %%d play %%d: hint %%d\n", n, made, back, susp, play, gHints); }
    }
    std::printf("star select load queue: %%d states, %%d wrong\n", cases, bad);
    return bad != 0;
}
"""


class StarSelectLoadQueue(unittest.TestCase):
    def test_states(self):
        with open(os.path.join(root, "decomp/src/Game/Scene/ScenarioSelectScene.cpp")) as f:
            scene = f.read()
        with open(os.path.join(root, "decomp/src/Game/System/GameSystemSceneController.cpp")) as f:
            ctrl = f.read()
        self.assertEqual(set(NERVES), set(re.findall(r"NEW_NERVE\(ScenarioSelectSceneNrv(\w+),", scene)))   # (a new state must be judged here too)
        bodies = "\n".join(re.search(r"bool ScenarioSelectScene::%s\(\) const \{.*?\n\}\n" % n, scene, re.S).group(0)
                           for n in ("isExecForeground", "isScenarioSelecting", "portIsHoldingForChoice"))
        turn = ctrl[ctrl.index("void GameSystemSceneController::checkRequestAndChangeScene()"):]
        rule = re.search(r"#ifdef TARGET_PC\n(.*?)#endif\n", turn, re.S).group(1)
        self.assertIn("port_audio_load_hint();", rule)
        cxx = os.environ.get("CXX") or shutil.which("clang++") or shutil.which("g++")
        with tempfile.TemporaryDirectory() as tmp:
            cpp, exe = os.path.join(tmp, "t.cpp"), os.path.join(tmp, "t")
            with open(cpp, "w") as f:
                f.write(HARNESS % {"enum": ", ".join("ScenarioSelectSceneNrv" + n for n in NERVES), "scene": bodies, "rule": rule})
            subprocess.run([cxx, "-std=c++20", "-O1", "-I" + os.path.join(root, "platform/include"), cpp, "-o", exe], check=True)
            for value, fix in ((None, "1"), ("1", "1"), ("0", "0")):
                env = {k: v for k, v in os.environ.items() if k != "GXV_AUDIO_LOADQ_SELECT"}
                if value is not None:
                    env["GXV_AUDIO_LOADQ_SELECT"] = value
                r = subprocess.run([exe, fix], env=env, capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stdout)


if __name__ == "__main__":
    unittest.main()
