#pragma once
// Only the fake-console title-art worker includes this on macOS. Pulling the
// target SDK's malloc.h into a host executable mixes newlib and Darwin stdio.
#include <malloc/malloc.h>
struct mallinfo { size_t uordblks; };
inline struct mallinfo mallinfo() {
    malloc_statistics_t stats{};
    malloc_zone_statistics(nullptr, &stats);
    return {stats.size_in_use};
}
