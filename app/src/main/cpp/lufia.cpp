// Lufia II (USA). The story is 256 flags; which person or place sets the next one is read from the
// event scripts in the player's own ROM. Formats follow the public notes of
// verdite-project/lufia-2-disasm (MIT); no game data is included.
#include "lufia.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {
struct Step { int flag; const char* title; };
// Story flags in the order of the game. Several are only set in passing; goals() then looks further on.
const Step STORY[] = {
    {21, "Elcid: finish the lesson in the Secret Skills Cave"}, {22, "Elcid: have dinner with Tia"},
    {23, "Cave to Sundletan: see what the monsters are up to"}, {24, "Lake Cave: find Tia"},
    {25, "Lake Cave: defeat the giant catfish"}, {26, "Alunze: speak to the King"}, {27, "Alunze cave: get the crown back"},
    {28, "Alunze: return the crown to the King"}, {29, "Alunze Castle basement: defeat Regal Goblin"},
    {30, "Tanbel: meet Guy"}, {31, "Skill tower near Tanbel: defeat Camu"}, {32, "Tanbel: bring Hilda home"},
    {33, "Clamento: speak to Rochy"}, {35, "Ruby Cave: defeat Tarantula"}, {36, "Clamento: speak to Jaffy"},
    {37, "Clamento: finish the business with the Ruby Apple"}, {38, "Go to Parcelyte"}, {39, "Parcelyte Castle: meet Selan"},
    {40, "Selan joins the party"}, {41, "Find Pierre"}, {42, "Find Danielle"}, {44, "Treasure Sword Shrine: defeat both thieves"},
    {45, "Parcelyte: tell the King about Gades"}, {46, "Gordovan West Tower: face Gades"}, {47, "Parcelyte: speak to the King"},
    {48, "Merix: clear the cave to the bridge"}, {49, "Merix: have the bridge repaired"}, {50, "Bound Kingdom: speak to the King"},
    {51, "Northwest dungeon: rescue the Prince"}, {52, "Ancient Tower: set out against Gades"},
    {53, "Return to Parcelyte"}, {55, "Look after little Jeros"}, {57, "Lighthouse: rescue Jeros from Idura"},
    {58, "Phantom Tree Mountain: speak to Jyad"}, {59, "Go with Jyad to Aleyn"}, {60, "Aleyn: rest at the inn"},
    {64, "Tower of Sacrifice: defeat Idura"}, {65, "Karlloon Shrine: put an end to Idura"},
    {66, "Treadool: ask about Lexis"}, {67, "Lexis Shaia's laboratory: speak to Lexis"}, {68, "Aleyn: speak to the shipbuilder"},
    {69, "Treadool: speak to the flower girl"}, {70, "Flower Mountain: get the Pretty Flower"}, {71, "Treadool: bring the flower to Leffa"},
    {72, "Dankirk: speak to the King"}, {73, "Dankirk: hear about the Ruby Icon"}, {74, "Clamento: ask Jaffy about the Ruby Icon"},
    {75, "Take the Ruby Icon to Prince Alex"}, {76, "Return the real Ruby Icon"}, {77, "Have the water gate opened"},
    {78, "Ferim: hear about the jewel in the tower"}, {79, "Northeast Tower: meet Amon"}, {80, "Ferim: return to the King"},
    {81, "Agurio: speak to Iris"}, {83, "Agurio: speak to Kirmo"}, {84, "Mountain of No Return: rescue Milka"},
    {85, "Divine Shrine: defeat Amon"}, {86, "Get the submarine"}, {87, "Shrine of Vengeance: lay the ghost to rest"},
    {88, "Barnan: speak to Iris"}, {89, "Tower of Truth: reach the top"}, {90, "Dragon Mountain: defeat the dragon"},
    {92, "Preamarl: speak to the Mermaid Queen"}, {93, "Defeat the ghost ship"}, {94, "Preamarl: speak to the mermaids"},
    {95, "Chaed: see what happened"}, {96, "Speak to Lexis about the engine"}, {97, "Gratze: get out of the prison"},
    {98, "Gratze: take the engine"}, {99, "Get the airship from Lexis"}, {100, "Narvick: speak to the old man"},
    {102, "Shuman: defeat Gades"}, {103, "Narvick: return to the old man"}, {105, "Stradha: defeat Amon"},
    {106, "Narvick: return to the old man"}, {108, "Kamirno: win the Dual Blade"}, {109, "Go back to Portravia"},
    {110, "Portravia: speak to everybody"}, {111, "Speak to Lexis before the last battle"},
    {112, "Doom Island: defeat Gades"}, {113, "Doom Island: defeat Amon"}, {114, "Doom Island: defeat Erim"}, {115, "Doom Island: defeat Daos"},
};
constexpr int STEPS = int(sizeof STORY / sizeof STORY[0]);

struct Capsule { int flag; const char* title; };
const Capsule CAPSULES[] = {{8, "Capsule monster Jelze"}, {9, "Capsule monster Flash"}, {12, "Capsule monster Gusto"},
    {13, "Capsule monster Zeppy"}, {15, "Capsule monster Sully"}, {16, "Capsule monster Blaze"}};

// Bytes behind each command; 255: a form of its own.
const uint8_t LEN[205] = {0,0,0,0,1,1,1,1,0,0,2,0,0,0,0,0,255,0,255,1,255,3,3,1,1,0,1,1,2,2,2,2,2,2,2,2,2,2,2,2,0,3,3,1,1,1,1,3,2,2,2,2,2,3,1,1,1,0,2,
    1,0,1,0,0,0,255,0,2,3,3,3,1,2,1,1,1,1,1,0,1,0,0,1,1,1,1,0,0,1,1,3,255,0,0,1,1,2,0,0,0,0,0,0,0,2,1,3,0,3,255,255,1,0,0,0,2,1,0,0,1,0,0,2,2,1,1,1,1,1,1,
    0,1,0,2,2,2,0,1,0,3,3,6,3,3,3,2,1,3,3,3,3,0,2,1,1,5,3,1,1,3,6,2,1,2,0,0,0,1,1,2,0,1,2,0,1,2,1,2,2,1,3,0,2,1,0,1,1,0,0,2,1,3,3,2,6,6,2,0,2,0,7,7,3,1,0};

int w16(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8; }
int w24(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8 | r[a + 2] << 16; }
bool flag(const uint8_t* flags, int n) { return flags[n >> 3] >> (n & 7) & 1; }
size_t lo(int bank, int addr) { return size_t(bank & 0x7F) * 0x8000 + size_t(addr & 0x7FFF); }
constexpr int FLAGS = 0x77E, GOLD = 0xA8A, HEROES = 0xBAD, HERO = 0xBE, EXP = 0x5F, IP = 0xBC, WON = 0x1605, INF = 1 << 28;
constexpr size_t SCRIPTS = 7 * 0x8000;
// Which program the interrupt runs tells which part of the game is on.
bool onField(const uint8_t* r) { return r[0x6A] == 0x83 && w16(r, 0x68) == 0x9FA9; }
bool onWorld(const uint8_t* r) { return r[0x6A] == 0x86 && w16(r, 0x68) != 0x81A9; }
bool inFight(const uint8_t* r) { return r[0xA13] == 0xFF && r[0x6A] == 0x85 && w16(r, 0x68) == 0x8DC5; }
}  // namespace

bool Lufia::init(const uint8_t* rom, size_t size) {
    stop();
    inFight_ = false;
    runs_.clear(); runsOf_ = 0;
    if (size < 0x280000 || rom[0x7FD9] != 1) return false;           // USA
    // The file of event scripts begins with MH, and its first map with PH.
    if (rom[SCRIPTS] != 'M' || rom[SCRIPTS + 1] != 'H') return false;
    size_t first = SCRIPTS + (size_t(rom[SCRIPTS + 0x12]) << 15 | size_t((rom[SCRIPTS + 0x10] | rom[SCRIPTS + 0x11] << 8) & 0x7FFF));
    if (first + 2 > size || rom[first] != 'P' || rom[first + 1] != 'H') return false;
    rom_.assign(rom, rom + size);
    return true;
}

bool Lufia::playing(const uint8_t* r) { return !(r[0xA7B] & 0x80) && r[0xA7B] < 7 && w16(r, HEROES + r[0xA7B] * HERO + 0x25) > 0; }

// ---- maps -------------------------------------------------------------------------------------

size_t Lufia::record(int map) const {
    if (map < 0 || map > 241) return 0;
    size_t p = lo(0xCF, 0xFCBC) + 3 * size_t(map);
    return lo(b(p + 2), w(p));
}
size_t Lufia::table(int map, int offset) const { size_t r = record(map); return r ? r + size_t(w(r + size_t(offset))) : 0; }

Spot Lufia::place(int map, int number) const {
    Spot s;
    s.map = map; s.known = false;
    size_t p = table(map, 0x0E);
    if (p) for (int i = 0; i < 128 && b(p) != 0xFF; i++, p += 3)
        if (b(p) == number) { s.x = b(p + 1) * 16.f + 8; s.y = b(p + 2) * 16.f + 8; s.known = true; break; }
    return s;
}

// ---- scripts ----------------------------------------------------------------------------------

void Lufia::walk(Run& out, size_t base, size_t at, const uint8_t* flags, int& budget, int depth) const {
    auto jump = [&](size_t p) { return base + size_t(w(p)); };
    while (budget-- > 0) {
        int op = b(at++);
        if (op >= 205) return;
        size_t p = at;
        std::vector<size_t> choices;
        bool text = false;
        switch (op) {
            case 0x00: case 0x02: case 0x11: case 0x18: case 0x19: case 0x42: case 0x5C: case 0x5D: case 0x84: case 0xA5: return;
            case 0x16: out.goes.push_back({b(p), b(p + 1), b(p + 2)}); return;
            case 0x5E: case 0x83: out.goes.push_back({out.map, -1, b(p)}); return;
            case 0x1A: if (std::find(out.sets.begin(), out.sets.end(), b(p)) == out.sets.end()) out.sets.push_back(b(p)); break;
            case 0x1C: at = jump(p); continue;
            case 0x15: if (flag(flags, b(p))) at = jump(p + 1); else at += 3; continue;
            case 0x6A: if (!flag(flags, b(p))) at = jump(p + 1); else at += 3; continue;
            case 0x08: case 0x13: case 0x9E: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67: at += LEN[op]; text = true; break;
            case 0x10: case 0x12: {
                size_t q = p + (op == 0x12);
                int n = b(q++);
                for (int i = 0; i < n && i < 16; i++, q += 2) choices.push_back(jump(q));
                at = q;
                if (op == 0x12) { if (depth < 12) for (size_t c : choices) walk(out, base, c, flags, budget, depth + 1); return; }
                text = true;
                break;
            }
            case 0x14: {                                            // a list of tests
                int result = -1;                                    // -1: not known
                bool left = false;
                for (int guard = 0; guard < 40; guard++) {
                    int k = b(at++);
                    if (k == 0xFF) break;
                    if ((k & 0xC0) == 0xC0) { int kind = k & 0xF8; at += (kind == 0xC0 ? 2 : 1) + (kind <= 0xD8 ? 2 : 1); result = -1; }
                    else if ((k & 0x30) == 0x10) { at += 2; result = -1; }
                    else if ((k & 0x30) == 0x20 || (k & 0x30) == 0x30) {
                        size_t to = jump(at);
                        at += 2;
                        bool want = (k & 0x30) == 0x20;
                        if (result < 0) { if (depth < 12) walk(out, base, to, flags, budget, depth + 1); }
                        else if (bool(result) == want) { at = to; left = true; break; }
                    } else {
                        int v = flag(flags, b(at++)) != bool(k & 1);
                        if (k & 0x80) result = result < 0 ? (v ? -1 : 0) : (result && v);
                        else if (k & 0x40) result = result < 0 ? (v ? 1 : -1) : (result || v);
                        else result = v;
                    }
                }
                (void)left;
                continue;
            }
            case 0x41: { int k = b(p) >> 4; at += (b(p + 1) != 0xFF && k == 6) ? 3 : 2; continue; }
            case 0x5B: if (b(p) == 3 || b(p) == 6) return; at += 2; continue;
            case 0x6D: case 0x6E: at += 2; while (budget-- > 0 && b(at++)) {} continue;
            default: at += LEN[op]; continue;
        }
        if (!text) { at += LEN[op]; continue; }
        while (budget-- > 0) {                                      // the letters, up to wait, choose or end
            int c = b(at++);
            if (c == 0x00) return;
            if (c == 0x01) break;
            if (c == 0x0B) { if (depth < 12) for (size_t t : choices) walk(out, base, t, flags, budget, depth + 1); break; }
            if (c >= 0x04 && c <= 0x07) at++;
            if (c == 0x0A) at += 2;
        }
    }
}

std::vector<Lufia::Run> Lufia::runs(const Snapshot& s) const {
    std::vector<Run> all;
    for (int m = 0; m < 242; m++) {
        size_t rec = SCRIPTS + 0x10 + 8 * size_t(m), base = SCRIPTS + (size_t(b(rec + 2)) << 15 | size_t(w(rec) & 0x7FFF));
        if (b(base) != 'P' || b(base + 1) != 'H') continue;
        for (int t = 0; t < 4; t++) {
            size_t row = base + size_t(w(base + 2 + 2 * size_t(t)));
            for (int i = 0; i < 128 && b(row) != 0xFF; i++, row += 3) {
                if (t == 0 && b(row) == 3) continue;                // a list of locks, not a script
                Run r;
                r.map = m; r.number = b(row); r.kind = Kind(t);
                int budget = 3000;
                walk(r, base, base + size_t(w(row + 1)), s.ram.data() + FLAGS, budget, 0);
                if (!r.sets.empty() || !r.goes.empty()) all.push_back(r);
            }
        }
    }
    return all;
}

// Where the player has to go to start a script.
std::vector<Spot> Lufia::sources(const std::vector<Run>& all, const Run& r, const Snapshot& s, int depth) const {
    std::vector<Spot> v;
    Spot at;
    at.map = r.map; at.known = false;
    if (r.kind == Person) {
        size_t p = table(r.map, 0x10);
        if (p && r.number >= 0x50) for (int i = 0; i < 64 && b(p) != 0xFF; i++, p += 8)
            if (b(p) == r.number - 0x4F) { at.x = b(p + 1) * 16.f + 8; at.y = b(p + 2) * 16.f + 8; at.known = true; break; }
        if (w16(s.ram.data(), 0x5AC) == r.map) {
            float x, y;
            if (!follow(s.ram.data(), r.number, x, y)) return v;    // not here now
            at.x = x; at.y = y; at.known = true; at.id = r.number;
        }
        v.push_back(at);
    } else if (r.kind == Zone) {
        size_t p = table(r.map, 0x0C);
        if (p) for (int i = 0; i < 64 && b(p) != 0xFF; i++, p += 5)
            if (b(p) == r.number) { at.x = (b(p + 1) + b(p + 3)) * 8.f; at.y = (b(p + 2) + b(p + 4)) * 8.f; at.known = true; break; }
        v.push_back(at);
    } else if (r.kind == Ready) v.push_back(at);
    else if (depth < 4) for (auto& o : all) for (auto& g : o.goes)
        if (g.map == r.map && g.story == r.number && &o != &r) for (auto& q : sources(all, o, s, depth + 1)) v.push_back(q);
    return v;
}

// ---- what the searches ask -------------------------------------------------------------------

View Lufia::view(const uint8_t* r) const {
    View v;
    if (!playing(r)) return v;
    int map = w16(r, 0x5AC);
    if (map > 241) return v;
    v.map = map;
    bool lit = r[0x583] == 0x0F, quiet = !(r[0x99B] & 0x80) && r[0xA13] != 0xFF;
    if (map < 2) {
        v.x = float(w16(r, 0x11E8) & 0xFFF); v.y = float(w16(r, 0x11EA) & 0xFFF);
        v.camX = v.x - 128; v.camY = v.y - 111;
        v.show = onWorld(r) && lit && quiet && r[0x11DE] == 0;      // not while the view is tilted, in the air or under water
        return v;
    }
    v.x = r[0x6BA] * 16.f + 8; v.y = r[0x6E2] * 16.f + 8;
    v.camX = float(int16_t(w16(r, 0x5A4))) + 8; v.camY = float(int16_t(w16(r, 0x5A6)));
    v.show = onField(r) && lit && quiet;
    return v;
}

int Lufia::storyStep(const uint8_t* r) const {
    int last = -1;
    for (int i = 0; i < STEPS; i++) if (flag(r + FLAGS, STORY[i].flag)) last = i;
    return last + 1;
}
int Lufia::beatCount() const { return STEPS; }
std::string Lufia::beatTitle(int i) const { return i >= 0 && i < STEPS ? STORY[i].title : "Story complete"; }

std::vector<Spot> Lufia::goals(int step, const Snapshot& s) const {
    std::vector<Spot> v;
    const auto& all = known(s);
    for (int i = step; i < STEPS && i < step + 4 && v.empty(); i++)
        for (auto& r : all) if (std::find(r.sets.begin(), r.sets.end(), STORY[i].flag) != r.sets.end())
            for (auto& p : sources(all, r, s, 0)) v.push_back(p);
    return v;
}

std::vector<std::pair<std::string, std::vector<Spot>>> Lufia::sideGoals(const Snapshot& s) const {
    std::vector<std::pair<std::string, std::vector<Spot>>> out;
    const auto& all = known(s);
    for (auto& c : CAPSULES) {
        if (flag(s.ram.data() + FLAGS, c.flag)) continue;
        std::vector<Spot> v;
        for (auto& r : all) if (std::find(r.sets.begin(), r.sets.end(), c.flag) != r.sets.end())
            for (auto& p : sources(all, r, s, 0)) v.push_back(p);
        if (!v.empty()) out.push_back({c.title, v});
    }
    return out;
}

const std::vector<Lufia::Run>& Lufia::known(const Snapshot& s) const {
    if (runsOf_ != s.number || runs_.empty()) { runs_ = runs(s); runsOf_ = s.number; }
    return runs_;
}

// Rows of nine bytes: number, area, how, x, y, map. Map FF is the same map: stairs and ladders.
bool Lufia::exitRow(int map, int number, Way& t) const {
    size_t p = table(map, 0x06);
    if (p) for (int i = 0; i < 200 && b(p) != 0xFF; i++, p += 9) if (b(p) == number) {
        int to = b(p + 8) == 0xFF ? map : b(p + 8);
        if (to > 241) return false;
        t.at.map = map; t.at.x = (b(p + 1) + b(p + 3)) * 8.f; t.at.y = (b(p + 2) + b(p + 4)) * 8.f;
        t.at.known = b(p + 1) < b(p + 3) && b(p + 2) < b(p + 4) && b(p + 3) != 0xFF && b(p + 4) != 0xFF;   // else only scripts use it
        t.to.map = to; t.to.x = b(p + 6) * 16.f + 8; t.to.y = b(p + 7) * 16.f + 8;
        return true;
    }
    return false;
}

// Where the party ends up when a script sends it away, through any scenes that follow.
void Lufia::arrivals(const std::vector<Run>& all, const Run::Go& g, int from, int depth, std::vector<Spot>& out) const {
    if (g.story < 0) { Way t; if (exitRow(from, g.place, t)) out.push_back(t.to); return; }
    bool on = false;
    if (depth < 6) for (auto& r : all) if (r.kind == Story && r.map == g.map && r.number == g.story)
        for (auto& n : r.goes) { on = true; arrivals(all, n, r.map, depth + 1, out); }
    if (!on) { Spot s = place(g.map, g.place); if (g.map <= 241) out.push_back(s); }
}

std::vector<Way> Lufia::ways(const Spot& at, const Snapshot& s) const {
    std::vector<Way> v;
    size_t p = table(at.map, 0x06);
    if (p) for (int i = 0; i < 200 && b(p) != 0xFF; i++, p += 9) { Way t; if (exitRow(at.map, b(p), t) && t.at.known) v.push_back(t); }
    const auto& all = known(s);
    for (auto& r : all) if (r.map == at.map && r.kind != Story && !r.goes.empty())
        for (auto& from : sources(all, r, s, 0)) for (auto& g : r.goes) {
            std::vector<Spot> to;
            arrivals(all, g, r.map, 0, to);
            for (auto& t : to) { Way w; w.at = from; w.to = t; w.cost = from.known ? 10 : 200; v.push_back(w); }
        }
    return v;
}

Field Lufia::field(const Spot& at, const Snapshot& s) const {
    const uint8_t* r = s.ram.data();
    int w = 0, h = 0, map = w16(r, 0x5AC);
    std::vector<uint8_t> grid;                                      // cost; walls in bits 6 and 7
    bool sails = !(r[0x9E0] & 0x80), flies = r[0x9DF] >= 2 && sails;
    if (at.map == map && map >= 2 && onField(r)) {
        w = w16(r, 0x5B9); h = w16(r, 0x5BB);
        if (w > 0 && h > 0 && w * h <= 0x4000) for (int i = 0; i < w * h; i++) {
            int a = r[0x4000 + i];
            grid.push_back(uint8_t((a & 8 ? 12 : 1) | (a & 0x10 ? 0x40 : 0) | (a & 0x20 ? 0x80 : 0)));
        }
    } else if (at.map == 0 && map == 0 && onWorld(r) && r[0x9EA] == 0) {
        w = h = 256;
        grid.resize(0x10000);
        size_t blocks = lo(0x9A, 0x8000), squares = lo(0x9E, 0xB000);
        for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {
            int n = w16(r, 0x14040 + ((y >> 1) * 128 + (x >> 1)) * 2) & 0xFFF;
            int sq = this->w(blocks + size_t(n) * 8 + size_t((y & 1) * 4 + (x & 1) * 2)), g = b(squares + size_t(sq) * 5 + 4);
            grid[size_t(y * 256 + x)] = uint8_t(flies ? 1 : g == 0x40 ? 50 : g == 0x30 ? (sails ? 1 : 50) : 1);
        }
    }
    if (grid.empty()) {
        float x0 = at.x, y0 = at.y;
        return [=](float x, float y) { return int(std::abs(x - x0) + std::abs(y - y0)) / 16; };
    }
    auto cost = std::make_shared<std::vector<int>>(grid.size(), INF);
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    int s0 = std::max(0, std::min(h - 1, int(at.y) / 16)) * w + std::max(0, std::min(w - 1, int(at.x) / 16));
    (*cost)[size_t(s0)] = 0;
    q.push({0, s0});
    while (!q.empty()) {
        int c = q.top().first, i = q.top().second; q.pop();
        if (c > (*cost)[size_t(i)]) continue;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; d++) {
            int x = i % w + dx[d], y = i / w + dy[d];
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            int j = y * w + x;
            // A wall belongs to the upper or left side of a square.
            int wall = d == 0 ? grid[size_t(j)] & 0x80 : d == 1 ? grid[size_t(i)] & 0x80 : d == 2 ? grid[size_t(j)] & 0x40 : grid[size_t(i)] & 0x40;
            int k = c + (grid[size_t(j)] & 0x3F) + (wall ? 50 : 0);
            if (k < (*cost)[size_t(j)]) { (*cost)[size_t(j)] = k; q.push({k, j}); }
        }
    }
    return [=](float x, float y) {
        int cx = std::max(0, std::min(w - 1, int(x) / 16)), cy = std::max(0, std::min(h - 1, int(y) / 16));
        return (*cost)[size_t(cy * w + cx)];
    };
}

bool Lufia::follow(const uint8_t* r, int number, float& x, float& y) const {
    for (int i = 0; i < 40; i++) if (r[0x5FA + i] == number && number != 0xFF && !(r[0x622 + i] & 4)) {      // 4: hidden
        x = r[0x6BA + i] * 16.f + 8; y = r[0x6E2 + i] * 16.f + 8;
        return true;
    }
    return false;
}

std::vector<Spot> Lufia::chests(const uint8_t* r, int map) const {
    std::vector<Spot> v;
    if (map < 1 || map > 241) return v;
    size_t list = lo(0x91, 0xB8B5), row = list + size_t(w(list + 2 * size_t(map)));
    if (w(list + 2 * size_t(map)) == 0xFFFF) return v;
    for (int i = 0; i < 32 && b(row) != 0xFF; i++, row += 3) {
        int number = b(row) & 0x1F, bit = b(row + 1) | (b(row) & 0x80) << 1;
        if (bit < 256 && flag(r + 0x93B, bit)) continue;
        size_t p = table(map, 0x26);
        if (p) for (int k = 0; k < 32 && b(p) != 0xFF; k++, p += 4)
            if (b(p) == number && b(p + 1) != 0xFF) { Spot s; s.map = map; s.x = b(p + 1) * 16.f + 8; s.y = b(p + 2) * 16.f + 8; v.push_back(s); break; }
    }
    return v;
}

uint32_t Lufia::storyHash(const uint8_t* r) const {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 32; i++) h = (h ^ r[FLAGS + i]) * 16777619u;
    return h;
}

// ---- cheats ----------------------------------------------------------------------------------

void Lufia::cheats(uint8_t* r) {
    if (!playing(r)) { inFight_ = false; return; }
    if (settings.fullGauge) for (int i = 0; i < 4; i++) { int n = r[0xA7B + i]; if (n < 7) r[HEROES + n * HERO + IP] = 255; }
    // The first five squares after a fight are free, so the count of squares since then stays at none.
    if (settings.second && onWorld(r) && w16(r, 0x5AC) < 2) r[0x11E3] = 0;
    if (!inFight(r)) { inFight_ = false; return; }
    int won = w24(r, WON);
    if (inFight_ && settings.expMultiplier > 1 && won > lastExp_ && won - lastExp_ < 200000) {
        won = int(std::min<int64_t>(9999999, int64_t(lastExp_) + int64_t(won - lastExp_) * settings.expMultiplier));
        r[WON] = uint8_t(won); r[WON + 1] = uint8_t(won >> 8); r[WON + 2] = uint8_t(won >> 16);
    }
    lastExp_ = won;
    inFight_ = true;
}

static void add24(uint8_t* r, int a, int n) {
    int v = std::min(9999999, w24(r, a) + n);
    r[a] = uint8_t(v); r[a + 1] = uint8_t(v >> 8); r[a + 2] = uint8_t(v >> 16);
}
bool Lufia::addGold(uint8_t* r, int n) { if (!playing(r)) return false; add24(r, GOLD, n); return true; }
bool Lufia::addExp(uint8_t* r, int n) {
    if (!playing(r)) return false;
    for (int i = 0; i < 4; i++) { int h = r[0xA7B + i]; if (h < 7) add24(r, HEROES + h * HERO + EXP, n); }
    return true;
}

std::string Lufia::debugExtra(const uint8_t* r) const {
    char b[120];
    std::snprintf(b, sizeof b, "hook %02X:%04X light %d script %02X fight %02X ship %d %d\nflags ", r[0x6A], w16(r, 0x68), r[0x583], r[0x99B], r[0xA13], r[0x9DF], r[0x9E0]);
    std::string s = b;
    for (int i = 0; i < 32; i++) { std::snprintf(b, sizeof b, "%02X", r[FLAGS + i]); s += b; }
    return s;
}

// ---- for the 3D mod -----------------------------------------------------------------------------
// A cell of the map, a word in bank $7F: bits 0-9 the piece of picture, 10 a wall at its upper side, 11 at its left side,
// 12 and 13 both set: a room that is hidden now, 14-15 the height of the floor.

namespace {
struct Layers {
    int w = 0, h = 0, count = 0;
    size_t main = 0, back = 0, words = 0, kinds = 0;
    explicit Layers(const uint8_t* r) {
        const int w0 = w16(r, 0x1D010), h0 = w16(r, 0x1D018), w1 = w16(r, 0x1D012), h1 = w16(r, 0x1D01A);
        const int c0 = w16(r, 0x1D008), c1 = w16(r, 0x1D00A), t = w16(r, 0x1D03C), k = w16(r, 0x1D03E);
        if (w1 < 1 || h1 < 1 || w1 > 255 || h1 > 255 || w1 * h1 > 0x4000 || w0 != w1 || h0 != h1) return;
        if (c0 + w0 * h0 * 2 > 0xC000 || c1 + w1 * h1 * 2 > 0xC000 || t >= k || k > 0xC000 || k - t > 0x2000) return;
        w = w1; h = h1; count = (k - t) / 8;
        back = 0x10000 + size_t(c0); main = 0x10000 + size_t(c1); words = 0x10000 + size_t(t); kinds = 0x10000 + size_t(k);
    }
    int cell(const uint8_t* r, size_t layer, int x, int y) const { return w16(r, int(layer) + (y * w + x) * 2); }
};
}  // namespace

void Lufia::stageNow(const uint8_t* r, int, StageNow& n) {
    n.place = w16(r, 0x5AC);
    n.field = onField(r) && playing(r) && n.place >= 2 && n.place <= 241;
    if (!n.field) { n.why = onWorld(r) ? "the world map stays in 2D" : "not in a place on foot"; return; }
    const Layers m(r);
    if (!m.w) { n.why = "map size"; return; }
    n.camX = float(int16_t(w16(r, 0x1220)) + 8); n.camY = float(int16_t(w16(r, 0x1228)));

    // A part of 64 x 64 cells around the picture. It only moves on when the picture comes near its end.
    auto part = [&](int& origin, int camera, int seen, int size) {
        const int last = std::max(0, size - 64);
        if (originOf_ != n.place || origin > last || (origin > 0 && camera < origin + 12) || (origin < last && camera + seen > origin + 52))
            origin = std::max(0, std::min(last, (camera + seen / 2 - 32 + 4) / 8 * 8));
    };
    part(originX_, int(n.camX) / 16, 16, m.w); part(originY_, int(n.camY) / 16, 14, m.h);
    originOf_ = n.place;
    n.originX = originX_; n.originY = originY_;

    n.raw.assign(r + m.main, r + m.main + m.w * m.h * 2);
    n.raw.insert(n.raw.end(), r + m.back, r + m.back + m.w * m.h * 2);
    n.raw.insert(n.raw.end(), r + m.words, r + m.words + m.count * 9);

    n.lead = true;
    n.leadX = r[0x6BA] * 16.f + 8; n.leadY = r[0x6E2] * 16.f + 15;
    if (w16(r, 0x1D038) > 4 && r[0x1D024] != 0xFF) n.third = r[0x99C] & 1 ? 2 : 1;
    for (int i = 0; i < 40; i++) {
        if (r[0x5FA + i] == 0xFF || (r[0x622 + i] & 4)) continue;
        const int shape = r[0x1E216 + i] & 3, wide = shape & 2 ? 4 : 2, tall = shape & 1 ? 4 : 2;
        const int px = int16_t(w16(r, 0x1DDAE + i * 2)), py = int16_t(w16(r, 0x1DE3E + i * 2));
        n.actors.push_back({r[0x1E25E + i] | (r[0x1E2A6 + i] & 1) << 8, wide, tall, px - int(n.camX) + wide * 4, py - int(n.camY) + 16, int(i)});
    }
}

bool Lufia::stageMap(const uint8_t* r, const StageNow& n, StageInput& in) {
    const Layers m(r);
    if (!m.w) return false;
    auto main = [&](int x, int y) { return m.cell(r, m.main, x, y); };
    auto kind = [&](int x, int y) { const int c = main(x, y) & 0x3FF; return c < m.count ? int(r[m.kinds + size_t(c)]) : 8; };
    // The walls are lines between squares, so what nobody can get to is what stands there. Everybody on the map, its exits
    // and the places that its scripts name are where the search begins.
    std::vector<uint8_t> open(size_t(m.w * m.h), 0);
    std::vector<int> todo;
    auto start = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= m.w || y >= m.h || open[size_t(y * m.w + x)] || kind(x, y) == 8 || kind(x, y) == 9) return;
        open[size_t(y * m.w + x)] = 1; todo.push_back(y * m.w + x);
    };
    for (int i = 0; i < 40; i++) if (r[0x5FA + i] != 0xFF && !(r[0x622 + i] & 6)) start(r[0x6BA + i], r[0x6E2 + i]);
    auto rows = [&](size_t offset, int size, bool area) {
        size_t p = 0xF000 + size_t(w16(r, 0xF000 + int(offset)));
        for (int i = 0; i < 200 && p + size_t(size) < 0xF800 && r[p] != 0xFF; i++, p += size_t(size)) {
            if (!area) { start(r[p + 1], r[p + 2]); continue; }
            for (int y = r[p + 2]; y < std::min(int(r[p + 4]), r[p + 2] + 8); y++) for (int x = r[p + 1]; x < std::min(int(r[p + 3]), r[p + 1] + 8); x++) start(x, y);
        }
    };
    rows(0x06, 9, true);
    while (!todo.empty()) {
        const int k = todo.back(); todo.pop_back();
        const int x = k % m.w, y = k / m.w;
        if (!(main(x, y) & 0x400)) start(x, y - 1);
        if (!(main(x, y) & 0x800)) start(x - 1, y);
        if (y + 1 < m.h && !(main(x, y + 1) & 0x400)) start(x, y + 1);
        if (x + 1 < m.w && !(main(x + 1, y) & 0x800)) start(x + 1, y);
    }
    // Pictures of open doors and changed pieces wait in a corner of the map until they are copied to their place.
    std::vector<uint8_t> spare(size_t(m.w * m.h), 0);
    auto spares = [&](size_t offset, int at, int size) {
        size_t p = 0xF000 + size_t(w16(r, 0xF000 + int(offset)));
        for (int i = 0; i < 200 && p + 10 < 0xF800 && r[p] != 0xFF; i++, p += 10) {
            const int x0 = r[p + size_t(at)], y0 = r[p + size_t(at) + 1], x1 = x0 + r[p + size_t(size)], y1 = y0 + r[p + size_t(size) + 1];
            if (x1 > m.w || y1 > m.h || (x1 - x0) * (y1 - y0) > 400) continue;
            bool lived = false;                     // next to a floor that somebody can get to: a real place
            for (int y = std::max(0, y0 - 1); y <= std::min(m.h - 1, y1); y++) for (int x = std::max(0, x0 - 1); x <= std::min(m.w - 1, x1); x++) lived |= open[size_t(y * m.w + x)] != 0;
            if (!lived) for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) spare[size_t(y * m.w + x)] = 1;
        }
    };
    spares(0x16, 2, 4); spares(0x04, 2, 4); spares(0x04, 6, 8);
    in.w = std::min(64, m.w - n.originX); in.h = std::min(64, m.h - n.originY);
    if (in.w < 1 || in.h < 1) return false;
    in.cells.resize(size_t(in.w * in.h));
    const int cover = m.cell(r, m.back, 0, 0) & 0x3FF;           // what a hidden room shows
    auto words = [&](int piece, uint16_t out[4]) {              // in memory: upper left, lower left, upper right, lower right
        static const int ORDER[4] = {0, 2, 1, 3};
        if (piece < m.count) for (int q = 0; q < 4; q++) out[q] = uint16_t(w16(r, int(m.words) + piece * 8 + ORDER[q] * 2));
    };
    for (int y = 0; y < in.h; y++) for (int x = 0; x < in.w; x++) {
        const int X = x + n.originX, Y = y + n.originY, a = main(X, Y), b = m.cell(r, m.back, X, Y), what = kind(X, Y), height = a >> 14 & 3;
        StageCell& c = in.cells[size_t(y * in.w + x)];
        if (spare[size_t(Y * m.w + X)]) continue;
        const bool hidden = (a & 0x3000) == 0x3000, hiddenBack = (b & 0x3000) == 0x3000;
        c.a = hidden ? cover : a & 0x3FF; c.b = hiddenBack ? cover : b & 0x3FF;
        words(c.a, c.wa); words(c.b, c.wb);
        c.wall = hidden || !open[size_t(Y * m.w + X)];
        c.ramp = height == 3 || what == 2 || what == 3;
        c.plane = height + 1;
        if (!hidden && what == 9) c.hollow = 2;
        else if (!hidden && what == 8) {            // next to a floor, with no wall on the line between
            auto floor = [&](int i, int j) { return i >= 0 && j >= 0 && i < m.w && j < m.h && open[size_t(j * m.w + i)]; };
            if ((floor(X, Y - 1) && !(a & 0x400)) || (floor(X - 1, Y) && !(a & 0x800)) || (floor(X, Y + 1) && !(main(X, Y + 1) & 0x400)) || (floor(X + 1, Y) && !(main(X + 1, Y) & 0x800))) c.hollow = 1;
        }
    }
    return true;
}
