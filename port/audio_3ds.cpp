// The speakers. The sound thread hands over a frame of samples at a time.
#include <3ds.h>
#include <cstring>
#include <algorithm>
namespace {
constexpr int BUFS = 8, LEN = 1472;            // two frames of the arcade board each, about 33 ms
ndspWaveBuf s_buf[BUFS];
int16_t* s_mem; int s_at = 0, s_fill = 0; bool s_on = false;
}
Result audio_start(void) {
    const Result r = ndspInit();               // needs 3ds/dspfirm.cdc on the card, as every homebrew with sound does
    if (R_FAILED(r)) return r;
    s_mem = (int16_t*)linearAlloc(BUFS * LEN * 4);
    if (!s_mem) { ndspExit(); return -1; }
    memset(s_mem, 0, BUFS * LEN * 4);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, 44100.0f);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    for (int i = 0; i < BUFS; i++) { s_buf[i].data_pcm16 = s_mem + i * LEN * 2; s_buf[i].nsamples = LEN; s_buf[i].status = NDSP_WBUF_DONE; }
    s_on = true;
    return 0;
}
void audio_stop(void) { if (s_on) { s_on = false; ndspExit(); } }
void platform_audio(const int16_t* s, int n) {
    if (!s_on) return;
    while (n > 0) {
        ndspWaveBuf& b = s_buf[s_at];
        if (b.status != NDSP_WBUF_DONE && b.status != NDSP_WBUF_FREE) return;   // all full: the game is ahead, drop it
        const int k = std::min(n, LEN - s_fill);
        memcpy(b.data_pcm16 + s_fill * 2, s, k * 4);
        s += k * 2; n -= k; s_fill += k;
        if (s_fill < LEN) return;
        DSP_FlushDataCache(b.data_pcm16, LEN * 4);
        ndspChnWaveBufAdd(0, &b);
        s_fill = 0; s_at = (s_at + 1) % BUFS;
    }
}
