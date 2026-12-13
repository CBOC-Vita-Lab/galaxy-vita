#pragma once

namespace nw4r {
#if defined(__LP64__)
    // (a 64-bit host build, the host tests: the link lists turn a pointer into an integer and back)
    typedef unsigned long IntPtr;
    typedef signed long PtrDiff;
#else
    typedef unsigned int IntPtr;
    typedef signed int PtrDiff;
#endif
};
