#include "moves_screen.h"
#include "moves_gfx.h"
#include "menu_screen.h"
#include "games.h"                                    // (the first game's super moves are A+B)
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
uint16_t g_moves_px[MOVES_W * MOVES_H];
const char* g_moves_key[4] = {"Y", "X", "B", "A"};
namespace {
constexpr int TOP = 22, BOTTOM = 226, LEFT = 8, RIGHT = 306, ICON = 18, LINE = 20;   // the list lies between TOP and BOTTOM
struct Item { const MEntry* e; bool open, more; };                        // more: something is inside it (follow-ups or a note)
struct Row { const MEntry* e; int item, y, h; bool same; };               // what can be seen now; same: inputs on the name's line
const MList* s_list; std::vector<Item> s_items; std::vector<Row> s_rows; int s_scroll, s_height, s_clip0 = 0, s_clip1 = MOVES_H;

inline void dot(int x, int y, int r, int g, int b, int a) {
    if (!a || x < 0 || x >= MOVES_W || y < s_clip0 || y >= s_clip1) return;
    uint16_t& p = g_moves_px[x * MOVES_H + MOVES_H - 1 - y];
    if (a < 255) {
        const int R = (p >> 11) * 255 / 31, G = ((p >> 5) & 63) * 255 / 63, B = (p & 31) * 255 / 31;
        r = R + (r - R) * a / 255; g = G + (g - G) * a / 255; b = B + (b - B) * a / 255;
    }
    p = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}
void box(int x0, int y0, int x1, int y1, int r, int g, int b, int a = 255) { for (int x = x0; x < x1; x++) for (int y = y0; y < y1; y++) dot(x, y, r, g, b, a); }
int text_w(int f, const char* s, int n = 9999) { int w = 0; for (; *s && n--; s++) { const int c = (uint8_t)*s - 32; if (c >= 0 && c < 95) w += (f ? k_font1 : k_font0)[c].w; } return w; }
int text(int f, int x, int y, const char* s, uint32_t rgb, int n = 9999) {
    const int h = f ? FONT1_H : FONT0_H;
    for (; *s && n--; s++) {
        const int c = (uint8_t)*s - 32; if (c < 0 || c >= 95) continue;
        const MGlyph& g = (f ? k_font1 : k_font0)[c]; const uint8_t* q = (f ? k_font1_px : k_font0_px) + g.at;
        if (y + h > s_clip0 && y < s_clip1) for (int j = 0; j < h; j++) for (int i = 0; i < g.w + 2; i++) dot(x - 1 + i, y + j, rgb >> 16, rgb >> 8 & 255, rgb & 255, q[j * (g.w + 2) + i]);
        x += g.w;
    }
    return x;
}
void icon(int n, int x, int y) {
    if (y + ICON <= s_clip0 || y >= s_clip1) return;
    const uint8_t* q = k_icon_rgba[n];
    for (int j = 0; j < ICON; j++) for (int i = 0; i < ICON; i++, q += 4) dot(x + i, y + j, q[0], q[1], q[2], q[3]);
}
// One line of inputs or several. With paint false it only measures: *wide = the widest line. Returns the lines used.
// 1-9 stick directions as on a number pad, A-D buttons, '+', ',' = then, (word)
const uint64_t* s_lit;                                                    // practice: what is done already
int inputs(const char* s, int x0, int y, int right, bool paint, int* wide) {
    int at = 0;
    const char* const* key = g_moves_key;
    auto ink = [&](int i) -> uint32_t { switch (key[i][1] ? 0 : key[i][0]) { case 'Y': return 0x35d07a; case 'X': return 0x4aa8ff; case 'B': return 0xffd23a; case 'A': return 0xff5a5a; } return 0xd0d0dc; };
    int x = x0, lines = 1, most = 0;
    while (*s) {
        int w, n = 1; const char c = *s;
        if (c >= '1' && c <= '9') w = ICON + 1;
        else if (c >= 'A' && c <= 'D') w = ICON + 1 + text_w(1, key[c - 'A']) + 3;
        else if (c == '+') w = 11;
        else if (c == ',') w = 11;
        else if (c == '(') { while (s[n] && s[n] != ')') n++; w = text_w(1, s + 1, n - 1) + 5; n++; }
        else { s++; continue; }
        int need = w;
        if (!strncmp(s, "(or)", 4)) {                 // keep a second way of doing it in one piece
            const char* e = s + 4; while (*e && strncmp(e, "(or)", 4)) e++;
            const std::string rest(s + 4, e); int r = 0; inputs(rest.c_str(), 0, 0, 9999, false, &r); need = std::min(w + r, right - x0);
        }
        if (x + need > right && x > x0) { x = x0; lines++; }
        if (paint) {
            const int ly = y + (lines - 1) * LINE;
            if (s_lit && at < 128 && s_lit[at >> 6] >> (at & 63) & 1) { box(x - 1, ly - 1, x + w - 2, ly + 19, 22, 120, 60); box(x - 1, ly + 18, x + w - 2, ly + 19, 60, 230, 120); }
            if (c >= '1' && c <= '9') icon(c - '1', x, ly);
            else if (c >= 'A' && c <= 'D') { icon(9 + c - 'A', x, ly); text(1, x + ICON + 1, ly + 5, key[c - 'A'], ink(c - 'A')); }
            else if (c == '+') { box(x + 1, ly + 8, x + 8, ly + 10, 90, 200, 235); box(x + 4, ly + 5, x + 6, ly + 13, 90, 200, 235); }
            else if (c == ',') for (int k = 0; k < 4; k++) { box(x + 2 + k, ly + 5 + k, x + 4 + k, ly + 6 + k, 150, 150, 165); box(x + 2 + k, ly + 12 - k, x + 4 + k, ly + 13 - k, 150, 150, 165); }
            else text(1, x + 2, ly + 3, s + 1, !strncmp(s, "(RAGE)", 6) || !strncmp(s, "(MAX)", 5) ? 0xff6a3a : 0xc8c8d4, n - 2);
        }
        x += w; most = std::max(most, x - x0); s += n; at++;
    }
    if (wide) *wide = most;
    return *s || x > x0 || lines > 1 ? lines : 0;
}
int words(const char* s, int x0, int y, int right, bool paint) {           // small text over several lines; returns how many
    int x = x0, lines = 1;
    while (*s) {
        int n = 0; while (s[n] && s[n] != ' ') n++;
        const int w = text_w(1, s, n);
        if (x + w > right && x > x0) { x = x0; lines++; }
        if (paint) text(1, x, y + (lines - 1) * 13, s, 0xb0b0c0, n);
        x += w + text_w(1, " "); s += n; while (*s == ' ') s++;
    }
    return lines;
}
constexpr int STEP = 10, MARK = 12;                                       // follow-ups move in by STEP; MARK: room for the little triangle
int left_of(const MEntry& e) { return LEFT + MARK + e.depth * STEP; }
void lay_out() {                                                          // the rows that are not inside something closed
    s_rows.clear(); s_height = 0;
    bool section = true; int hidden = 99;                                 // hidden: deeper than this is inside a closed move
    for (size_t i = 0; i < s_items.size(); i++) {
        const Item& it = s_items[i]; const MEntry& e = *it.e;
        Row r{&e, (int)i, s_height, 0, false};
        if (!e.move) { section = it.open; hidden = 99; r.h = 21; }
        else {
            if (!section || e.depth > hidden) continue;
            hidden = it.open ? 99 : e.depth;
            const int x = left_of(e); int w = 0;
            const int lines = inputs(e.in, x, 0, RIGHT, false, &w);
            r.same = lines <= 1 && x + text_w(0, e.name) + 14 + w <= RIGHT;
            r.h = r.same || !lines ? 21 : 17 + lines * LINE + 3;
            if (it.open && *e.note) r.h += words(e.note, x, 0, RIGHT, false) * 13 + 3;
        }
        s_height += r.h; s_rows.push_back(r);
    }
}
void add(const MEntry* e, int count, bool common) {
    for (int i = 0; i < count; i++, e++) {
        Item it{e, false, true};
        if (e->move) it.more = *e->note || (i + 1 < count && e[1].move && e[1].depth > e->depth);
        else it.open = !common && (!strncmp(e->name, "SPECIAL", 7) || !strncmp(e->name, "SUPER", 5));      // the rest opens with a tap
        s_items.push_back(it);
    }
}
void clamp() { s_scroll = std::max(0, std::min(s_scroll, s_height - (BOTTOM - TOP))); }
void rule(int y) { for (int x = 0; x < MOVES_W; x++) { const int t = x * 255 / MOVES_W; dot(x, y, 40 + t * 180 / 255, 50 - t * 20 / 255, 230 - t * 190 / 255, 255); dot(x, y + 1, 40 + t * 180 / 255, 50 - t * 20 / 255, 230 - t * 190 / 255, 255); } }
} // namespace

bool moves_choose(int id) {
    const MList* l = nullptr;
    for (const MList& m : k_lists) if (m.id == id) l = &m;
    if (l == s_list) return l;
    s_list = l; s_scroll = s_height = 0; s_rows.clear(); s_items.clear();
    if (!l) return false;
    add(l->e, l->count, false); if (id >= 0x40) add(k_common2, COMMON2_COUNT, true); else add(k_common, COMMON_COUNT, true);
    static const MEntry note[] = {{0, 0, 0, 0, "ABOUT THIS LIST", "", ""}, {1, 0, 0, 0, "Arrows are for facing right.", "", ""}, {1, 0, 1, 0, "Unofficial translation", "", ""}};
    add(note, 3, true);
    lay_out();
    return true;
}
bool moves_entry(int id, int i, MovesEntry* o) {
    for (const MList& m : k_lists) if (m.id == id) { if (i < 0 || i >= m.count) return false; const MEntry& e = m.e[i]; *o = {e.move != 0, e.depth, e.name, e.in, e.note}; return true; }
    return false;
}
const char* moves_name(int id) { for (const MList& m : k_lists) if (m.id == id) return m.name; return ""; }
int moves_pick(int x, int y) {
    if (!s_list || y < TOP || y >= BOTTOM) return -1;
    for (const Row& r : s_rows) if (y - TOP + s_scroll >= r.y && y - TOP + s_scroll < r.y + r.h) {
        const long n = r.e - s_list->e;
        return !r.e->move || x < left_of(*r.e) || n < 0 || n >= s_list->count ? -1 : (int)n;
    }
    return -1;
}
int ui_inputs(const char* in, int x, int y, int right, bool paint, const uint64_t* lit) { s_lit = lit; const int n = inputs(in, x, y, right, paint, nullptr); s_lit = nullptr; return n; }
int ui_words(const char* s, int x, int y, int right, bool paint) { return words(s, x, y, right, paint); }
const char* g_moves_title = "Samurai Shodown 64";
const char *g_moves_hint = nullptr, *g_moves_corner = nullptr;
void moves_scroll(int dots) { s_scroll += dots; clamp(); }
bool moves_tap(int x, int y) {
    if (y < TOP || y >= BOTTOM) return false;
    for (const Row& r : s_rows) if (y - TOP + s_scroll >= r.y && y - TOP + s_scroll < r.y + r.h) {
        Item& it = s_items[r.item];
        if (!it.more) return false;
        it.open ^= 1;
        if (it.e->move && it.open)                                        // the whole chain at once
            for (size_t i = r.item + 1; i < s_items.size() && s_items[i].e->move && s_items[i].e->depth > it.e->depth; i++) s_items[i].open = true;
        const int at = r.item, was = r.y;
        lay_out();
        if (it.open) for (size_t i = 0; i < s_rows.size(); i++) if (s_rows[i].item == at) {        // show what came out, if it fits
            const bool head = !it.e->move; size_t last = i;
            while (last + 1 < s_rows.size() && s_rows[last + 1].e->move && (head || s_rows[last + 1].e->depth > it.e->depth)) last++;
            s_scroll = std::min(was, std::max(s_scroll, s_rows[last].y + s_rows[last].h - (BOTTOM - TOP)));
        }
        clamp();
        return true;
    }
    return false;
}
void moves_status(const char* status) {
    s_clip0 = 0; s_clip1 = MOVES_H;
    box(0, BOTTOM + 2, MENU_BTN_X, MOVES_H, 0, 0, 0);
    if (status && *status) text(1, LEFT, BOTTOM + 1, status, 0x35d07a);
    else text(1, LEFT, BOTTOM + 1, g_moves_hint ? g_moves_hint : s_list ? "tap: open   drag: scroll" : "SELECT: menu", 0x9a9aa8);
}
void ui_clear(void) { memset(g_moves_px, 0, sizeof g_moves_px); s_clip0 = 0; s_clip1 = MOVES_H; }
void ui_box(int x0, int y0, int x1, int y1, uint32_t c) { box(x0, y0, x1, y1, c >> 16, c >> 8 & 255, c & 255); }
int ui_text(int f, int x, int y, const char* s, uint32_t rgb) { return text(f, x, y, s, rgb); }
int ui_text_w(int f, const char* s) { return text_w(f, s); }
void ui_icon(int n, int x, int y) { icon(n, x, y); }
void ui_rule(int y) { rule(y); }
void moves_draw(const char* status) {
    memset(g_moves_px, 0, sizeof g_moves_px);
    s_clip0 = 0; s_clip1 = MOVES_H;
    if (!s_list) {
        text(0, LEFT, 2, g_moves_title, 0xffffff); rule(TOP - 2); rule(BOTTOM);
        const struct { const char *name, *in; int one; } k[] = {{"Light slash", "A", -1}, {"Medium slash", "B", -1}, {"Strong slash", "AB", ACT_STRONG}, {"Kick, throw", "C", -1}, {"Step (hold: run)", "D", -1},
            {"Combination starter", "CD", ACT_STARTER}, {g_game ? "Super moves" : "Medium slash + kick", "BC", ACT_MEDKICK}, {"Rage explosion", "ABC", ACT_RAGE}};         // one: the button that does it alone
        int y = TOP + 3;
        for (auto& r : k) {
            const std::string in = r.one < 0 ? r.in : "(" + std::string(k_pad[g_set.key[r.one]].name) + ")(or)" + r.in;
            text(0, LEFT, y + 1, r.name, 0xffffff); int w = 0; inputs(in.c_str(), LEFT, 0, 9999, false, &w); inputs(in.c_str(), RIGHT - w, y, 9999, true, nullptr); y += 21;
        }
        text(1, LEFT, y + 2, "START begins a game.", 0xc8c8d4); text(1, LEFT, y + 15, "Your move list appears here in a fight.", 0xc8c8d4);
    }
    else {
        text(0, LEFT, 2, s_list->name, 0xffffff);
        const char* corner = g_moves_corner ? g_moves_corner : "1P"; if (g_moves_corner) box(RIGHT - 6 - text_w(1, corner), 0, MOVES_W, TOP - 3, 70, 12, 24);
        text(1, RIGHT + 6 - text_w(1, corner), 4, corner, g_moves_corner ? 0xffffff : 0xff7a5a);
        s_clip0 = TOP; s_clip1 = BOTTOM;
        for (const Row& r : s_rows) {
            const int y = TOP + r.y - s_scroll;
            if (y + r.h <= TOP || y >= BOTTOM) continue;
            const MEntry& e = *r.e;
            const Item& it = s_items[r.item];
            auto mark = [&](int mx, int my, uint32_t c) {                 // a triangle: pointing right = closed, down = open
                for (int k = 0; k < 5; k++) if (it.open) box(mx + k, my + 2 + k, mx + 9 - k, my + 3 + k, c >> 16, c >> 8 & 255, c & 255); else box(mx + 2 + k, my + k, mx + 3 + k, my + 9 - k, c >> 16, c >> 8 & 255, c & 255);
            };
            if (!e.move) { box(0, y + 1, RIGHT + 4, y + 19, 70, 12, 24); box(0, y + 1, 3, y + 19, 235, 50, 50); mark(LEFT - 2, y + 5, 0xffb0a0); text(1, LEFT + MARK, y + 3, e.name, 0xffb0a0); continue; }
            const int x = left_of(e);
            if (it.more) mark(x - MARK, y + 5, 0x5ac8eb);
            else if (e.depth) { box(x - 8, y + 3, x - 7, y + 10, 120, 120, 135); box(x - 8, y + 9, x - 3, y + 10, 120, 120, 135); }
            const int end = text(0, x, y + 1, e.name, 0xffffff);
            if (e.mine) text(1, end + 1, y + 1, "*", 0x8a8a98);
            int w = 0; const int lines = inputs(e.in, x, 0, RIGHT, false, &w);
            if (r.same) inputs(e.in, RIGHT - w, y + 1, 9999, true, nullptr); else inputs(e.in, x, y + 18, RIGHT, true, nullptr);
            if (it.open && *e.note) words(e.note, x, y + (r.same || !lines ? 19 : 17 + lines * LINE), RIGHT, true);
        }
        const int view = BOTTOM - TOP, len = std::max(14, view * view / s_height), at = TOP + (view - len) * s_scroll / std::max(1, s_height - view);
        box(314, TOP, 316, BOTTOM, 45, 45, 55); box(313, at, 317, at + len, 150, 150, 170);
        s_clip0 = 0; s_clip1 = MOVES_H;
        rule(TOP - 2); rule(BOTTOM);
    }
    moves_status(status);
    box(MENU_BTN_X, MENU_BTN_Y + 1, MOVES_W, MOVES_H, 70, 12, 24); text(1, MENU_BTN_X + 14, BOTTOM + 1, "MENU", 0xffffff);
}
