// Warriors Rage's copies of the hand-written functions: the same library, at other addresses.
#include "kernel.h"
#include "hw.h"
extern "C" {
void w2_80107A30(uint8_t* m, recomp_context* c) { func_800C9F90(m, c); }
void w2_80107AB8(uint8_t* m, recomp_context* c) { func_800CA018(m, c); }
void w2_80107ADC(uint8_t* m, recomp_context* c) { func_800CA03C(m, c); }
void w2_80107B3C(uint8_t* m, recomp_context* c) { func_800CA09C(m, c); }
void w2_80107B80(uint8_t* m, recomp_context* c) { func_800CA0E0(m, c); }
void w2_80107BC4(uint8_t* m, recomp_context* c) { func_800CA124(m, c); }
void w2_9FC08100(uint8_t* m, recomp_context* c) { func_9FC08100(m, c); }
void w2_9FC09300(uint8_t* m, recomp_context* c) { func_9FC09300(m, c); }
void w2_9FC09B04(uint8_t* m, recomp_context* c) { func_9FC09B04(m, c); }
void w2_9FC09B24(uint8_t* m, recomp_context* c) { func_9FC09B24(m, c); }
void w2_80100D3C(uint8_t*, recomp_context*) { hw_fatal("the arcade program reports a crash"); }
}
