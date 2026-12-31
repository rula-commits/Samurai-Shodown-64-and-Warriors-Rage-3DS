#include "practice_screen.h"
#include "practice.h"
#include "hw.h"
#include "games.h"
#include "drills.h"
#include "moves_screen.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
static int s_id = -1, s_bar = -1;
static std::vector<PastInput> s_show; static size_t s_show_at; static int s_show_way;
static int s_walk, s_walk_best, s_walk_still, s_rest;             // before it: up to the opponent
static int s_ways_of = -1; static bool s_by_us;
static void show_input(bool me[10]) {                   // up down left right A B C D
    for (int i = 0; i < 10; i++) me[i] = false;
    if (s_walk) {
        if (practice_move() >= 0) { if (++s_walk > 400) s_walk = 0; return; }             // (still busy)
        const int d = practice_distance();
        if (d < s_walk_best - 1) { s_walk_best = d; s_walk_still = 0; } else s_walk_still++;
        if (s_walk_still > 14 || (g_game && d < 240) || ++s_walk > 260) { s_walk = 0; s_rest = 30; return; }
        me[practice_facing() > 0 ? 3 : 2] = true; return;
    }
    if (s_rest) { s_rest--; return; }                       // (or the steps would count as the beginning of the command)
    if (s_show_at >= s_show.size()) { g_practice_show = nullptr; return; }
    const PastInput p = s_show[s_show_at++]; const int side = practice_facing(), x = ((p.stick - 1) % 3 - 1) * side, y = (p.stick - 1) / 3 - 1;
    me[0] = y > 0; me[1] = y < 0; me[2] = x < 0; me[3] = x > 0;
    for (int b = 0; b < 4; b++) me[4 + b] = p.buttons >> b & 1;
}
void practice_screen_show(void) {
    if (g_drills.empty() || g_drill_done || g_practice_show) return;
    if (s_ways_of != g_drill) { s_ways_of = g_drill; s_show_way = 0; }
    drills_go(g_drill);
    s_show = drills_example(s_show_way++, g_drills[g_drill].combo ? 12 : 16); s_show_at = 0; s_walk = drills_near(); s_walk_best = 1 << 20; s_walk_still = s_rest = 0; g_practice_show = show_input;
}
void practice_screen_fighter(int id) { if (id != s_id) { s_id = id; drills_choose(id); g_practice_show = nullptr; } }
bool practice_screen_step(void) {
    if (g_practice.phase != PR_FIGHT) { const int now = g_practice.phase * 2 + g_practice.dummy_turn; const bool c = now != s_bar; s_bar = now; return c; }
    int stick, buttons; practice_read(&stick, &buttons);
    const bool shown = g_practice_show != nullptr; static bool was, by_us; static int before = -1;
    bool changed = was != shown; was = shown;
    g_drill_move = practice_move();
    changed |= drills_input(stick, buttons);
    if (g_drill_done && shown) by_us = true;             // (what was shown does not count as done by the player: the same one again)
    if (!g_drill_done || g_drill != before) by_us = false;
    if (by_us && g_drill_done < 3 && !shown) { drills_go(g_drill); by_us = false; changed = true; }
    if (by_us && g_drill_done < 3) g_drill_done = 3;
    if (g_drill != before) changed = true;
    before = g_drill; s_by_us = by_us;
    g_practice_rage = !g_drills.empty() && g_drills[g_drill].rage;
    if (s_bar != 100) { s_bar = 100; changed = true; }
    return changed;
}
static const struct { int x0, x1; const char* name; } k_bar[] = {{0, 50, "< Back"}, {52, 104, "Next >"}, {106, 180, "Show me"}, {182, 236, "List"}, {262, 320, "MENU"}};
int practice_screen_tap(int x, int y) {
    if (y < 214) return PT_NONE;
    for (int i = 0; i < 5; i++) if (x >= k_bar[i].x0 && x < k_bar[i].x1 + 2) {
        if (i == 4) return PT_MENU;
        if (g_practice.phase != PR_FIGHT || g_drills.empty()) return PT_NONE;
        if (i == 0) { g_practice_show = nullptr; drills_step(-1); }
        else if (i == 1) { g_practice_show = nullptr; drills_step(1); }
        else if (i == 2) practice_screen_show();
        else return PT_LIST;
        return PT_REDRAW;
    }
    return PT_NONE;
}
static void middle(int f, int y, const char* s, uint32_t c) { ui_text(f, (MOVES_W - ui_text_w(f, s)) / 2, y, s, c); }
void practice_screen_draw(void) {
    ui_clear();
    const bool fight = g_practice.phase == PR_FIGHT && !g_drills.empty();
    if (!fight) {
        ui_text(0, 8, 2, "Practice", 0xffffff); ui_rule(20); ui_rule(226);
        if (g_practice.phase < PR_SELECT) { middle(0, 86, "Getting ready...", 0xffffff); middle(1, 110, "The game starts by itself.", 0xb0b0c0); }
        else if (g_practice.phase == PR_FIGHT) middle(0, 86, "There is no list for this fighter.", 0xffffff);
        else {
            middle(0, 76, g_practice.dummy_turn ? "Now choose the opponent" : "Choose your fighter", g_practice.dummy_turn ? 0xffd23a : 0xffffff);
            middle(1, 100, "Slash and Bust have moves of their own.", 0xb0b0c0);
            middle(1, 116, g_practice.dummy_turn ? "You control the other side for now." : "Take your time: the clock stands still.", 0xb0b0c0);
        }
        ui_box(MENU_BTN_X, MENU_BTN_Y + 1, MOVES_W, MOVES_H, 0x460c18); ui_text(1, MENU_BTN_X + 14, 227, "MENU", 0xffffff);
        return;
    }
    const Drill& d = g_drills[g_drill]; const bool shown = g_practice_show || s_by_us, done = g_drill_done > 0 && !shown;
    char n[32]; int all; const int at = drills_place(&all); snprintf(n, sizeof n, "%d of %d", at, all);
    ui_text(0, 8, 2, moves_name(s_id), 0xffffff); ui_text(0, 312 - ui_text_w(0, n), 2, n, 0x5ac8eb); ui_rule(20);
    int part; Lit lit; drills_progress(&part, &lit);
    const int cue = drills_cue(); const bool green = done || cue == CUE_NOW;
    ui_box(0, 23, MOVES_W, 60, green ? 0x145028 : 0x20101c); ui_box(0, 23, 3, 60, green ? 0x3ce678 : 0xeb3232);
    const char* sec = !strncmp(d.section, "S.C.S", 5) ? "SAMURAI COMBINATION SYSTEM" : d.section;
    ui_text(1, 10, 25, sec, green ? 0xb4f0c8 : 0xffb0a0);
    static const char* const cues[] = {"", "Wait...", "Now!", "A little later", "A little sooner", "Get closer first"};
    if (done || shown || cue) { const char* w = done ? "Correct!" : cue && (!shown || cue <= CUE_NOW) ? cues[cue] : "Watch"; ui_text(0, 312 - ui_text_w(0, w), 24, w, green ? 0x6effa0 : 0xffd23a); }
    ui_text(0, 10, 40, d.name, 0xffffff);
    // the inputs: what comes first, then each follow-up on a line of its own
    constexpr int Y0 = 65, Y1 = 188;
    const int parts = (int)d.parts.size(), x = parts > 1 ? 24 : 10;
    std::vector<int> h; int total = 0;
    for (const DrillPart& p : d.parts) { h.push_back(ui_inputs(p.in, x, 0, 312, false, nullptr) * 20 + (parts > 5 ? 0 : 2)); total += h.back(); }
    int first = 0; { int rest = total; while (rest > Y1 - Y0 && first < part && first < parts - 1) rest -= h[first++]; }      // (long ones: from where you are)
    int y = Y0;
    for (int i = first; i < parts && y + h[i] <= Y1 + 14; i++) {
        const Lit full = {{~0ull, ~0ull}}, none = {{0, 0}};
        const Lit& l = done || g_drill_done || i < part ? full : i == part ? lit : none;
        if (parts > 1) { snprintf(n, sizeof n, "%d", i + 1); ui_text(1, 10, y + 3, n, i == part ? 0xffffff : 0x8a8a98); }
        ui_inputs(d.parts[i].in, x, y, 312, true, l.w);
        y += h[i];
    }
    // the note and what helps
    const char* help = !strncmp(d.section, "FIRE ARTS", 9) ? "Do Flame Emperor Change first." : !strncmp(d.section, "WATER ARTS", 10) ? "Do Water Emperor Change first." : "";
    for (const char* t : {d.note, help}) if (*t) { const int l = ui_words(t, 10, 0, 312, false); if (y + 2 + l * 13 <= 192) { ui_words(t, 10, y + 2, 312, true); y += 2 + l * 13; } }
    // what was pressed, the newest at the right
    ui_box(0, 192, MOVES_W, 213, 0x101018);
    int w = 306; for (size_t i = g_past.size(); i-- && w > 26;) {
        const PastInput& p = g_past[i];
        if (p.stick) { w -= 19; ui_icon(p.stick - 1, w, 194); }
        else { for (int b = 3; b >= 0; b--) if (p.buttons >> b & 1) { w -= 19; if (w > 4) ui_icon(9 + b, w, 194); } w -= 5; }
    }
    for (auto& b : k_bar) { ui_box(b.x0, 216, b.x1, MOVES_H, 0x460c18); ui_text(1, (b.x0 + b.x1 - ui_text_w(1, b.name)) / 2, 221, b.name, 0xffffff); }
}
