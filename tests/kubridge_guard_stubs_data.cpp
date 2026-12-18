// Mode B of kubridge_guard_test.cpp: the three __real_ku* symbols as data, holding what the console writes into an import stub.
//   Flush : a linked kernel-call stub (words from a real core dump)    Exception handler : an UNLINKED stub    Clock : linked
#include <stdint.h>
extern "C" {
alignas(16) extern const uint32_t __real_kuKernelFlushCaches[4] = {0xE300C049u, 0xEF000000u, 0xE12FFF1Eu, 0xE320F000u};
alignas(16) extern const uint32_t __real_kuKernelRegisterExceptionHandler[4] = {0x00010008u, 0x6DB9389Bu, 0xF9025D19u, 0xE320F000u};
alignas(16) extern const uint32_t __real_kuPowerGetSysClockFrequency[4] = {0xE300C25Cu, 0xEF000000u, 0xE12FFF1Eu, 0xE320F000u};
void port_log_summary(const char*, ...) {}
void port_log(const char*, ...) {}
}
