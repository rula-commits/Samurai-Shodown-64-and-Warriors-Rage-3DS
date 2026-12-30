#pragma once
#include "kernel.h"
#define MEM_WU(o, r) ((gpr)(uint32_t)MEM_W(o, r))
extern "C" {
void w2_80107A30(uint8_t*, recomp_context*);
void w2_80107AB8(uint8_t*, recomp_context*);
void w2_80107ADC(uint8_t*, recomp_context*);
void w2_80107B3C(uint8_t*, recomp_context*);
void w2_80107B80(uint8_t*, recomp_context*);
void w2_80107BC4(uint8_t*, recomp_context*);
void w2_9FC08100(uint8_t*, recomp_context*);
void w2_9FC09300(uint8_t*, recomp_context*);
void w2_9FC09B04(uint8_t*, recomp_context*);
void w2_9FC09B24(uint8_t*, recomp_context*);
void w2_80100D3C(uint8_t*, recomp_context*);
}
