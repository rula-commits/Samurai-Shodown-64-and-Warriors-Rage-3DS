#include "drills.h"
#include "moves_screen.h"
#include <algorithm>
#include <cstring>
std::vector<Drill> g_drills; int g_drill = 0, g_drill_done = 0; std::vector<PastInput> g_past;
namespace {
// ---- reading a command ----------------------------------------------------------------------------------------------
struct Step {
    std::string way;                                    // stick, in order; empty: anything
    int buttons = 0, times = 1; bool hold = false, release = false, keep = false, air = false, low = false, any_way = false;
    std::vector<int> way_at, button_at;                 // places of the arrows and buttons in the text
};
typedef std::vector<Step> Line;                         // one way of doing a part
typedef std::vector<Line> Part;
struct Token { char kind; std::string text; int at; };  // kind: '1' stick, 'A' buttons, ',' then, 'w' word, 'o' or
std::vector<Token> tokens(const char* s) {
    std::vector<Token> r; int at = 0;
    while (*s) {
        if (*s >= '1' && *s <= '9') r.push_back({'1', std::string(1, *s), at++}), s++;
        else if (*s >= 'A' && *s <= 'D') r.push_back({'A', std::string(1, *s), at++}), s++;
        else if (*s == '+' || *s == ',') { r.push_back({*s, "", at++}); s++; }
        else if (*s == '(') { const char* e = strchr(s, ')'); if (!e) break; const std::string w(s + 1, e); r.push_back({w == "or" ? 'o' : w == "then" || w == "hit" ? ',' : 'w', w, at++}); s = e + 1; }
        else s++;
    }
    return r;
}
int way_of(const std::string& w) { const char* n[] = {"Left", "right", "Up", "Down"}; const char d[] = "4682"; for (int i = 0; i < 4; i++) if (w == n[i]) return d[i]; return 0; }
bool read_step(const std::vector<Token>& t, Step& s) {   // false: nothing to press
    bool any = false;
    for (const Token& k : t) {
        if (k.kind == '1') { s.way += k.text; s.way_at.push_back(k.at); any = true; }
        else if (k.kind == 'A') { s.buttons |= 1 << (k.text[0] - 'A'); s.button_at.push_back(k.at); any = true; }
        else if (k.kind == 'w') {
            const std::string& w = k.text;
            if (const int d = way_of(w)) { s.way += (char)d; s.way_at.push_back(k.at); any = true; }
            else if (w == "hold") s.hold = true; else if (w == "release") s.release = true; else if (w == "Mash") s.times = 4;
            else if (w == "Keep") { s.keep = any = true; } else if (w == "AIR") s.air = true; else if (w == "CROUCH") s.low = true;
            else if (w == "direction") s.any_way = any = true;
        }
    }
    return any;
}
typedef std::vector<std::vector<Token>> Pieces;
Pieces split(const std::vector<Token>& t, char by) {
    Pieces r(1);
    for (const Token& k : t) if (k.kind == by) { if (by == 'o' || !r.back().empty()) r.emplace_back(); } else r.back().push_back(k);
    return r;
}
std::vector<Step> ways(const std::vector<Token>& t) {    // one step, with its "or"s
    const Pieces p = split(t, 'o'); std::vector<Step> r; bool air = false, hold = false, mash = false;
    std::vector<Step> waiting;                           // "1 or 2 or 3 + C": the arrows share the button
    bool one_way = p.size() > 1;                         // (only where every piece is a single arrow; the last one has the button)
    for (size_t i = 0; i < p.size(); i++) { Step s; read_step(p[i], s); if (s.way.size() != 1 || (i + 1 < p.size() && s.buttons)) one_way = false; if (s.hold) hold = true; if (s.times > 1) mash = true; }
    Step before; bool have = false;
    for (size_t i = 0; i < p.size(); i++) {
        Step s; if (!read_step(p[i], s)) continue;
        bool rage = false; for (const Token& k : p[i]) if (k.text == "MAX") rage = true;
        if (one_way && !s.buttons) { waiting.push_back(s); continue; }
        for (Step& w : waiting) { w.buttons = s.buttons; w.button_at = s.button_at; r.push_back(w); }
        waiting.clear();
        if (have && s.way.empty() && !s.low && !before.way.empty() && before.buttons && (s.buttons || rage)) { s.way = before.way; s.way_at = before.way_at; }      // "236 + A or B"
        if (s.air) air = true;
        r.push_back(s); before = s; have = true;
    }
    for (Step& s : r) { s.air |= air; s.hold |= hold; if (mash) s.times = 4; if (s.low && s.way.empty()) s.way = "2"; }
    return r;
}
Part read_part(const char* in) {
    const std::vector<Token> t = tokens(in);
    Part r;
    const Pieces whole = split(t, 'o');
    bool lines = whole.size() > 1; size_t n = 0;         // "A,A,A or B,B,B": the whole line one way or the other
    for (size_t i = 0; i < whole.size(); i++) { size_t c = 0; for (const Token& k : whole[i]) c += k.kind == ','; if (!i) n = c; if (c != n || !c) lines = false; }
    if (lines) { for (const auto& w : whole) { Line l; for (const auto& p : split(w, ',')) { Step s; if (read_step(p, s)) l.push_back(s); } r.push_back(l); } return r; }
    r.emplace_back();
    for (const auto& p : split(t, ',')) {
        const std::vector<Step> w = ways(p); if (w.empty()) continue;
        Part next; for (const Line& l : r) for (const Step& s : w) { next.push_back(l); next.back().push_back(s); }
        r = next;
    }
    if (r.size() == 1 && r[0].empty()) r.clear();
    return r;
}
bool has(const char* s, const char* w) { return strstr(s, w) != nullptr; }
bool needs_rage(const char* in) {                         // no way of doing it without the gauge
    std::string s = in; size_t a = 0; bool every = false;
    while (true) { const size_t e = s.find("(or)", a); const std::string p = s.substr(a, e == s.npos ? s.npos : e - a); if (!has(p.c_str(), "(MAX)")) return !a ? false : every; if (!a) every = true; if (e == s.npos) return every; a = e + 4; }
}
bool cannot(const char* in) {                             // needs an opponent who does something, or lies down
    static const char* const w[] = {"(being)", "(knocked)", "(wake-up)", "(crouching)", "(down)", "(Below)", "(Sake)", "(behind)", "(other)", "(floating)"};
    for (int i = 0; i < 9; i++) if (has(in, w[i])) return true;
    return false;
}
bool plain(const char* n) { return !strncmp(n, "Continue", 8) || !strcmp(n, "Mind-game point") || !strcmp(n, "Next part") || !strcmp(n, "Combination starter"); }

// ---- the check ------------------------------------------------------------------------------------------------------
std::vector<Part> s_parts;
struct Try { int part, line, step, count; int t; Lit lit; int held; };      // (all of its steps so far are done; t: when the last was)
std::vector<Try> s_tries;
struct Way { char d; int from, to; };                     // the stick's past
std::vector<Way> s_way;
int s_now, s_group, s_group_t, s_buttons, s_stick; bool s_combo;
Try s_best; bool s_have_best; int s_done_part; Lit s_done_lit;
void light(Lit& l, int at) { if (at < 128) l.w[at >> 6] |= 1ull << (at & 63); }
bool diagonal(char d) { return d == '1' || d == '3' || d == '7' || d == '9'; }
// how many arrows of the way are done now; since: nothing before that counts for ways of several arrows
int way_done(const std::string& w, int since) {
    for (int n = (int)w.size(); n > 0; n--) {
        int k = n - 1; int i = (int)s_way.size() - 1; bool ok = true; int next_from = s_now;
        const int slack = w.size() == 1 ? 5 : 16;
        while (k >= 0) {
            int j = i; while (j >= 0 && s_way[j].d != w[k]) j--;
            if (j >= 0 && next_from - s_way[j].to <= (k == n - 1 ? slack : 22)) {
                if (n > 1 && s_way[j].to < since) { ok = false; break; }
                next_from = s_way[j].from; i = j - 1; k--; continue;
            }
            if (w.size() >= 5 && k > 0 && k < n - 1 && diagonal(w[k])) { k--; continue; }       // a half circle may miss a corner
            ok = false; break;
        }
        if (ok) return n;
    }
    return 0;
}
const Line& line_of(const Try& t) { return s_parts[t.part][t.line]; }
void begin(std::vector<Try>& to, int part, const Try* from) {               // the first step of every line of a part
    while (part < (int)s_parts.size() && s_parts[part].empty()) part++;
    if (part >= (int)s_parts.size()) return;
    for (int l = 0; l < (int)s_parts[part].size(); l++) to.push_back({part, l, 0, 0, from ? from->t : -9999, {}, from ? from->held : 0});
}
bool done_step(Try t, std::vector<Try>& to) {                               // true: that was the last one
    const Step& s = line_of(t)[t.step];
    if (++t.count < s.times) { t.t = s_now; to.push_back(t); return false; }
    for (int a : s.way_at) light(t.lit, a);
    for (int a : s.button_at) light(t.lit, a);
    t.count = 0; t.t = s_now; if (s.buttons) t.held = s.buttons;
    if (++t.step < (int)line_of(t).size()) { to.push_back(t); return false; }
    int next = t.part + 1; while (next < (int)s_parts.size() && s_parts[next].empty()) next++;
    if (next >= (int)s_parts.size()) { s_done_part = t.part; s_done_lit = t.lit; return true; }
    begin(to, next, &t);
    return false;
}
int score(const Try& t) { return t.part * 1000 + t.step * 50 + t.count; }
bool jumped() { for (const Way& w : s_way) if (w.d >= '7' && w.to >= s_now - 75) return true; return false; }
void restart_tries() { s_tries.clear(); begin(s_tries, 0, nullptr); s_have_best = false; s_group = 0; }
} // namespace

bool drills_choose(int id) {
    g_drills.clear(); g_drill = 0; g_past.clear();
    MovesEntry e; const char* section = ""; bool use = false, combo = false;
    struct Up { MovesEntry e; bool usable; }; std::vector<Up> path;
    for (int i = 0; moves_entry(id, i, &e); i++) {
        if (!e.move) {
            section = e.name; path.clear();
            use = strncmp(section, "NORMAL", 6) && strncmp(section, "SYSTEM", 6);
            combo = !strncmp(section, "COMBIN", 6) || !strncmp(section, "S.C.S", 5);
            continue;
        }
        if (!use) continue;
        const bool whole = !strncmp(section, "COMBIN", 6);                    // (each entry there has its beginning in it already)
        if ((int)path.size() > e.depth) path.resize(e.depth);
        const bool alone = has(e.in, "(awakened)") || has(e.in, "(floating)");  // a state you stay in
        bool ok = path.empty() || path.back().usable;
        if (alone) { path.assign(e.depth, Up{{true, 0, "", "", ""}, true}); ok = true; }
        const bool counter = !path.empty() && !strncmp(path.back().e.note, "Counters", 8);         // comes only after the opponent's blow
        ok = ok && !counter && !cannot(e.in);
        while ((int)path.size() < e.depth) path.push_back({{true, 0, "", "", ""}, ok});   // (never needed: the depths have no gaps)
        path.push_back({e, ok});
        if (!ok || read_part(e.in).empty()) continue;
        Drill d{i, section, e.name, e.note, {}, false, true, combo};
        if (whole) d.parts.push_back({e.in});
        else for (const Up& u : path) if (*u.e.in && !read_part(u.e.in).empty()) d.parts.push_back({u.e.in});
        for (const DrillPart& p : d.parts) d.rage |= needs_rage(p.in);
        if (has(e.note, "rage gauge") || has(e.in, "(awakened)")) d.rage = true;
        for (const Up& u : path) if (has(u.e.in, "(awakened)")) d.rage = true;
        if (combo || plain(e.name)) { MovesEntry n; int k = i + 1; while (moves_entry(id, k, &n) && n.move && n.depth > e.depth) { if (!read_part(n.in).empty() && !cannot(n.in)) { d.turn = false; break; } k++; } }
        if (plain(e.name)) {                                                 // the name of what it goes on from
            for (size_t k = path.size(); k--;) if (!plain(path[k].e.name)) { d.name = path[k].e.name; break; }
            if (d.name == e.name) d.name = strncmp(section, "S.C.S", 5) ? "Combination" : path.size() == 1 ? "Combination starter" : "Samurai combination";
        }
        g_drills.push_back(d);
    }
    if (g_drills.empty()) return false;
    int first = 0; while (first < (int)g_drills.size() - 1 && !g_drills[first].turn) first++;
    drills_go(first);
    return true;
}
void drills_go(int n) {
    if (n < 0 || n >= (int)g_drills.size()) return;
    g_drill = n; g_drill_done = 0; s_parts.clear(); s_combo = g_drills[n].combo;
    for (const DrillPart& p : g_drills[n].parts) s_parts.push_back(read_part(p.in));
    restart_tries();
}
void drills_step(int by) {
    const int n = (int)g_drills.size(); if (!n) return;
    int k = g_drill; for (int i = 0; i < n; i++) { k = (k + by + n) % n; if (g_drills[k].turn) break; }
    drills_go(k);
}
int drills_place(int* of) { int at = 0, all = 0; for (int i = 0; i < (int)g_drills.size(); i++) if (g_drills[i].turn) { all++; if (i <= g_drill) at++; } *of = all; return std::max(at, 1); }
int drills_of_entry(int entry) { for (int i = 0; i < (int)g_drills.size(); i++) if (g_drills[i].entry == entry) return i; return -1; }

bool drills_input(int stick, int buttons) {
    if (g_drills.empty()) return false;
    s_now++;
    bool changed = false;
    const char d = (char)('0' + stick);
    const bool new_way = s_way.empty() || s_way.back().d != d;
    if (new_way) { s_way.push_back({d, s_now, s_now}); if (s_way.size() > 64) s_way.erase(s_way.begin()); } else s_way.back().to = s_now;
    const int fresh = buttons & ~s_buttons; s_buttons = buttons;
    if (fresh) { if (!s_group) s_group_t = s_now; s_group |= fresh; }
    int group = 0; if (s_group && s_now - s_group_t >= 3) { group = s_group; s_group = 0; }     // buttons that came together
    if (new_way && stick != 5) { g_past.push_back({(uint8_t)stick, 0}); changed = true; }
    if (group) { g_past.push_back({0, (uint8_t)group}); changed = true; }
    if (g_past.size() > 24) g_past.erase(g_past.begin());
    s_stick = stick;
    if (g_drill_done) { if (!--g_drill_done) { drills_step(1); return true; } return changed; }

    std::vector<Try> next; bool finished = false;
    auto look = [&](const std::vector<Try>& from) {
        for (const Try& t : from) {
            const Step& s = line_of(t)[t.step];
            const bool first = t.part == 0 && t.step == 0 && !t.count;
            const int limit = t.step || t.count ? (s_combo ? 70 : 90) : 110;       // time for the next step
            if (!first && s_now - t.t > limit + (s.way.size() > 1 ? 30 : 0)) continue;
            bool hit = false, lost = false;
            const int since = first ? -9999 : t.t - 6;
            if (s.keep) hit = buttons && s_now - t.t > 24;
            else if (s.release) hit = !(buttons & s.buttons);
            else if (s.buttons) {
                if (s.hold && t.held == -1) hit = (buttons & s.buttons) == s.buttons && s_now - t.t > 20;
                else if (group) {
                    hit = group == s.buttons && way_done(s.way, since) == (int)s.way.size() && (!s.air || jumped());
                    if (s.hold && hit) { Try h = t; h.held = -1; h.t = s_now; next.push_back(h); continue; }
                    lost = !hit;
                }
                if (s.hold && t.held == -1 && !hit && !(buttons & s.buttons)) continue;
            }
            else if (s.any_way) hit = new_way && stick != 5;
            else { hit = new_way && way_done(s.way, first ? -9999 : t.t + 1) == (int)s.way.size() && s_way.back().d == s.way.back(); lost = group && !first; }
            if (hit) finished |= done_step(t, next);
            else if (!lost || first) next.push_back(t);
        }
    };
    look(s_tries);
    std::vector<Try> keep; begin(keep, 0, nullptr);                            // a new try can always begin
    for (const Try& t : next) if (t.part || t.step || t.count || t.held == -1) { bool same = false; for (const Try& k : keep) if (k.part == t.part && k.line == t.line && k.step == t.step && k.count == t.count && k.held == t.held) same = true; if (!same) keep.push_back(t); }
    s_tries.swap(keep);
    if (finished) { g_drill_done = 75; return true; }
    // the one that is furthest, with the arrows of its next step
    const Try* b = nullptr; int bs = -1; Lit bl = {};
    for (const Try& t : s_tries) {
        const Step& s = line_of(t)[t.step]; const bool first = t.part == 0 && t.step == 0 && !t.count;
        int w = s.buttons || !s.way.empty() ? way_done(s.way, first ? -9999 : t.t - 6) : 0;
        const int v = score(t) + w * 3 + (t.held == -1);
        if (v > bs) { bs = v; b = &t; bl = t.lit; for (int i = 0; i < w && i < (int)s.way_at.size(); i++) light(bl, s.way_at[i]); if (t.held == -1) for (int a : s.button_at) light(bl, a); }
    }
    if (b && (!s_have_best || s_best.part != b->part || memcmp(&s_best.lit, &bl, sizeof bl))) { changed = true; s_best = *b; s_best.lit = bl; s_have_best = true; }
    return changed;
}
std::vector<PastInput> drills_example(int way, int gap) {
    std::vector<PastInput> r; int held = 0, last = 0;
    auto put = [&](int d, int b, int n) { while (n--) r.push_back({(uint8_t)d, (uint8_t)b}); };
    put(5, 0, 8);
    for (const Part& p : s_parts) if (!p.empty()) {
        const Line& l = p[way % p.size()];
        for (const Step& s : l) {
            if (s.keep) { held = last; if (r.size() > 12) for (size_t i = r.size() - 12; i < r.size(); i++) r[i].buttons |= held; put(5, held, 30); held = 0; continue; }
            if (s.release) { put(5, 0, 6); held = 0; continue; }
            if (s.any_way) { put(5, 0, 6); put(6, 0, 6); put(5, 0, 4); continue; }
            if (r.size() > 10) put(5, held, gap);
            if (s.air) { put(9, 0, 6); put(5, 0, 14); }
            int d = 5;
            for (size_t i = 0; i < s.way.size(); i++) { if (s.way[i] - '0' == d && d != 5) put(5, held, 3); d = s.way[i] - '0'; put(d, held, 4); }
            for (int n = 0; n < s.times && s.buttons; n++) { put(d, s.buttons, s.hold ? 26 : 5); if (s.hold) held = s.buttons; else if (n + 1 < s.times) put(d, 0, 5); }
            if (s.buttons) last = s.buttons;
        }
    }
    put(5, 0, 30);
    return r;
}
void drills_progress(int* part, Lit* lit) {
    if (g_drill_done) { *part = (int)s_parts.size(); *lit = s_done_lit; return; }
    *part = s_have_best ? s_best.part : 0; *lit = s_have_best ? s_best.lit : Lit{};
}
