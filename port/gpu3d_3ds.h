#pragma once
bool gpu3d_start(void);
void gpu3d_stop(void);
extern float g_gpu_ms;
extern bool g_gpu_on;
// Handing what the processor wrote over to the chip (its cache must be written out first): only the parts that changed,
// or everything when that is quicker. Microseconds, measured at the start; then what the pictures since the last look took.
struct GFlush { float all, small, large; float us; uint32_t pictures, whole, parts, kbytes; };
extern GFlush g_flush;
extern bool g_gpu_dead;               // the chip stopped answering: no more pictures
int gpu3d_check(void (*step)(int n, bool ok));   // three small pictures nobody sees, each harder; how many worked
