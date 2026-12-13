#pragma once

#include <revolution.h>

namespace JGadget {
    inline u32 getHashCode(const char* data) {
        u32 hash = 0;
        while (*data != '\0') {
            hash = *data + hash * 31;
            data++;
        }
        return hash;
    }
};
