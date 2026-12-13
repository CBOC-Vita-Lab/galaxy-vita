#include "vgx_drawmemo.h"

#include <array>
#include <cassert>
#include <cstdint>

int main() {
    vgx::drawmemo::Cache cache;
    const uint64_t hash = 0x1234;
    const uint8_t key[] = {1, 2, 3}, stream[] = {4, 5, 6, 7}, array[] = {8, 9, 10, 11};
    const uint8_t output[] = {12, 13, 14, 15}, changed[] = {12, 13, 99, 15};
    const vgx::drawmemo::Part parts[] = {{stream, sizeof stream}, {array, sizeof array}};
    uint8_t result[sizeof output]{};
    uint32_t aux = 0;

    assert(cache.Find(hash, key, sizeof key, parts, 2, sizeof output) < 0);
    cache.Store(hash, key, sizeof key, parts, 2, output, sizeof output, 7);
    int slot = cache.Find(hash, key, sizeof key, parts, 2, sizeof output);
    assert(slot >= 0);
    cache.Reuse(slot, result, aux);
    assert(aux == 7 && result[2] == output[2]);

    const vgx::drawmemo::Part changedArray[] = {{stream, sizeof stream}, {changed, sizeof changed}};
    assert(cache.Find(hash, key, sizeof key, changedArray, 2, sizeof output) < 0);
    cache.Store(hash, key, sizeof key, changedArray, 2, changed, sizeof changed, 9);
    slot = cache.Find(hash, key, sizeof key, changedArray, 2, sizeof changed);
    assert(slot >= 0);
    cache.Reuse(slot, result, aux);
    assert(aux == 9 && result[2] == changed[2]);
    cache.Store(hash, key, sizeof key, parts, 2, output, sizeof output, 7);
    const uint8_t changedStream[] = {4, 5, 6, 8};
    const vgx::drawmemo::Part changedSource[] = {{changedStream, sizeof changedStream}, {array, sizeof array}};
    assert(cache.Find(hash, key, sizeof key, changedSource, 2, sizeof output) < 0);
    const uint8_t changedKey[] = {1, 2, 4};
    assert(cache.Find(hash, changedKey, sizeof changedKey, parts, 2, sizeof output) < 0); // forced hash collision

    slot = cache.Find(hash, key, sizeof key, parts, 2, sizeof output);
    assert(slot >= 0);
    cache.Verify(slot, changed, sizeof changed, 7);
    assert(cache.counters().mismatches == 1);

    std::array<uint8_t, vgx::drawmemo::Cache::kMaxEntryBytes> huge{};
    const vgx::drawmemo::Part tooLarge[] = {{huge.data(), static_cast<uint32_t>(huge.size())}};
    assert(cache.Find(0x55, key, sizeof key, tooLarge, 1, sizeof output) < 0);
    assert(cache.counters().bypasses == 1);
    assert(cache.counters().bytesReused == 2 * sizeof output);
}
