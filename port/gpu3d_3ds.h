#pragma once
bool gpu3d_start(void);
void gpu3d_stop(void);
extern float g_gpu_ms;
extern bool g_gpu_on;
extern bool g_gpu_dead;               // the chip stopped answering: no more pictures
int gpu3d_check(void (*step)(int n, bool ok));   // three small pictures nobody sees, each harder; how many worked
