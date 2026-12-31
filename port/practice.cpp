// The addresses and the way to stop a knockout were found by the Sixty-Four Samurai project (MIT): see its NOTES.md, "Training mode"
// and "Practice options".
#include "practice.h"
#include "hw.h"
#include "games.h"
#include <cmath>
#include <cstring>
extern "C" int g_practice_on; int g_practice_on = 0;
#ifndef SS64_3DS
int g_side_same, g_side_other; bool g_practice_p2 = false;                      // (tests: player 2 can move)
#endif
void (*g_practice_show)(bool me[10]) = nullptr;
int g_practice_hits = 0;
PracticeState g_practice = {}; bool g_practice_rage = false;
namespace {
enum { UP, DOWN, LEFT, RIGHT, B1, B2, B3, B4, START, COIN };
struct Where { uint32_t on, credits, select_time; int first; };
const Where k_where[2] = {{0x8006A503u, 0x8006A403u, 0x8006A87Cu, 1300}, {0x802438EFu, 0x802F27A3u, 0x8026EB30u, 1700}};
inline uint8_t rb(uint32_t a) { return hw_read8(a); }
bool picked(int p) { return g_game ? rb(0x8026EC3Fu + 0x94u * p) : rb(0x8006A86Bu + 4u * p); }
bool styled(int p) { return g_game ? rb(0x8026EC47u + 0x94u * p) : rb(0x8006A843u + 4u * p); }
bool both_choosing() { return g_game ? rb(0x8026EC37u) == 1 && rb(0x8026ECCBu) == 1 : hw_read32(0x8006A874u) == ~0u && hw_read32(0x8006A878u) == ~0u; }
bool stage() { const uint8_t f = g_game ? rb(0x802FB9BFu) : rb(0x8000DF28u); return g_game ? f == 1 : rb(0x8006A503u) == 1 && (f == 2 || f == 3); }
uint32_t state_of(int p) {                      // where a fighter's health is
    if (!g_game) return p ? 0x8003DEA8u : 0x8003DBD0u;
    const uint32_t s = hw_read32(0x802F7FD8u + 0x3448u + 4u * p);
    return s >= 0x80000000u && s < 0x80400000u ? s : 0;
}
int s_across, s_up, s_pressed;                    // what player 1 holds in the fight
int s_wait, s_press[2], s_side, s_rest; bool s_stage_map, s_both;
void hold_up(uint32_t a, int32_t& held, int32_t step) { const int32_t v = (int32_t)hw_read32(a); if (v < held && held - v <= step) hw_write32(a, (uint32_t)held); else held = v; }
void meters() {
    static int32_t clock, last; static int still; static bool raged;
    if (g_game) { const uint32_t c = 0x802F7FD8u - 0x5638u; const int32_t v = (int32_t)hw_read32(c); if (v > 0 && v < 1800) hw_write32(c, 1800); }
    else hold_up(0x8006A48Cu, clock, 1);
    for (int p = 0; p < 2; p++) {
        const uint32_t s = state_of(p); if (!s) continue;
        const uint32_t at = s + (g_game ? 0 : 0x204); const int32_t hp = (int32_t)hw_read32(at);
        if (hp <= 0) continue;
        if (!p) { if (hp < 0x10000) hw_write32(at, 0x10000); continue; }
        still = hp == last ? still + 1 : 0; last = hp;                      // the opponent: full again two seconds after the last hit
        if (still > 120 && hp < 0x10000) { last = hp + 0x800 > 0x10000 ? 0x10000 : hp + 0x800; still = 121; hw_write32(at, (uint32_t)last); }
    }
    const uint32_t s = state_of(0); if (!s) return;
    if (g_practice_rage) {
        raged = true;
        if (g_game) hw_write32(s + 8, 0x10000);
        else { hw_write32(s + 0x224, 0x10000); if (!hw_read32(s + 0x22C)) { hw_write32(s + 0x22C, 1); hw_write32(s + 0x234, 0x167); } else if ((int32_t)hw_read32(s + 0x234) < 0x100) hw_write32(s + 0x234, 0x167); }
    } else if (raged) { raged = false; hw_write32(s + (g_game ? 8 : 0x224), 0); if (!g_game) { hw_write32(s + 0x22C, 0); hw_write32(s + 0x234, 0); } }
}
}
bool practice_rush(void) { return g_practice_on && g_practice.phase < PR_SELECT; }
void practice_input(bool p[2][10]) {
    if (!g_practice_on) return;
    const Where& w = k_where[g_game]; const uint32_t frame = hw_frame_number();
    bool me[10]; memcpy(me, p[0], sizeof me);
#ifndef SS64_3DS
    bool him[10]; memcpy(him, p[1], sizeof him);
#endif
    memset(p, 0, 20 * sizeof(bool));
    static int32_t time_left;
    g_practice.dummy_turn = false;
    switch (g_practice.phase) {
    case PR_START:
        if (frame >= (uint32_t)w.first) { g_practice.phase = PR_JOIN; s_side = 0; s_wait = 0; }
        break;
    case PR_JOIN:                                // Start for player 1, then for player 2, until both are choosing
        hw_write8(w.credits, 9); if (g_game) hw_write8(w.credits + 4, 9);
        if (s_side == 0 && rb(w.on) == 1) { s_side = 1; s_wait = -30; }
        if (s_side == 1 && both_choosing()) { g_practice.phase = PR_SELECT; s_both = s_stage_map = false; break; }
        if (s_wait >= 0 && s_wait < 6) p[s_side][START] = true;
        if (++s_wait > (s_side ? 240 : 90)) s_wait = 0;
        break;
    case PR_SELECT: {
        hold_up(w.select_time, time_left, 2);
        const bool all = styled(0) && styled(1);
        if (all && !s_both) s_stage_map = true;
        s_both = all;
        const bool route = (picked(0) && !picked(1)) || (picked(0) && picked(1) && styled(0) && !styled(1)) || (!g_game && s_stage_map);
        static bool was; static bool let_go;
        if (route != was) { was = route; let_go = false; }                  // the controls change hands once everything is let go
        bool any = false; for (int i = 0; i < 9; i++) any |= me[i];
        if (!any) let_go = true;
        me[START] = me[COIN] = false;
        if (let_go) memcpy(p[route ? 1 : 0], me, sizeof me);
        g_practice.dummy_turn = route && !(s_stage_map && all);
        if (stage()) g_practice.phase = PR_FIGHT;
        break;
    }
    case PR_FIGHT:
        me[START] = me[COIN] = false;
        if (g_practice_show) g_practice_show(me);
        if (me[LEFT] && me[RIGHT]) me[LEFT] = me[RIGHT] = false;
        if (me[UP] && me[DOWN]) me[UP] = me[DOWN] = false;
        s_across = me[RIGHT] ? 8 : me[LEFT] ? 4 : 0; s_up = me[UP] ? 1 : me[DOWN] ? -1 : 0; s_pressed = me[B1] | me[B2] << 1 | me[B3] << 2 | me[B4] << 3;
        memcpy(p[0], me, sizeof me);
#ifndef SS64_3DS
        if (g_practice_p2) memcpy(p[1], him, sizeof him);
#endif
        meters();
        break;
    }
}
// Called where the games take a hit's damage off a fighter's health (port/patch_practice.py): nobody is knocked out.
extern "C" void game_damage_hook(recomp_context* c) {
    g_practice_hits++;
    if (!g_game) { if ((int32_t)c->r3 <= 0) c->r3 = 1; }
    else c->r17 = 1;
}
int practice_move(void) {
    const uint16_t v = hw_read16(g_game ? 0x802AD0AAu : 0x8003DC2Au);
    static uint32_t since; const uint32_t now = hw_frame_number();
    if (v) since = now;                                                        // (0 is a move too, a short one; but also what is there before the first)
    return v == 0xFFFF || (!v && now - since > 60) ? -1 : v;
}
int practice_distance(void) {
    const auto at = [](uint32_t a) { const uint32_t v = hw_read32(a); float f; memcpy(&f, &v, 4); return f == f && f > -1e5f && f < 1e5f ? f : 0; };
    if (!g_game) return (int)at(0x8003DCD4u);
    const float x = at(0x80200DB0u) - at(0x80200DA0u), z = at(0x80200DB8u) - at(0x80200DA8u);
    return (int)sqrtf(x * x + z * z);
}
// Which way is forward: each game has a word that is 1 while player 1 looks right.
int practice_facing(void) {
    const int side = hw_read16(g_game ? 0x80291C2Eu : 0x8003DE1Au) ? 1 : -1;
#ifndef SS64_3DS
    // (tests: compare with what the games make of the stick: 8 forward, 4 back)
    static int was[5]; extern int g_side_same, g_side_other;
    for (int i = 4; i; i--) was[i] = was[i - 1];
    was[0] = s_across;
    const int turned = (g_game ? hw_read16(0x8029393Au) : hw_read16(0x8003DE80u)) & 12;
    if (was[0] && was[0] == was[1] && was[1] == was[2] && was[2] == was[3] && was[3] == was[4] && (turned == 4 || turned == 8)) ((turned == was[0]) == (side > 0) ? g_side_same : g_side_other)++;
#endif
    return side;
}
void practice_read(int* stick, int* buttons) {                                // 4 refreshes behind, when the side is known
    static struct { int x, y, b; } past[4]; static unsigned at;
    const int side = practice_facing();
    auto& p = past[at++ & 3]; const int x = p.x * side, y = p.y, b = p.b;
    p.x = s_across == 8 ? 1 : s_across == 4 ? -1 : 0; p.y = s_up; p.b = s_pressed;
    *stick = 5 + x + 3 * y; *buttons = b;
}
// same mapping as Sixty-Four Samurai's ss_movelist_id (player struct +0 character, +8 style)
int list_for_player1(void) {
    if (g_game) return 0x40 | hw_read8(0x802FC863u);
    const uint32_t s = 0x8003DBD0u, c = hw_read16(s), style = hw_read16(s + 8) & 1;
    if (c <= 0x0A) return (int)(c * 2 + style);
    if (c == 0x0B) return 0x1E;
    if (c == 0x0C) return style ? 0x1B : 0x1F;
    if (style && (c == 0x0D || c == 0x0E)) return c == 0x0E ? 0x1D : 0x1C;
    return -1;
}
