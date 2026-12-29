#pragma once
// Which part of a scene change gets the deeper audio queue (GXV_AUDIO_LOADQ_MS, platform/src/audio/ai_dsp.cpp).
namespace port {

// `selecting`: the star select is over the change. `holding`: it waits for the player with the stage load suspended. selectFix =
// GXV_AUDIO_LOADQ_SELECT; off (3.2.4) the whole star select got no deeper queue, its loads included.
inline bool SceneLoadDeepQueue(bool changing, bool selecting, bool holding, bool selectFix) {
    return changing && !(selectFix ? holding : selecting);
}

}  // namespace port
