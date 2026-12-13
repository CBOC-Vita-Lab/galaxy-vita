#pragma once

#ifdef __APPLE__
#include <pthread.h>
#define cpu_set_t unsigned long
#define CPU_ZERO(set) (*(set) = 0ul)
#define CPU_SET(cpu, set) ((void)(cpu), (void)(set))
#define pthread_setaffinity_np(thread, size, set) ((void)(thread), (void)(size), (void)(set), 0)
#endif
