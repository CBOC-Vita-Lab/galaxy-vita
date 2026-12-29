// GXV_INDCAP_COVER (#60; vgx_draw.cpp MarkTransientCopies): the half rate of the "Indirect" capture against the size of what reads it, through the production front end and GLES back end
// on Mesa, no game data. Every picture the scene moves, is captured and read. TEST_READER: "large" a reader over the whole picture (the sea), "small" one of 1 % of it, "many" 4 of
// 1 %, "early" a large reader BEFORE the capture (it sees the picture before) beside a small one after it. tools/test_vgx_indcap_cover_gl.sh compares the pictures with those of the
// full rate (GXV_INDCAP_HALFRATE=0).
#define main indcap_base_main
#include "vgx_indcap_gl.cpp"
#undef main
#include <string>
namespace {
void Part(float x0, float y0, float size) { // (the capture's own texels over a square)
    Bind(indirectDestination, 4);
    BP(0xC0, (15u << 12) | (15u << 8) | (15u << 4) | 8u | (1u << 19));
    BP(0xC1, (7u << 13) | (7u << 10) | (7u << 7) | (1u << 4) | (1u << 19));
    BP(0xF3, (7u << 16) | (7u << 19));
    BP(0x40, 0);
    BP(0x41, (1u << 3) | (1u << 4));
    BP(0x42, 0);
    const float x1 = x0 + size, y1 = y0 + size, z = -0.5f;
    const float v[] = {x0,y0,z,0, 0,1, x1,y0,z,0, 1,1, x1,y1,z,0, 1,0, x0,y1,z,0, 0,0};
    DrawDecoded(0x80, VL_TEX0, reinterpret_cast<const uint8_t*>(v), 4);
}
}
int main() {
    const std::string kind = std::getenv("TEST_READER") ? std::getenv("TEST_READER") : "large";
    Check(host::CreateContext(), "GLES context");
    Check(backend::Init(64, 64), "production backend init");
    if (failures) return 1;
    ResetState();
    g.efbW = g.efbH = 64;
    QueueSetTarget();
    BP(0x43, 1); BP(0x20, 342u | (342u << 12)); BP(0x21, 405u | (405u << 12)); BP(0x59, 171u | (171u << 10));
    const uint32_t m[] = {f2u(1),0,0,0, 0,f2u(1),0,0, 0,0,f2u(1),0};
    WriteXF(0, 12, m);
    const uint32_t proj[] = {f2u(1),0,f2u(1),0,f2u(1),0,1};
    WriteXF(0x1020, 7, proj);
    Viewport();
    const uint64_t cover0 = IndCapCoverCount();
    uint64_t a[8], half0;
    IndCapCounters(a);
    half0 = a[4];
    for (int f = 0; f < 24; ++f) {
        Pass();
        Color(30, 60, 120, 255);
        Quad(-1, 1, 0.9f);
        Color(250, 120, 40, 255);
        Quad(-0.9f + 0.06f * f, -0.6f + 0.06f * f, 0.8f); // (what moves behind the water)
        if (kind == "early") Part(0, 0, 1); // (a quarter of the picture)
        MarkedCapture(7);
        if (kind == "large") Part(-1, -1, 2);
        else if (kind == "many") for (int i = 0; i < 4; ++i) Part(-0.9f + 0.4f * i, -0.5f, 0.2f);
        else Part(-0.4f, -0.5f, 0.2f);
        unsigned scenes = 0;
        const auto p = ReadAndFlush(scenes);
        std::printf("picture %d hash=%016llx\n", f, static_cast<unsigned long long>(Hash(p)));
    }
    IndCapCounters(a);
    std::printf("info left out by the half rate %llu, made for their size %llu\n", static_cast<unsigned long long>(a[4] - half0), static_cast<unsigned long long>(IndCapCoverCount() - cover0));
    Check(glGetError() == GL_NO_ERROR, "no GL error");
    return failures ? 1 : 0;
}
