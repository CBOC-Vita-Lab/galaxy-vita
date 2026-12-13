#include "vgx_rowbounds.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace vgx;
namespace {
// Frozen f876596d reference. In particular, signed-zero extrema keep
// the first sign, and sphere coordinates must be computed in order.
void RowBoxesOf(const uint8_t* verts, uint32_t count, uint32_t stride, std::vector<RowBox>& out) {
    if (!count) return;
    if (out.empty()) out.push_back(RowBox{{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, 0, {}, 0});
    size_t last = 0;
    for (uint32_t i = 0; i < count; ++i, verts += stride) {
        float q[4];
        std::memcpy(q, verts, sizeof q);
        const uint32_t row = q[3] > 0.0f ? static_cast<uint32_t>(q[3] + 0.5f) : 0u;
        if (last == 0 || out[last].row != row) {
            last = 0;
            for (size_t k = 1; k < out.size(); ++k)
                if (out[k].row == row) { last = k; break; }
            if (last == 0) {
                out.push_back(RowBox{{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, row, {}, 0});
                last = out.size() - 1;
            }
        }
        for (int a = 0; a < 3; ++a) {
            out[0].mn[a] = std::min(out[0].mn[a], q[a]); out[0].mx[a] = std::max(out[0].mx[a], q[a]);
            out[last].mn[a] = std::min(out[last].mn[a], q[a]); out[last].mx[a] = std::max(out[last].mx[a], q[a]);
        }
    }
    for (RowBox& b : out) {
        float d2 = 0;
        for (int a = 0; a < 3; ++a) { b.c[a] = (b.mn[a] + b.mx[a]) * 0.5f; d2 += (b.mx[a] - b.mn[a]) * (b.mx[a] - b.mn[a]); }
        b.r = 0.5f * std::sqrt(d2);
    }
}

struct Segment {
    uint32_t count, stride;
    std::vector<uint8_t> vertices;
};
using List = std::vector<Segment>;
using Boxes = std::vector<RowBox>;

List Make(std::mt19937& rng, bool rigid, unsigned segments, unsigned vertices, bool special) {
    List out;
    for (unsigned j = 0; j < segments; ++j) {
        const uint32_t n = vertices ? vertices : rng() % 65;
        const uint32_t stride = 16 + 4 * (rng() % 12);
        Segment s{n, stride, std::vector<uint8_t>(stride*n)};
        for (unsigned i = 0; i < n; ++i) {
            float q[4]{};
            for (unsigned a = 0; a < 3; ++a) {
                const uint32_t x = rng();
                q[a] = int32_t(x) * .0001f;
                if (special && !(x%7)) {
                    const float values[] = {0.f,-0.f,NAN,INFINITY,-INFINITY,1.e31f};
                    q[a] = values[(x/7)%6];
                }
            }
            q[3] = rigid ? 0.f : float((rng()%10)*3);
            std::memcpy(s.vertices.data()+i*stride,q,sizeof q);
        }
        out.push_back(std::move(s));
    }
    return out;
}

void Build(const List& list, bool rigid, Boxes& out, bool reference) {
    if (reference) {
        out.clear();
        for (const auto& s : list) RowBoxesOf(s.vertices.data(), s.count, s.stride, out);
    } else {
        RowBounds builder(out,rigid);
        for (const auto& s : list) builder.Add(s.vertices.data(),s.count,s.stride);
        builder.Finish();
    }
}
void Compare(const List& list, bool rigid, Boxes& a, Boxes& b) {
    Build(list,rigid,a,true); Build(list,rigid,b,false);
    if (a.size()!=b.size() || (!a.empty() && std::memcmp(a.data(),b.data(),a.size()*sizeof(RowBox)))) {
        std::fprintf(stderr,"FAIL: row bounds differ, rigid=%d segments=%zu\n",rigid,list.size());
        std::abort();
    }
    if (!b.empty()) b[0].drawn = 1; // rebuild over a previously drawn list
}
} // namespace

int main(int argc,char**) {
    std::mt19937 rng(40778);
    Boxes a,b;
    for (unsigned i=0; i<5000; ++i) {
        const bool rigid = (i & 1) != 0;
        auto list = Make(rng,rigid,rng()%18,0,i%3==0);
        Compare(list,rigid,a,b);
        if (rigid) Compare(list,false,a,b);
    }
    std::puts("PASS: 7500 byte-exact display-list bounds, including empty, mixed strides and repeated storage");
    if (argc == 1) return 0;
    volatile uint32_t sink = 0;
    for (bool rigid : {true,false}) for (unsigned segments : {1u,32u,128u}) {
        const auto list = Make(rng,rigid,segments,segments==1 ? 384 : segments==32 ? 12 : 3,false);
        Compare(list,rigid,a,b);
        std::vector<double> time[2];
        for (unsigned r=0; r<16; ++r) {
            const bool fresh = (r%4==1 || r%4==2);
            const auto t = std::chrono::steady_clock::now();
            for (int i=0; i<1600; ++i) {
                Build(list,rigid,b,!fresh);
                sink += static_cast<unsigned>(b[0].r);
            }
            time[fresh].push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/1600.);
        }
        for (auto& v: time) std::sort(v.begin(),v.end());
        std::printf("rigid %d, %u segments: %.3f -> %.3f us/list\n",int(rigid),segments,time[0][4],time[1][4]);
    }
    return sink == 0;
}
