#pragma once
#include <cstdint>

// Host fixture declarations only; this does not validate the Vita SDK ABI.
struct SceGxmNotification {
    volatile unsigned int* address;
    std::uint32_t value;
};

// (GXV_MIDFLUSH in vgx_backend_gl.cpp) the context and program types and the mid-scene flush, as names only
struct SceGxmContext;
struct SceGxmFragmentProgram;
struct SceGxmVertexProgram;
struct SceGxmSyncObject;
enum { SCE_GXM_MIDSCENE_PRESERVE_DEFAULT_UNIFORM_BUFFERS = 0x00000001u };
// (midflush31) the test's handle on the flush: its return value (a failure), how many were made, and a hook run at each one
inline int g_stubMidRc = 0, g_stubMidCalls = 0;
inline void (*g_stubMidHook)() = nullptr;
inline int sceGxmMidSceneFlush(SceGxmContext*, unsigned int, SceGxmSyncObject*, const SceGxmNotification*) {
    if (g_stubMidRc >= 0) { ++g_stubMidCalls; if (g_stubMidHook) g_stubMidHook(); }
    return g_stubMidRc;
}
// Template fallback so host tests that do not define their own extern "C" sceGxmFinish(SceGxmContext*)
// compile and link cleanly, while tests defining a concrete sceGxmFinish still win overload resolution.
template <class T = SceGxmContext>
inline void sceGxmFinish(T*) {}

// (GXV_BE_PREP, vgx_be_prep.inc) a program parameter and the default uniform buffers the context holds, as the tests' vitaGL models keep them
enum SceGxmParameterType { SCE_GXM_PARAMETER_TYPE_F32, SCE_GXM_PARAMETER_TYPE_F16 };
struct SceGxmProgramParameter { SceGxmParameterType type; unsigned components, arraySize, resourceIndex; };
inline SceGxmParameterType sceGxmProgramParameterGetType(const SceGxmProgramParameter* p) { return p->type; }
inline unsigned sceGxmProgramParameterGetComponentCount(const SceGxmProgramParameter* p) { return p->components; }
inline unsigned sceGxmProgramParameterGetArraySize(const SceGxmProgramParameter* p) { return p->arraySize; }
inline unsigned sceGxmProgramParameterGetResourceIndex(const SceGxmProgramParameter* p) { return p->resourceIndex; }
inline const void *g_stubVertexUniforms = nullptr, *g_stubFragmentUniforms = nullptr;
inline int sceGxmSetVertexDefaultUniformBuffer(SceGxmContext*, const void* b) { g_stubVertexUniforms = b; return 0; }
inline int sceGxmSetFragmentDefaultUniformBuffer(SceGxmContext*, const void* b) { g_stubFragmentUniforms = b; return 0; }
