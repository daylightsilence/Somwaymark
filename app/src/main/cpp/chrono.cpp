// Chrono Trigger (USA). The story is one counter; which person or place moves it on is read from the
// event scripts in the player's own ROM. Formats follow the public notes of the BelthasarProject (MIT)
// and ct_disassembly; no game data is included.
#include "chrono.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {
struct Step { int value; const char* title; };      // done once the counter has reached the value
const Step STORY[] = {
    {0x03, "Crono's house: get up"}, {0x06, "Leene Square: go to the bell"}, {0x08, "Leene Square: give the girl her pendant back"},
    {0x0A, "Leene Square: try Lucca's Telepod"}, {0x0C, "Leene Square: watch the Telepod"},
    {0x0F, "600 AD: go through Guardia Forest to the castle"}, {0x10, "Guardia Castle: see the Queen in her chamber"},
    {0x12, "Guardia Castle: go back down to the hall"}, {0x15, "Cathedral: look for the missing Queen"},
    {0x1B, "Cathedral: defeat Yakra"}, {0x1C, "Guardia Castle: return with the Queen"}, {0x21, "Guardia Castle: find Marle in the Queen's chamber"},
    {0x27, "Truce Canyon: take the Gate home"}, {0x2A, "1000 AD: bring Marle home to Guardia Castle"}, {0x2D, "Guardia Castle: stand trial"},
    {0x2E, "Prison: find a way out"}, {0x30, "Prison: defeat the Dragon Tank and leave"}, {0x33, "Guardia Forest: get away from the guards"},
    {0x35, "2300 AD: go through Lab 16 to the Arris Dome"}, {0x36, "Arris Dome: reach the Info Center"}, {0x37, "Arris Dome: go back to Doan"},
    {0x3C, "Go through Lab 32 to the Proto Dome"}, {0x49, "Factory: restore the power, then take the Gate in the Proto Dome"},
    {0x4B, "End of Time: speak to the old man"}, {0x4D, "End of Time: meet Spekkio"}, {0x4E, "End of Time: take the light to Medina"},
    {0x51, "Heckran Cave: defeat Heckran"}, {0x54, "Return to 600 AD through the End of Time"},
    {0x57, "Zenan Bridge: bring the knights food from Guardia Castle"}, {0x5A, "Zenan Bridge: push Magus's army back"},
    {0x5D, "Denadoro Mountains: start the climb"}, {0x60, "Denadoro Mountains: win the Masamune"}, {0x66, "Speak to Tata about the Hero Medal"},
    {0x69, "Cursed Woods: visit Frog"}, {0x6C, "1000 AD: show Melchior the broken sword"}, {0x6F, "65,000,000 BC: look for Dreamstone"},
    {0x75, "Ioka: join the feast"}, {0x78, "Ioka: find out who took the Gate Key"}, {0x7B, "Forest Maze: follow the footprints"},
    {0x7D, "Reptite Lair: get the Gate Key back"}, {0x7E, "Mystic Mountain: go back to the Gate"},
    {0x81, "1000 AD: have Melchior repair the Masamune"}, {0x84, "600 AD: bring Frog the Masamune"}, {0x87, "Magic Cave: let Frog open the way"},
    {0x88, "Magus's Castle: go in"}, {0x8D, "Magus's Castle: defeat Magus"}, {0x8E, "Laruba Ruins: speak to Ayla"},
    {0x93, "Dactyl Nest: climb to the top"}, {0x98, "Tyrano Lair: free Kino"}, {0x99, "Tyrano Lair: defeat Azala and the Black Tyrano"},
    {0x9F, "Go into the Gate in the crater"}, {0xA5, "12,000 BC: reach the hall of Zeal Palace"}, {0xA8, "Zeal Palace: face the Queen and Dalton"},
    {0xAB, "Go back to the End of Time"}, {0xBB, "Get the Epoch at the Keeper's Dome, then climb Mount Woe"},
    {0xBD, "Zeal Palace: defeat Dalton"}, {0xCD, "Ocean Palace: reach the Mammon Machine"},
    {0xD2, "Last Village: get the Epoch back from Dalton"}, {0xD3, "North Cape: see who is waiting"},
    {0xD5, "Ask Gaspar about Crono, then climb Death Peak"}, {0xD6, "Defeat Lavos"},
};
constexpr int STEPS = int(sizeof STORY / sizeof STORY[0]);

constexpr size_t F = 0x10000;                       // $7F:0000, the story counter and flags
constexpr int WORLD = 0x1F0, HEROES = 0x2600, HERO = 0x50, PARTY = 0x2980, GOLD = 0x2C53, WON = 0xB28C, TIMER = 0xAFAB, RUNNING = 0xB03A, INF = 1 << 28;
int w16(const uint8_t* r, size_t a) { return r[a] | r[a + 1] << 8; }
int place(const uint8_t* r) { return w16(r, 0x100) & 0x1FF; }
// The program that answers the picture interrupt tells which part of the game is on.
bool onField(const uint8_t* r) { return r[0x503] == 0xC0 && place(r) < WORLD; }
bool onWorld(const uint8_t* r) { return r[0x503] == 0xC2 && w16(r, 0x501) == 0x015E && place(r) >= WORLD; }
bool inFight(const uint8_t* r) { return r[0x503] == 0xD1 && w16(r, 0x501) == 0xE77C; }
bool compare(int a, int c, int how) {
    switch (how & 7) {
        case 0: return a == c; case 1: return a != c; case 2: return a > c; case 3: return a < c;
        case 4: return a >= c; case 5: return a <= c; case 6: return (a & c) != 0; default: return (a | c) != 0;
    }
}
// Does this command give the variable a value that passes the test? Unknown values count as yes.
template <class Need, class Now> bool writes(const uint8_t* c, const Need& n, Now now) {
    auto passes = [&](int v) { return compare(v & 255, n.value, n.how) == n.want; };
    auto local = [&](int a) { return 0x200 + a * 2 == n.at; };
    const int far = c[1] & 0x80 ? 0x100 : 0;
    switch (c[0]) {
        case 0x4F: return local(c[2]) && passes(c[1]);
        case 0x50: return local(c[3]) && passes(c[1]);
        case 0x56: return (c[2] | c[3] << 8) == n.at && passes(c[1]);
        case 0x4A: return (c[1] | c[2] << 8 | c[3] << 16) == 0x7F0000 + n.at && passes(c[4]);
        case 0x75: case 0x76: return local(c[1]) && passes(1);
        case 0x77: return local(c[1]) && passes(0);
        case 0x71: case 0x72: return local(c[1]) && passes(now(n.at) + 1);
        case 0x73: return local(c[1]) && passes(now(n.at) - 1);
        case 0x5B: return local(c[2]) && passes(now(n.at) + c[1]);
        case 0x5F: return local(c[2]) && passes(now(n.at) - c[1]);
        case 0x63: return local(c[2]) && passes(now(n.at) | 1 << (c[1] & 7));
        case 0x64: return local(c[2]) && passes(now(n.at) & ~(1 << (c[1] & 7)));
        case 0x65: return c[2] + far == n.at && passes(now(n.at) | 1 << (c[1] & 7));
        case 0x66: return c[2] + far == n.at && passes(now(n.at) & ~(1 << (c[1] & 7)));
        case 0x51: case 0x52: case 0x5D: case 0x5E: case 0x61: return local(c[2]);
        case 0x58: case 0x59: return (c[2] | c[3] << 8) == n.at;
        default: return false;
    }
}
bool heroLoader(int op) { return op == 0x57 || op == 0x5C || op == 0x62 || op == 0x68 || op == 0x6A || op == 0x6C || op == 0x6D || op == 0x80; }
}  // namespace

bool Chrono::init(const uint8_t* rom, size_t size) {
    stop();
    ready_ = false;
    scenes_.clear(); grids_.clear();
    for (auto& d : doors_) d.clear();
    inFight_ = counting_ = false;
    lastExp_ = owedExp_ = 0;
    if (size < 0x400000 || std::memcmp(rom + 0xFFC0, "CHRONO TRIGGER", 14) || rom[0xFFD9] != 1) return false;
    // The list of chests begins right behind its 513 pointers.
    if (w16(rom, 0x35F000) != 0xF402) return false;
    rom_.assign(rom, rom + size);
    return true;
}

bool Chrono::playing(const uint8_t* r) { return r[PARTY] < 7 && r[HEROES + r[PARTY] * HERO + 0x12] > 0; }

// ---- the ROM ----------------------------------------------------------------------------------

std::vector<uint8_t> Chrono::unpack(const std::vector<uint8_t>& rom, size_t start) {
    std::vector<uint8_t> out;
    const size_t LIMIT = 0x20000;
    auto at = [&](size_t i) { return i < rom.size() ? int(rom[i]) : 0; };
    if (start + 3 > rom.size()) return out;
    size_t p = start + 2, end = p + size_t(at(start) | at(start + 1) << 8);
    const bool small = (at(end) & 0xC0) != 0;
    int bits = 8;
    while (p < rom.size() && out.size() < LIMIT) {
        if (p == end) {
            int n = at(p) & 0x3F;
            if (!n) return out;
            bits = n;
            end = start + size_t(at(p + 1) | at(p + 2) << 8);
            p += 3;
            continue;
        }
        int control = at(p++);
        if (!control) { for (int i = 0; i < 8; i++) out.push_back(uint8_t(at(p++))); continue; }
        for (; bits > 0; bits--, control >>= 1) {
            if (control & 1) {
                int v = at(p) | at(p + 1) << 8, count = (at(p + 1) >> (small ? 3 : 4)) + 3;
                size_t back = size_t(v & (small ? 0x7FF : 0xFFF));
                p += 2;
                if (!back || back > out.size()) return {};
                for (int i = 0; i < count; i++) out.push_back(out[out.size() - back]);
            } else out.push_back(uint8_t(at(p++)));
        }
        bits = 8;
    }
    return {};
}

int Chrono::length(const std::vector<uint8_t>& c, size_t at) {
    auto b = [&](size_t i) { return at + i < c.size() ? int(c[at + i]) : 0; };
    const int op = b(0);
    switch (op) {
        case 0x4E: return 4 + (b(4) | b(5) << 8);
        case 0x2E: return b(1) & 0x40 ? 6 : b(1) & 0x80 ? 3 + (b(3) | b(4) << 8) : 2;
        case 0x88: { int k = b(1); return k == 0x20 || k == 0x30 ? 4 : k >= 0x40 && k < 0x60 ? 5 : k >= 0x80 && k < 0x90 ? 2 + (b(2) | b(3) << 8) : 2; }
        case 0xF1: return b(1) ? 3 : 2;
        case 0xFF: return b(1) == 0x90 || b(1) == 0x97 ? 5 : 2;
        default: break;
    }
    // Bytes of each command, itself included; the rest have one.
    static const uint8_t TWO[] = {0x0A,0x0B,0x0C,0x0D,0x0E,0x10,0x11,0x19,0x1C,0x1E,0x1F,0x20,0x25,0x26,0x29,0x33,0x55,0x5A,0x71,0x72,0x73,0x75,0x76,0x77,
        0x7C,0x7D,0x7F,0x80,0x81,0x82,0x84,0x87,0x89,0x8A,0x8E,0x8F,0x94,0x95,0x9E,0x9F,0xA6,0xA7,0xA8,0xA9,0xAA,0xAB,0xAC,0xAD,0xB5,0xB6,0xBB,0xC1,0xC2,
        0xC5,0xC7,0xC8,0xCA,0xCB,0xD0,0xD1,0xD3,0xD4,0xD6,0xE3,0xE8,0xEA,0xF0,0xF4,0xFD,0x2D,0x30,0x31,0x34,0x35,0x36,0x37,0x38,0x39,0x3B,0x3C,0x3F,0x40,
        0x41,0x42,0x43,0x44};
    static const uint8_t THREE[] = {0x02,0x03,0x04,0x05,0x06,0x07,0x18,0x1A,0x23,0x24,0x27,0x28,0x2C,0x2F,0x3A,0x3D,0x3E,0x45,0x46,0x4F,0x51,0x52,0x5B,0x5D,
        0x5E,0x5F,0x61,0x63,0x64,0x65,0x66,0x67,0x69,0x6B,0x6F,0x70,0x74,0x78,0x83,0x8B,0x8C,0x92,0x96,0x97,0x98,0x99,0x9C,0x9D,0xA0,0xA1,0xB7,0xC0,0xC3,
        0xC4,0xC9,0xCD,0xCE,0xCF,0xD2,0xD5,0xD7,0xD8,0xEB,0xE7};
    static const uint8_t FOUR[] = {0x21,0x22,0x50,0x53,0x54,0x56,0x58,0x59,0x60,0x7A,0x9A,0xB8,0xCC,0xEC};
    static const uint8_t FIVE[] = {0x12,0x14,0x15,0x16,0x6E,0x48,0x49,0x4A,0x4C,0x4D,0x7B,0x8D,0xE2,0xE6,0xDC,0xDD,0xDE,0xDF,0xE0,0xE1};
    static const std::vector<uint8_t> table = [] {
        std::vector<uint8_t> t(256, 1);
        for (int i : TWO) t[size_t(i)] = 2;
        for (int i : THREE) t[size_t(i)] = 3;
        for (int i : FOUR) t[size_t(i)] = 4;
        for (int i : FIVE) t[size_t(i)] = 5;
        t[0x13] = t[0x4B] = 6; t[0xD9] = 7; t[0xE4] = t[0xE5] = 8; t[0xFE] = 18;
        return t;
    }();
    return table[size_t(op)];
}

size_t Chrono::function(const Scene& s, int object, int number) {
    size_t p = size_t(object * 32 + number * 2);
    return p + 1 < s.code.size() ? size_t(s.code[p] | s.code[p + 1] << 8) : s.code.size();
}

void Chrono::begin() {
    if (ready_) return;
    ready_ = true;
    scenes_.resize(WORLD);
    setsStory_.clear();
    for (int m = 0; m < WORLD; m++) {
        Scene& s = scenes_[size_t(m)];
        int script = w(0x360000 + 14 * size_t(m) + 8);
        if (script >= 513) continue;
        size_t from = far(0x3CF9F0 + 3 * size_t(script));
        if (!from) continue;
        auto raw = unpack(rom_, from);
        if (raw.empty() || raw.size() < 1 + size_t(raw[0]) * 32) continue;
        s.objects = raw[0];
        s.code.assign(raw.begin() + 1, raw.end());
        s.party.assign(size_t(s.objects), false);
        for (int o = 0; o < s.objects; o++) {
            size_t p = function(s, o, 0);
            for (int i = 0; i < 40 && p < s.code.size() && s.code[p]; i++) {
                if (heroLoader(s.code[p])) { s.party[size_t(o)] = true; break; }
                p += size_t(length(s.code, p));
            }
        }
        // Which variables ever receive the tile of the leader?
        std::vector<bool> seen(s.code.size());
        for (int o = 0; o < s.objects; o++) for (int f = 0; f < 16; f++)
            for (size_t p = function(s, o, f); p + 3 < s.code.size() && !seen[p]; p += size_t(length(s.code, p))) {
                seen[p] = true;
                int op = s.code[p], who = s.code[p + 1];
                if (op == 0x5A) setsStory_.push_back({who, m});
                if ((op == 0x22 && who == 0) || (op == 0x21 && who / 2 < s.objects && s.party[size_t(who / 2)])) {
                    s.isX[s.code[p + 2]] = true; s.isY[s.code[p + 3]] = true;
                }
            }
    }
    for (size_t i = 0; i < 8; i++) {
        size_t head = 0x60000 + size_t(w(0x6FD00 + 2 * i));
        int list = b(head + 0x15);
        if (!(list & 0x80)) doors_[i] = unpack(rom_, far(0x6FFC0 + 3 * size_t(list)));
    }
}

// ---- scripts ----------------------------------------------------------------------------------

// Follows one function through its tests and the functions it calls. loose: flags may still change.
void Chrono::walk(const Scene& s, int object, int number, const uint8_t* r, int story, bool loose, std::vector<Hit>& out, bool here, const Need* watch) const {
    const auto& c = s.code;
    std::vector<bool> seen(c.size());
    std::vector<Path> todo{{function(s, object, number), story, 0, 255, 0, 255, number == 0, {}}};
    const int LOCAL = 0x200;                        // variables of the place, two bytes each; empty when one arrives
    auto current = [&](int a) { return a < LOCAL || here ? int(r[F + size_t(a)]) : 0; };
    auto go = [&](Path p, size_t at) { p.at = at; if (p.x0 <= p.x1 && p.y0 <= p.y1) todo.push_back(p); };
    while (!todo.empty()) {
        Path p = todo.back();
        todo.pop_back();
        while (p.at < c.size() && !seen[p.at]) {
            const size_t at = p.at;
            seen[at] = true;
            const int op = c[at], n = length(c, at);
            if (at + size_t(n) > c.size()) break;
            auto a = [&](size_t i) { return int(c[at + i]); };
            const size_t next = at + size_t(n), jump = next - 1 + size_t(c[next - 1]);
            int test = -1;                          // 1 true, 0 false, 2 not known, -1 no test
            Need need{-1, 0, 0, true};
            if (watch && writes(&c[at], *watch, current)) out.push_back({false, 0, 0, 0, p, true});
            if (op == 0x00) {
                if (!p.idle) break;                 // the first end of function 0 only starts its idle loop
                p.idle = false;
            }
            switch (op) {
                case 0x02: case 0x03: case 0x04:
                    if (a(1) / 2 < s.objects) { Path q = p; q.idle = false; go(q, function(s, a(1) / 2, a(2) & 15)); }
                    break;
                case 0x10: p.at = at + 1 + size_t(a(1)); continue;
                case 0x11: if (size_t(a(1)) > at + 1) { p.at = c.size(); continue; } p.at = at + 1 - size_t(a(1)); continue;
                case 0x18: test = loose ? 2 : p.story < a(1); break;
                case 0x16: {
                    int flag = a(1) + (a(3) & 0x80 ? 0x100 : 0);
                    test = loose ? 2 : compare(flag ? r[F + size_t(flag)] : p.story, a(2), a(3));
                    if (flag) need = {flag, a(2), a(3) & 7, true};
                    break;
                }
                case 0x12:
                    if (s.isX[a(1)] || s.isY[a(1)]) {
                        Path yes = p, no = p;
                        bool x = s.isX[a(1)];
                        int v = a(2);
                        int &y0 = x ? yes.x0 : yes.y0, &y1 = x ? yes.x1 : yes.y1, &n0 = x ? no.x0 : no.y0, &n1 = x ? no.x1 : no.y1;
                        switch (a(3) & 7) {
                            case 0: y0 = std::max(y0, v); y1 = std::min(y1, v); break;
                            case 1: n0 = std::max(n0, v); n1 = std::min(n1, v); break;
                            case 2: y0 = std::max(y0, v + 1); n1 = std::min(n1, v); break;
                            case 3: y1 = std::min(y1, v - 1); n0 = std::max(n0, v); break;
                            case 4: y0 = std::max(y0, v); n1 = std::min(n1, v - 1); break;
                            case 5: y1 = std::min(y1, v); n0 = std::max(n0, v + 1); break;
                            default: break;
                        }
                        go(no, jump);
                        go(yes, next);
                        p.at = c.size();
                        continue;
                    }
                    test = 2;
                    need = {LOCAL + a(1) * 2, a(2), a(3) & 7, true};
                    break;
                case 0xC9: {
                    bool has = false;
                    for (int i = 0; i < 256; i++) has |= a(1) && r[0x2400 + i] == a(1);
                    test = loose ? 2 : has;
                    break;
                }
                case 0xCF: case 0xD2: {
                    bool has = false;
                    for (int i = 0; i < (op == 0xD2 ? 3 : 9); i++) has |= r[PARTY + i] == a(1);
                    test = loose || !has ? 2 : 1;   // the player can change the party
                    break;
                }
                case 0x13: case 0x14: case 0x15: case 0x1A: case 0x27: case 0x28: case 0x2D: case 0x30: case 0x31: case 0x34: case 0x35: case 0x36:
                case 0x37: case 0x38: case 0x39: case 0x3B: case 0x3C: case 0x3F: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0xCC:
                    test = 2; break;
                case 0x5A: out.push_back({false, a(1), 0, 0, p}); p.story = a(1); break;
                case 0xDC: case 0xDD: case 0xDE: case 0xDF: case 0xE0: case 0xE1:
                    out.push_back({true, (a(1) | a(2) << 8) & 0x1FF, a(3), a(4), p});
                    break;
                default: break;
            }
            if (test == 0) { p.at = jump; continue; }
            if (test == 2) {
                // The way that is open now needs nothing; for the other one somebody has to change the variable.
                Path other = p;
                if (need.at >= 0) {
                    const bool now = compare(current(need.at), need.value, need.how);
                    Path& closed = now ? other : p;
                    need.want = !now;
                    if (closed.needs.size() < 6) closed.needs.push_back(need);
                }
                go(other, jump);
            }
            p.at = next;
        }
    }
}

// Where the player has to be, or whom to speak to, for this to happen.
Spot Chrono::source(const Scene& s, int map, int object, int number, const Hit& h, const Snapshot& snap) const {
    const uint8_t* r = snap.ram.data();
    const bool here = map == place(r) && onField(r);
    Spot at;
    at.map = map; at.known = false;
    if (number) {
        if (here && follow(r, object, at.x, at.y)) { at.known = true; at.id = object; return at; }
        size_t p = function(s, object, 0);
        int story = r[F];
        for (int i = 0; i < 300 && p < s.code.size() && s.code[p]; i++) {
            const int op = s.code[p], n = length(s.code, p);
            if (p + size_t(n) > s.code.size()) break;
            const uint8_t* a = &s.code[p];
            size_t next = p + size_t(n), jump = next - 1 + a[n - 1];
            if (op == 0x8B) { at.x = a[1] * 16.f + 8; at.y = a[2] * 16.f + 15; at.known = true; }
            if (op == 0x8D) { at.x = (a[1] | a[2] << 8) / 16.f; at.y = (a[3] | a[4] << 8) / 16.f; at.known = true; }
            p = next;
            if (op == 0x10) p = next - 1 + a[1];
            if (op == 0x18 && story >= a[1]) p = jump;
            if (op == 0x16) {
                int flag = a[1] + (a[3] & 0x80 ? 0x100 : 0);
                if (!compare(r[F + size_t(flag)], a[2], a[3])) p = jump;
            }
        }
        return at;
    }
    const Path& w = h.when;
    const bool anyX = w.x0 > 0 || w.x1 < 255, anyY = w.y0 > 0 || w.y1 < 255;
    auto middle = [](int lo, int hi) { return lo > 0 && hi < 255 ? (lo + hi) * 8.f + 8 : lo > 0 ? lo * 16.f + 8 : hi * 16.f + 8; };
    if (anyX) at.x = middle(w.x0, w.x1); else if (here) at.x = w16(r, 0x1800 + r[0x197]) / 16.f;
    if (anyY) at.y = middle(w.y0, w.y1); else if (here) at.y = w16(r, 0x1880 + r[0x197]) / 16.f;
    at.known = (anyX && anyY) || ((anyX || anyY) && here);
    return at;
}

// Whom to speak to, or where to stand, so that a variable changes. Somebody else may have to be asked before that.
std::vector<Spot> Chrono::setters(const Need& n, int map, const Snapshot& s, int depth) const {
    std::vector<Spot> found;
    const uint8_t* r = s.ram.data();
    const bool local = n.at >= 0x200;               // only this place has it
    for (int pass = 0; pass < (local || depth > 1 ? 2 : 4) && found.empty(); pass++) {
        if (pass > 1 && ++sweeps_ > 8) break;
        const bool away = pass > 1, loose = pass & 1;        // first with the flags as they are, then as they may become
        for (int m = away ? 0 : map; m < (away ? WORLD : map + 1); m++) {
            const Scene& c = scenes_[size_t(m)];
            const bool here = m == place(r) && onField(r);
            for (int o = 0; o < c.objects; o++) for (int f = 0; f < 3; f++) {
                if (f && (c.party[size_t(o)] || function(c, o, f) == function(c, o, 0))) continue;
                std::vector<Hit> hits;
                walk(c, o, f, r, r[F], loose, hits, here, &n);
                for (auto& h : hits) if (h.sets) {
                    Spot at = source(c, m, o, f, h, s);
                    // Not ready to do it yet: somebody else comes first.
                    std::vector<Spot> before;
                    if (loose && depth < 3) for (auto& next : h.when.needs) if (next.at != n.at && !(before = setters(next, m, s, depth + 1)).empty()) break;
                    if (!before.empty()) found.insert(found.end(), before.begin(), before.end());
                    else if (at.known) found.push_back(at);
                    else if (!loose && depth < 3) for (auto& next : h.when.needs) {
                        if (next.at == n.at) continue;
                        auto more = setters(next, m, s, depth + 1);
                        found.insert(found.end(), more.begin(), more.end());
                        if (!more.empty()) break;
                    }
                    if (found.size() > 12) return found;
                }
            }
        }
    }
    return found;
}

std::vector<Spot> Chrono::goals(int step, const Snapshot& s) const {
    std::vector<Spot> v;
    if (step >= STEPS) return v;
    const uint8_t* r = s.ram.data();
    sweeps_ = 0;
    int now = r[F];
    const int until = STORY[step].value, before = step ? STORY[step - 1].value : 0;
    if (now >= until || now < before) now = before;          // the player chose another step
    for (int loose = 0; loose < 2 && v.empty(); loose++) {
        struct Goal { Spot at; int map; std::vector<Need> needs; };
        std::vector<Goal> all;
        int best = until + 1;
        for (int m = 0; m < WORLD; m++) {
            const Scene& c = scenes_[size_t(m)];
            const bool here = m == place(r) && onField(r);
            for (int o = 0; o < c.objects; o++) for (int f = 0; f < 3; f++) {
                if (f && (c.party[size_t(o)] || function(c, o, f) == function(c, o, 0))) continue;
                std::vector<Hit> hits;
                walk(c, o, f, r, now, loose != 0, hits, here);
                for (auto& h : hits) if (!h.go && h.value > now && h.value <= best && h.value <= until) {
                    if (h.value < best) { best = h.value; all.clear(); }
                    all.push_back({source(c, m, o, f, h, s), m, h.when.needs});
                }
            }
        }
        // Often a script in the background moves the story on, once somebody has been spoken to: then it is that person.
        for (auto& g : all) {
            std::vector<Spot> who;
            if (!g.at.known) for (auto& n : g.needs) { who = setters(n, g.map, s, 0); if (!who.empty()) break; }
            if (who.empty()) v.push_back(g.at); else v.insert(v.end(), who.begin(), who.end());
        }
    }
    // Behind conditions that cannot be followed from here: at least the place where the story moves on next.
    if (v.empty()) {
        int next = 256;
        for (auto& t : setsStory_) if (t.first > now) next = std::min(next, t.first);
        for (auto& t : setsStory_) if (t.first == next && std::none_of(v.begin(), v.end(), [&](const Spot& o) { return o.map == t.second; })) {
            Spot at; at.map = t.second; at.known = false;
            v.push_back(at);
        }
    }
    return v;
}

std::vector<std::pair<std::string, std::vector<Spot>>> Chrono::sideGoals(const Snapshot& s) const {
    std::vector<Spot> v;
    for (int m = 0; m < WORLD; m++) for (auto& c : chests(s.ram.data(), m)) v.push_back(c);
    if (v.empty()) return {};
    return {{"nearest unopened chest", v}};
}

std::vector<Way> Chrono::ways(const Spot& at, const Snapshot& s) const {
    std::vector<Way> v;
    const uint8_t* r = s.ram.data();
    auto arrive = [](int map, int x, int y) {
        Spot to;
        to.map = map;
        if (map >= WORLD) { to.x = x * 8.f; to.y = y * 8.f; } else { to.x = x * 16.f + 8; to.y = y * 16.f + 15; }
        return to;
    };
    if (at.map >= WORLD) {
        const int world = at.map - WORLD;
        if (world > 7) return v;
        const bool here = at.map == place(r) && onWorld(r);
        const uint8_t* list = nullptr;
        int count = 0;
        if (here) { list = r + 0x7E00; count = std::min<int>(r[0x1B38], 160); }
        else if (!doors_[world].empty()) { list = doors_[world].data() + 1; count = std::min<int>(doors_[world][0], int(doors_[world].size() - 1) / 7); }
        for (int i = 0; i < count; i++) {
            const uint8_t* d = list + i * 7;
            int to = (d[3] | d[4] << 8) & 0x1FF;
            if (to >= 0x1F8) continue;
            Way t;
            t.at.map = at.map; t.at.x = (d[0] & 0x7F) * 16.f + 8; t.at.y = d[1] * 16.f + 8;
            t.to = arrive(to, d[5], d[6]);
            if (!(d[0] & 0x80)) t.cost = 400;       // closed for now
            v.push_back(t);
        }
        if (r[0x294] & 0x80) {                      // the Epoch is there
            const bool parked = (w16(r, 0x29F) & 0x1FF) == at.map;
            const int dark = r[F] >= 0xCC ? 0x1F6 : 0x1F4;
            for (int to : {0x1F0, 0x1F1, 0x1F2, 0x1F3, dark, 0x1D9}) {
                if (to == at.map) continue;
                Way t;
                t.at.map = at.map; t.at.known = parked; t.at.x = float(w16(r, 0x290)); t.at.y = float(w16(r, 0x292));
                t.to.map = to; t.to.x = t.at.x; t.to.y = t.at.y;
                t.cost = 40; t.hint = "take the Epoch";
                v.push_back(t);
            }
        }
        return v;
    }
    if (at.map < 0) return v;
    size_t p = 0x250000 + size_t(w(0x250000 + 2 * size_t(at.map))), end = 0x250000 + size_t(w(0x250002 + 2 * size_t(at.map)));
    for (int i = 0; i < 64 && p + 7 <= end; i++, p += 7) {
        int size = b(p + 2), side = ((size & 0x7F) + 1) * 16, to = w(p + 3) & 0x1FF;
        if (to >= 0x1F8) continue;
        Way t;
        t.at.map = at.map;
        t.at.x = b(p) * 16.f + (size & 0x80 ? 16 : side) / 2.f; t.at.y = b(p + 1) * 16.f + (size & 0x80 ? side : 16) / 2.f;
        t.to = arrive(to, b(p + 5), b(p + 6));
        v.push_back(t);
    }
    const Scene& c = scenes_[size_t(at.map)];
    for (int o = 0; o < c.objects; o++) for (int f = 0; f < 3; f++) {
        if (f && (c.party[size_t(o)] || function(c, o, f) == function(c, o, 0))) continue;
        std::vector<Hit> hits;
        walk(c, o, f, r, r[F], false, hits);
        for (auto& h : hits) if (h.go && h.value < 0x1F8 && h.value != at.map) {
            Way t;
            t.at = source(c, at.map, o, f, h, s);
            t.to = arrive(h.value, h.x, h.y);
            t.cost = t.at.known ? 10 : 200;         // not known where: a scene that may never come
            v.push_back(t);
        }
    }
    return v;
}

Field Chrono::field(const Spot& at, const Snapshot&) const {
    const float x0 = at.x, y0 = at.y;
    Field straight = [=](float x, float y) { return int(std::abs(x - x0) + std::abs(y - y0)) / 16; };
    if (at.map < 0 || at.map >= WORLD) return straight;
    auto& grid = grids_[at.map];
    if (!grid) {
        grid = std::make_shared<Grid>();
        int map = w(0x360000 + 14 * size_t(at.map) + 4);
        std::vector<uint8_t> d;
        if (map < 202) d = unpack(rom_, far(0x361E00 + 3 * size_t(map)));
        if (d.size() > 6) {
            auto side = [](int v, int shift) { return ((v >> shift) & 3) * 16 + 16; };
            int w1 = side(d[0], 0), h1 = side(d[0], 2), w2 = side(d[0], 4), h2 = side(d[0], 6);
            size_t p = 6 + size_t(w1 * h1 + w2 * h2) + (d[1] & 0x80 ? size_t(side(d[1], 0) * side(d[1], 2)) : 0);
            grid->w = std::max(w1, w2); grid->h = std::max(h1, h2);
            const size_t all = size_t(grid->w * grid->h);
            while (grid->wall.size() < all && p + 2 < d.size()) {
                const uint8_t wall = (d[p] >> 2 & 0x1F) == 1;
                int n = 1;
                if (d[p] & 0x80) { n = p + 3 < d.size() ? d[p + 3] : 1; if (!n) n = 256; p++; }
                p += 3;
                while (n-- > 0 && grid->wall.size() < all) grid->wall.push_back(wall);
            }
            grid->wall.resize(all);
        }
    }
    const int w = grid->w, h = grid->h;
    if (w <= 0 || h <= 0) return straight;
    auto cost = std::make_shared<std::vector<int>>(size_t(w * h), INF);
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    auto cell = [w, h](float x, float y) { return std::max(0, std::min(h - 1, int(y) / 16)) * w + std::max(0, std::min(w - 1, int(x) / 16)); };
    int start = cell(at.x, at.y);
    (*cost)[size_t(start)] = 0;
    q.push({0, start});
    while (!q.empty()) {
        int c = q.top().first, i = q.top().second;
        q.pop();
        if (c > (*cost)[size_t(i)]) continue;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; d++) {
            int x = i % w + dx[d], y = i / w + dy[d];
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            int j = y * w + x, k = c + (grid->wall[size_t(j)] ? 40 : 1);
            if (k < (*cost)[size_t(j)]) { (*cost)[size_t(j)] = k; q.push({k, j}); }
        }
    }
    return [=](float x, float y) { return (*cost)[size_t(cell(x, y))]; };
}

// ---- what the picture shows --------------------------------------------------------------------

View Chrono::view(const uint8_t* r) const {
    View v;
    if (!playing(r)) return v;
    if (onWorld(r)) {
        v.map = place(r);
        v.x = float(w16(r, 0x283)); v.y = float(w16(r, 0x285));
        v.camX = v.x - 128; v.camY = v.y - 112;
        v.show = v.map < 0x1F8 && r[0x1C] == 0 && r[0x1D] == 0x0F && r[0x27C] == 1 && r[0x280] == 0;
    } else if (onField(r)) {
        v.map = place(r);
        const int lead = r[0x197];                  // 0x80: nobody
        if (lead >= 0x80) return v;
        v.x = w16(r, size_t(0x1800 + lead)) / 16.f; v.y = w16(r, size_t(0x1880 + lead)) / 16.f;
        v.camX = float(r[0x1D0A] * 8 + (r[0x1D93] & 7)); v.camY = float(r[0x1D0E] * 8 + (r[0x1D96] & 7));
        v.show = r[0x11F] != 0 && r[0x119] == 0x0F && r[0x129] == 0;
    }
    return v;
}

int Chrono::storyStep(const uint8_t* r) const {
    int i = 0;
    while (i < STEPS && r[F] >= STORY[i].value) i++;
    return i;
}
int Chrono::beatCount() const { return STEPS; }
std::string Chrono::beatTitle(int i) const { return i >= 0 && i < STEPS ? STORY[i].title : "Story complete"; }

bool Chrono::follow(const uint8_t* r, int id, float& x, float& y) const {
    if (id < 0 || id >= 64 || !onField(r)) return false;
    int px = w16(r, size_t(0x1800 + id * 2)), py = w16(r, size_t(0x1880 + id * 2));
    if (!px || !py) return false;                   // not placed
    x = px / 16.f; y = py / 16.f;
    return true;
}

std::vector<Spot> Chrono::chests(const uint8_t* r, int map) const {
    std::vector<Spot> v;
    if (map < 0 || map >= WORLD) return v;
    const size_t bank = 0x350000, first = size_t(w(0x35F000));
    int from = map;
    size_t p = 0, end = 0;
    for (int i = 0; i < 4; i++) {                   // a place may borrow the list of another
        p = size_t(w(0x35F000 + 2 * size_t(from))); end = size_t(w(0x35F002 + 2 * size_t(from)));
        if (p >= end || w(bank + p)) break;
        from = w(bank + p + 2) & 0x1FF;
        p = end;
    }
    for (int i = 0; i < 64 && p + 4 <= end; i++, p += 4) {
        const size_t n = (p - first) / 4;
        if ((w(bank + p + 2) & 0xC000) == 0x4000) continue;       // empty
        if (r[F + 1 + (n >> 3 & 0x3F)] >> (n & 7) & 1) continue;
        Spot s;
        s.map = map; s.x = b(bank + p) * 16.f + 8; s.y = b(bank + p + 1) * 16.f + 8;
        v.push_back(s);
    }
    return v;
}

uint32_t Chrono::storyHash(const uint8_t* r) const {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < 0x200; i++) h = (h ^ r[F + i]) * 16777619u;
    for (size_t i : {0x294, 0x29F, 0x2A0, PARTY, PARTY + 1, PARTY + 2}) h = (h ^ r[i]) * 16777619u;
    return h;
}

// ---- cheats ----------------------------------------------------------------------------------

void Chrono::cheats(uint8_t* r) {
    if (!inFight(r) || !playing(r)) { inFight_ = false; return; }
    if (settings.fullGauge) for (int i = 0; i < 3; i++)
        // One short of the end: the game itself then notices that the gauge is full.
        if (r[RUNNING + i] == 1 && r[TIMER + i] > 1 && w16(r, size_t(0x5E30 + i * 0x80)) > 0) r[TIMER + i] = 1;
    // The total grows with each beaten enemy. When it is handed out the game spends and refills it for
    // every hero, so only a new highest value counts, and only after the total was seen at zero.
    int won = w16(r, WON);
    if (!inFight_) { inFight_ = true; counting_ = false; }
    if (!counting_) { counting_ = won == 0; lastExp_ = 0; return; }
    if (won <= lastExp_) return;
    if (!r[0x2880]) {
        int64_t sum = int64_t(lastExp_) + int64_t(won - lastExp_) * std::max(1, settings.expMultiplier);
        int extra = int(std::min<int64_t>(std::max<int64_t>(0, 65000 - sum), owedExp_));
        owedExp_ -= extra;
        won = std::max(won, int(std::min<int64_t>(65000, sum + extra)));
        r[WON] = uint8_t(won); r[WON + 1] = uint8_t(won >> 8);
    }
    lastExp_ = won;
}

bool Chrono::addGold(uint8_t* r, int n) {
    if (!playing(r)) return false;
    int v = std::min(9999999, (r[GOLD] | r[GOLD + 1] << 8 | r[GOLD + 2] << 16) + n);
    r[GOLD] = uint8_t(v); r[GOLD + 1] = uint8_t(v >> 8); r[GOLD + 2] = uint8_t(v >> 16);
    return true;
}
bool Chrono::addExp(uint8_t* r, int n) {
    if (!playing(r)) return false;
    owedExp_ = std::min(9999999, owedExp_ + n);
    return true;
}

std::string Chrono::debugExtra(const uint8_t* r) const {
    char t[160];
    std::snprintf(t, sizeof t, "story %02X place %03X hook %02X:%04X control %02X light %02X box %02X world %02X lead %02X epoch %02X %03X\nflags ",
        r[F], place(r), r[0x503], w16(r, 0x501), r[0x11F], r[0x119], r[0x129], r[0x27C], r[0x197], r[0x294], w16(r, 0x29F) & 0x1FF);
    std::string s = t;
    for (size_t i = 0; i < 0x200; i++) { std::snprintf(t, sizeof t, "%02X", r[F + i]); s += t; }
    return s;
}

// ---- for the 3D mod -----------------------------------------------------------------------------
// Two grids of 64 rows, 256 bytes each, from $7E:3000 (pictures and walls) and $7E:7000 (levels); from $7E:B000 on
// four tile words for each of 512 pieces of picture.

// Several places share one map, and each has a frame that its camera never leaves; what lies outside belongs to others.
namespace {
struct Shown {
    int x0, x1, y0, y1;
    Shown(const uint8_t* r, int camX, int camY) : x0(r[0x1D1A]), x1(r[0x1D1B]), y0(r[0x1D1C]), y1(r[0x1D1D]) {
        if (x1 - x0 < 15 || y1 - y0 < 13) { x0 = y0 = 0; x1 = y1 = 63; }
        // A scene may move the camera further out, though.
        if (camX < x0 * 16) x0 = std::max(0, camX / 16);
        if (camX + 256 > (x1 + 1) * 16) x1 = std::min(63, (camX + 255) / 16);
        if (camY < y0 * 16) y0 = std::max(0, camY / 16);
        if (camY + 224 > (y1 + 1) * 16) y1 = std::min(63, (camY + 223) / 16);
    }
};
}  // namespace

void Chrono::stageNow(const uint8_t* r, int known, StageNow& n) {
    n.place = place(r);
    n.field = r[0x503] == 0xC0 && n.place < WORLD;
    if (!n.field && !(r[0x503] == 0xD1 && n.place == known)) { n.why = "not in a place on foot"; return; }
    if (!n.field) return;                           // a fight uses the memory of the map for other things
    n.raw.assign(r + 0x3000, r + 0xC000);
    for (size_t a : {0xBCB, 0xBCD, 0xBCF, 0xBD1}) {
        const int s = r[a];
        if (s < 16 || s > 64 || s % 16) { n.why = "map size"; return; }
        n.raw.push_back(uint8_t(s));
    }
    n.camX = float(w16(r, 0x1D0A) * 8 + (r[0x1D87] & 7)); n.camY = float(w16(r, 0x1D0E) * 8 + (r[0x1D89] & 7));
    const Shown a(r, int(n.camX), int(n.camY));
    for (int v : {a.x0, a.x1, a.y0, a.y1}) n.raw.push_back(uint8_t(v));
    n.third = r[0xBCA] & 1;
    // A sky or a deep cave behind these places moves by itself.
    static const int APART[] = {0x1C, 0x5A, 0x64, 0x65, 0x6B, 0x7E, 0xA5, 0xAD, 0xB0, 0xB3, 0x12D, 0x15B, 0x16A, 0x16B, 0x16C, 0x16D, 0x16E, 0x16F, 0x179, 0x1A0, 0x1A6, 0x1A7, 0x1B0, 0x1BE, 0x1BF, 0x1C1, 0x1D3, 0x1E1, 0x1ED};
    for (int p : APART) n.apart |= n.place == p;
    n.under = b(0x360000 + 14 * size_t(n.place) + 1) == 24;       // the Black Omen: machinery below the floor
    const size_t lead = r[0x197];
    if (lead < 0x80) { n.lead = true; n.leadX = w16(r, 0x1800 + lead) / 16.f; n.leadY = w16(r, 0x1880 + lead) / 16.f; }
    auto near = [](int v) { v &= 0x1FF; return v >= 256 ? v - 512 : v; };
    for (size_t s = 0; s < 0x80; s += 2) if (!(r[0x1100 + s] & 0x80) && (r[0xF00 + s] & 0x80))
        n.actors.push_back({w16(r, 0xD00 + s) & 0x1F8, 16, 1, near(w16(r, 0xA00 + s)), near(w16(r, 0xA80 + s)), int(s)});
}

bool Chrono::stageMap(const uint8_t* r, const StageNow& n, StageInput& in) {
    const int w1 = r[0xBCB], h1 = r[0xBCD], w2 = r[0xBCF], h2 = r[0xBD1];
    const Shown a(r, int(n.camX), int(n.camY));
    // A layer smaller than the place repeats, as it does on the console.
    in.w = std::min(64, std::max({w1, w2, a.x1 < 63 ? a.x1 + 1 : 0})); in.h = std::min(64, std::max({h1, h2, a.y1 < 63 ? a.y1 + 1 : 0}));
    if (in.w > 64 || in.h > 64) return false;
    in.cells.resize(size_t(in.w * in.h));
    in.mixed = true;
    // One large thing seen from right above, such as the cockpit of the Epoch: nothing in it stands.
    for (int p : {0x16F, 0x1D8, 0x1D9, 0x150, 0xA5}) in.flat |= n.place == p;
    const int look = b(0x360000 + 14 * size_t(n.place) + 1);      // number of the set of pictures: labs, airship, prison
    in.rocky = n.place == 0x170 || n.place == 0x4B;
    in.dusk = look == 9 || look == 31 || look == 33;
    auto cell = [&](int x, int y) { return size_t(y % std::max(h1, h2) * 256 + x % std::max(w1, w2)); };
    for (int y = 0; y < in.h; y++) for (int x = 0; x < in.w; x++) {
        const size_t i = cell(x, y), ia = size_t(y % h1 * 256 + x % w1), ib = size_t(y % h2 * 256 + x % w2);
        if (x < a.x0 || x > a.x1 || y < a.y0 || y > a.y1) continue;
        StageCell& c = in.cells[size_t(y * in.w + x)];
        const int p = r[0x30C0 + i], shape = p >> 2 & 0x1F;
        c.plane = r[0x7040 + i] & 3;
        // Shapes from 2 on close only part of a block, on either side of it.
        const bool part = shape > 1 && c.plane == 0;
        if (part) for (int d = 0; d < 4; d++) {
            const int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
            const int other = nx < 0 || ny < 0 || nx >= in.w || ny >= in.h ? 0 : r[0x7040 + cell(nx, ny)] & 3;
            if (other) { c.plane = other; break; }
        }
        c.closed = c.plane == 0;
        c.wall = shape == 1 || c.plane == 0;
        c.ramp = c.plane == 3 || shape == 0x16 || shape == 0x17 || shape == 0x1E;
        c.a = r[0x3000 + ia] | (r[0x30C0 + ia] & 1) << 8;
        c.b = r[0x3040 + ib] | (r[0x30C0 + ib] & 2) << 7;
        for (size_t q = 0; q < 4; q++) {
            if (c.a >= 0) c.wa[q] = uint16_t(w16(r, 0xB000 + size_t(c.a) * 8 + q * 2));
            if (c.b >= 0) c.wb[q] = uint16_t(w16(r, 0xB000 + size_t(c.b) * 8 + q * 2));
        }
    }
    return true;
}
