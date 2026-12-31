#include "menu_screen.h"
#include "moves_screen.h"
#include "hw.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
Settings g_set;
// libctru's bits (3ds/services/hid.h)
constexpr uint32_t A = 1, B = 1 << 1, SEL = 1 << 2, STA = 1 << 3, RI = 1 << 4 | 1 << 28, LE = 1 << 5 | 1 << 29, UP_ = 1 << 6 | 1 << 30, DN = 1 << 7 | 1u << 31;
const PadKey k_pad[PAD_KEYS] = {{"Y", 1 << 11}, {"X", 1 << 10}, {"B", B}, {"A", A}, {"L", 1 << 9}, {"R", 1 << 8}, {"ZL", 1 << 14}, {"ZR", 1 << 15}};
static const char* const k_act[ACT_COUNT] = {"Light slash", "Medium slash", "Kick, throw", "Step (hold: run)", "Strong slash", "Combination starter", "Super (medium + kick)", "Rage explosion"};
static const char* const k_word[ACT_COUNT] = {"light", "medium", "kick", "step", "strong", "starter", "super", "rage"};
void settings_default(void) { g_set = {{0, 1, 2, 3, 6, 7, 5, 4}, false, false}; }
void settings_apply(void) { for (int i = 0; i < 4; i++) g_moves_key[i] = k_pad[g_set.key[i]].name; }
bool settings_load(const char* file) {
    settings_default();
    FILE* f = fopen(file, "rb");
    if (f) {
        char line[64], word[32], val[16]; bool seen[ACT_COUNT] = {};
        while (fgets(line, sizeof line, f)) if (sscanf(line, "%31[^=]=%15s", word, val) == 2) {
            for (int a = 0; a < ACT_COUNT; a++) if (!strcmp(word, k_word[a])) for (int k = 0; k < PAD_KEYS; k++) if (!strcmp(val, k_pad[k].name)) { g_set.key[a] = (uint8_t)k; seen[a] = true; }
            if (!strcmp(word, "speed")) g_set.speed = atoi(val);
            if (!strcmp(word, "japanese")) g_set.japanese = atoi(val);
        }
        fclose(f);
        // an action that the file does not know yet (written by an older version): its usual button, or else one that is
        // still free, so that the player's own choices stay
        const auto free_key = [&](int k) { for (int a = 0; a < ACT_COUNT; a++) if (seen[a] && g_set.key[a] == k) return false; return true; };
        for (int a = 0; a < ACT_COUNT; a++) if (!seen[a]) {
            for (int k = 0; !free_key(g_set.key[a]) && k < PAD_KEYS; k++) g_set.key[a] = (uint8_t)k;
            seen[a] = true;
        }
    }
    // two actions on one button (an edited file): start from the usual buttons
    for (int a = 0; a < ACT_COUNT; a++) for (int b = 0; b < a; b++) if (g_set.key[a] == g_set.key[b]) { const Settings s = g_set; settings_default(); g_set.speed = s.speed; g_set.japanese = s.japanese; }
    settings_apply();
    return f;
}
bool settings_save(const char* file) {
    FILE* f = fopen(file, "wb");
    if (!f) return false;
    for (int a = 0; a < ACT_COUNT; a++) fprintf(f, "%s=%s\n", k_word[a], k_pad[g_set.key[a]].name);
    fprintf(f, "speed=%d\njapanese=%d\n", g_set.speed, g_set.japanese);
    return fclose(f) == 0;
}
namespace {
MenuGame s_game; int s_page, s_at, s_wait = -1; bool s_sure;          // s_wait: the action whose new button is awaited
enum { P_BUTTONS, P_GAME, P_MORE, PAGES };
const char* const k_page[PAGES] = {"Buttons", "Game", "More"};
struct Opt { const char* name; int option, count; const char* value[5]; };
const Opt k_opt[] = {
    {"Difficulty", GOPT_DIFFICULTY, 4, {"Easy", "Normal", "Hard", "Hardest"}},
    {"Rounds to win", GOPT_MATCH_CPU, 5, {"1", "2", "3", "4", "5"}},
    {"Free play", GOPT_FREE_PLAY, 2, {"Off", "On"}},
    {"Continue", GOPT_CONTINUE, 2, {"Off", "On"}},
    {"Blood", GOPT_VIOLENCE, 3, {"White", "White", "Red"}},
    {"Demo sound", GOPT_DEMO_SOUND, 2, {"Off", "On"}},
};
constexpr int OPTS = sizeof k_opt / sizeof *k_opt;
enum { M_LANG, M_SPEED, M_COIN, M_RESUME, M_SWITCH, M_QUIT, MORE };
int rows() { return s_page == P_BUTTONS ? ACT_COUNT + 1 : s_page == P_GAME ? OPTS : MORE; }
bool ready() { return s_game.get(GOPT_DIFFICULTY) >= 0; }
constexpr int ROW0 = 27, ROW = 22;
void give(int act, int key) { for (uint8_t& k : g_set.key) if (k == key) k = g_set.key[act]; g_set.key[act] = (uint8_t)key; settings_apply(); }      // (the two change places)
int use(int step) {                                                     // the chosen row: step -1, +1, or 0 = pressed
    if (s_page == P_BUTTONS) { if (s_at == ACT_COUNT) { if (!step) { const Settings s = g_set; settings_default(); g_set.speed = s.speed; g_set.japanese = s.japanese; settings_apply(); } } else if (!step) s_wait = s_at; }
    else if (s_page == P_GAME) {
        if (!ready()) return MENU_STAY;
        const Opt& o = k_opt[s_at]; int v = s_game.get(o.option);
        if (o.option == GOPT_VIOLENCE) v = v == 2 ? 0 : 2;
        else v = (v + (step ? step : 1) + o.count) % o.count;
        s_game.set(o.option, v);
    } else if (s_at == M_LANG) g_set.japanese ^= 1;
    else if (s_at == M_SPEED) g_set.speed ^= 1;
    else if (step) return MENU_STAY;
    else if (s_at == M_COIN) { if (!g_menu_practice) return MENU_COIN; if (s_sure) return MENU_FIGHTER; s_sure = true; }
    else if (s_at == M_RESUME) return MENU_CLOSE;
    else if (s_at == M_SWITCH) { if (s_sure) return MENU_SWITCH; s_sure = true; }
    else if (s_at == M_QUIT) { if (s_sure) return MENU_QUIT; s_sure = true; }
    return MENU_STAY;
}
} // namespace
void menu_open(const MenuGame& g) { s_game = g; s_at = 0; s_wait = -1; s_sure = false; }
int menu_step(uint32_t down, int x, int y, bool* changed) {
    *changed = down || x >= 0;
    if (!*changed) return MENU_STAY;
    if (s_wait >= 0) {
        for (int k = 0; k < PAD_KEYS; k++) if (down & k_pad[k].mask) { give(s_wait, k); s_wait = -1; return MENU_STAY; }
        if ((down & (SEL | STA)) || x >= 0) s_wait = -1;
        return MENU_STAY;
    }
    const int at = s_at, page = s_page; int r = MENU_STAY;
    if (x >= 0) {
        if (y < 24) { s_page = std::min(PAGES - 1, x * PAGES / MOVES_W); if (s_page != page) s_at = 0; }
        else if (y >= MENU_BTN_Y) { if (x >= MENU_BTN_X) return MENU_CLOSE; }
        else if ((y - ROW0) / ROW < rows() && y >= ROW0) { s_at = (y - ROW0) / ROW; if (s_at != at) s_sure = false; r = use(0); }
    }
    else if (down & SEL) return MENU_CLOSE;
    else if (down & B) return MENU_CLOSE;
    else if (down & UP_) s_at = (s_at + rows() - 1) % rows();
    else if (down & DN) s_at = (s_at + 1) % rows();
    else if (down & (k_pad[4].mask | k_pad[5].mask)) { s_page = (s_page + (down & k_pad[5].mask ? 1 : PAGES - 1)) % PAGES; s_at = 0; }
    else if (down & LE) r = use(-1);
    else if (down & RI) r = use(1);
    else if (down & (A | STA)) r = use(0);
    if (s_at != at || s_page != page) if (x < 0) s_sure = false;
    return r;
}
void menu_draw(void) {
    ui_clear();
    for (int p = 0; p < PAGES; p++) {
        const int x0 = p * MOVES_W / PAGES, x1 = (p + 1) * MOVES_W / PAGES;
        if (p == s_page) ui_box(x0, 0, x1, 20, 0x460c18);
        ui_text(0, (x0 + x1 - ui_text_w(0, k_page[p])) / 2, 2, k_page[p], p == s_page ? 0xffffff : 0x8a8a98);
    }
    ui_rule(20); ui_rule(226);
    for (int i = 0; i < rows(); i++) {
        const int y = ROW0 + i * ROW; char v[48] = ""; const char* name = ""; uint32_t ink = 0xffffff, vink = 0x5ac8eb; int pic = -1;
        if (i == s_at) { ui_box(0, y - 2, MOVES_W, y + ROW - 4, 0x1c2040); ui_box(0, y - 2, 3, y + ROW - 4, 0xeb3232); }
        if (s_page == P_BUTTONS) {
            if (i < ACT_COUNT) { name = k_act[i]; pic = i; snprintf(v, sizeof v, "%s", s_wait == i ? "press a button" : k_pad[g_set.key[i]].name); if (s_wait == i) vink = 0xffd23a; }
            else name = "Back to the usual buttons";
        } else if (s_page == P_GAME) {
            const Opt& o = k_opt[i]; const int n = s_game.get(o.option);
            name = o.name; if (n < 0 || n >= o.count) { snprintf(v, sizeof v, "..."); ink = 0x8a8a98; } else snprintf(v, sizeof v, "%s", o.value[n]);
        } else switch (i) {
            case M_LANG: name = "Language (next start)"; snprintf(v, sizeof v, "%s", g_set.japanese ? "Japanese" : "English"); break;
            case M_SPEED: name = "Show speed"; snprintf(v, sizeof v, "%s", g_set.speed ? "On" : "Off"); break;
            case M_COIN: if (g_menu_practice) { name = s_sure && i == s_at ? "Change fighter? Press again" : "Change fighter"; if (s_sure && i == s_at) ink = 0xffd23a; break; }
                name = "Insert a coin"; if (s_game.get(GOPT_FREE_PLAY) == 1) { ink = 0x8a8a98; snprintf(v, sizeof v, "free play is on"); vink = 0x8a8a98; } break;
            case M_RESUME: name = "Back to the game"; break;
            case M_SWITCH: name = s_sure && i == s_at ? "Start again? Press again" : g_can_switch ? "Change game, play or practice" : "Play or practice"; if (s_sure && i == s_at) ink = 0xffd23a; break;
            case M_QUIT: name = s_sure && i == s_at ? "Quit? Press again" : "Quit"; if (s_sure && i == s_at) ink = 0xffd23a; break;
        }
        int x = 10;
        if (pic >= 0) { if (pic < 4) ui_icon(9 + pic, 8, y); else { const int n = pic == ACT_STRONG || pic == ACT_RAGE ? 9 : pic == ACT_STARTER ? 11 : 10; ui_icon(n, 8, y); ui_icon(n + 1, 27, y); if (pic == ACT_RAGE) ui_icon(11, 46, y); } x = 70; }
        ui_text(0, x, y, name, ink);
        ui_text(0, 308 - ui_text_w(0, v), y, v, vink);
    }
    if (s_page == P_GAME && !ready()) ui_text(1, 10, 206, "Wait until the game has started.", 0xffd23a);
    ui_text(1, 8, 227, s_wait >= 0 ? "SELECT: leave it" : "L R page   pad: choose, change", 0x9a9aa8);
    ui_box(MENU_BTN_X, MENU_BTN_Y + 1, MOVES_W, MOVES_H, 0x460c18); ui_text(1, MENU_BTN_X + 12, 227, "CLOSE", 0xffffff);
}

// ---- the game picker ------------------------------------------------------------------------------------------------
bool g_can_switch = false, g_menu_practice = false;
static int s_pick, s_pick_page;
static const struct { const char *name, *more; uint32_t back, line; } k_games2[4] = {
    {"Samurai Shodown 64", "The first game, from 1997", 0x3a1008, 0xff7a28},
    {"Warriors Rage", "The second game, from 1998", 0x101c40, 0x5ab4ff},
    {"Play", "The arcade game", 0x3a1008, 0xff7a28},
    {"Practice", "Moves one by one, against an idle opponent", 0x103018, 0x3ce678},
};
constexpr int PICK_Y = 34, PICK_H = 86;
void pick_start(int page, int which) { s_pick_page = page; s_pick = which; }
int pick_step(uint32_t down, int x, int y, bool* changed) {
    *changed = down || x >= 0;
    if (x >= 0 && y >= PICK_Y && y < PICK_Y + 2 * PICK_H) return s_pick = (y - PICK_Y) / PICK_H;
    if (s_pick_page && g_can_switch && ((down & B) || (x >= 0 && y >= 216))) return -2;
    if (down & (UP_ | DN)) s_pick ^= 1;
    if (down & (A | STA)) return s_pick;
    return -1;
}
void pick_draw(void) {
    ui_clear();
    ui_text(0, 10, 6, s_pick_page ? "Play or practice?" : "Pick a game", 0xffffff); ui_rule(26); ui_rule(214);
    for (int i = 0; i < 2; i++) {
        const int y = PICK_Y + i * PICK_H; const bool on = i == s_pick; const auto& g = k_games2[s_pick_page * 2 + i];
        ui_box(8, y, 312, y + PICK_H - 8, on ? g.line : 0x34343c);
        ui_box(10, y + 2, 310, y + PICK_H - 10, on ? g.back : 0x141418);
        ui_text(0, 26, y + 20, g.name, on ? 0xffffff : 0xb4b4c0);
        ui_text(1, 26, y + 42, g.more, on ? 0xd8d8e0 : 0x8a8a98);
    }
    ui_text(1, 8, 220, s_pick_page && g_can_switch ? "Tap one, or use the pad and A.   B: back" : "Tap one, or use the pad and A.", 0x9a9aa8);
}
