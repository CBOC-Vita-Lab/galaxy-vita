#pragma once
// What can be seen to be wrong with an archive as it came from the memory card, from its first 32 bytes and its size (FileRipper.cpp; log only).
// A prepared archive starts with "CRAR" (the disc's "RARC" with its words turned round); word 1 is the size of the whole archive, to the byte (also for the
// few prepared archives that are shorter than the disc's packed ones: the disc's size is no measure here).
// A copy that was interrupted leaves files that are shorter than that; a card that lost power leaves files of the right size full of zeros.
#include <string.h>

namespace port::arccheck {

// nullptr: nothing wrong seen (also for a file that is no archive).
inline const char* Fault(const unsigned char* head, unsigned have, unsigned fileBytes) {
    if (have < 32 || fileBytes < 32) return nullptr;
    const auto le = [&](int at) { return head[at] | (head[at + 1] << 8) | (head[at + 2] << 16) | (static_cast<unsigned>(head[at + 3]) << 24); };
    static const unsigned char kZero[32] = {};
    if (memcmp(head, kZero, 32) == 0) return "it holds zeros";
    if (memcmp(head, "RARC", 4) == 0 || (memcmp(head, "Yaz0", 4) == 0 && memcmp(head + 17, "RARC", 4) == 0)) return "it is the disc's own file, not a prepared one";
    if (memcmp(head, "CRAR", 4) != 0) return nullptr;
    if (le(8) != 32) return "its header is damaged";
    if (le(4) > fileBytes) return "it is cut short";
    return nullptr;
}

}  // namespace port::arccheck
