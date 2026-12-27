// A Link to the Past (USA). Rooms, doors, entrances, people and chests are read from the player's own
// ROM. Formats follow the snesrev/zelda3 project (MIT); no game data is included.
#include "zelda.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {
// Places: 0 to 0x127 are rooms (512 pixels a side); these are the pieces of the overworld.
enum { LIGHT = 0x200, DARK = 0x201, LIGHT_MOUNTAIN = 0x203, DARK_MOUNTAIN = 0x204, MIRE = 0x205, GROVE = 0x280, ZORA = 0x281 };
constexpr int ROOMS = 0xF000, AREAS = 0xF280, INF = 1 << 28;
int w16(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8; }
bool beaten(const uint8_t* r, int room) { return w16(r, ROOMS + room * 2) & 0x800; }

enum Where { Room, Overworld, Piece };
struct Step {
    const char* title;
    Where where; int place, kind;                   // room and person; area and person (-1: its middle); piece
    int entrance;                                   // room behind the front door of the dungeon, or -1
    bool (*done)(const uint8_t*);
};
#define DONE(x) [](const uint8_t* r) -> bool { (void)r; return x; }
const Step STORY[] = {
    {"Hyrule Castle: find your uncle in the secret passage", Room, 0x55, 0x73, 0x55, DONE(r[0xF3C5] >= 1)},
    {"Hyrule Castle: free Zelda from the cells", Room, 0x80, 0x76, 0x61, DONE(r[0xF3CC] == 1 || r[0xF3C5] >= 2)},
    {"Take Zelda to the Sanctuary", Room, 0x12, 0x73, 0x12, DONE(r[0xF3C5] >= 2)},
    {"Eastern Palace: defeat the Armos Knights", Room, 200, 0x53, 0xC9, DONE(beaten(r, 200))},
    {"Eastern ruins: show Sahasrahla the pendant", Room, 0x105, 0x16, 0x105, DONE(r[0xF355] != 0)},
    {"Kakariko library: get the Book of Mudora", Room, 0x107, -1, 0x107, DONE(r[0xF34E] != 0)},
    {"Desert Palace: defeat the Lanmolas", Room, 51, 0x54, 0x84, DONE(beaten(r, 51))},
    {"Death Mountain: help the lost old man", Room, 0xF1, 0xAD, 0xF0, DONE(r[0xF353] != 0)},
    {"Tower of Hera: defeat Moldorm", Room, 7, 0x09, 0x77, DONE(beaten(r, 7))},
    {"Lost Woods: draw the Master Sword", Piece, GROVE, -1, -1, DONE(r[0xF359] >= 2 && r[0xF359] != 0xFF)},
    {"Hyrule Castle Tower: defeat Agahnim", Room, 32, 0x7A, 0xE0, DONE(r[0xF3C5] >= 3)},
    {"Palace of Darkness: defeat the Helmasaur King", Room, 90, 0x92, 0x4A, DONE(beaten(r, 90))},
    {"Zora's waterfall: buy the flippers", Piece, ZORA, -1, -1, DONE(r[0xF356] != 0)},
    {"Swamp Palace: defeat Arrghus", Room, 6, 0x8C, 0x28, DONE(beaten(r, 6))},
    {"Skull Woods: defeat Mothula", Room, 41, 0x88, 0x59, DONE(beaten(r, 41))},
    {"Thieves' Town: defeat Blind", Room, 172, 0xCE, 0xDB, DONE(beaten(r, 172))},
    {"Ice Palace: defeat Kholdstare", Room, 222, 0xA2, 0x0E, DONE(beaten(r, 222))},
    {"Haunted Grove: dig up the flute", Overworld, 0x2A, -1, -1, DONE(r[0xF34C] >= 2)},
    {"Death Mountain: read the Ether tablet", Overworld, 0x03, 0xF2, -1, DONE(r[0xF348] != 0)},
    {"Misery Mire: defeat Vitreous", Room, 144, 0xBD, 0x98, DONE(beaten(r, 144))},
    {"Dark World lake of ill omen: get the Quake Medallion", Overworld, 0x4F, -1, -1, DONE(r[0xF349] != 0)},
    {"Turtle Rock: defeat Trinexx", Room, 164, 0xCB, 0xD6, DONE(beaten(r, 164))},
    {"Ganon's Tower: defeat Agahnim again", Room, 13, 0x7A, 0x0C, DONE((r[AREAS + 0x5B] & 0x20) != 0)},
    {"Pyramid of Power: defeat Ganon", Room, 0, 0xD6, 0x10, DONE(false)},
};
constexpr int STEPS = int(sizeof STORY / sizeof STORY[0]);
}  // namespace

bool Zelda::init(const uint8_t* rom, size_t size) {
    stop();
    if (size < 0x100000 || std::memcmp(rom + 0x7FC0, "THE LEGEND OF ZELDA", 19) || rom[0x7FD9] != 1) return false;
    rom_.assign(rom, rom + size);
    if (w(0x82, 0xC813) == 0x104) return true;     // the first way in is Link's house
    rom_.clear();
    return false;
}

bool Zelda::playing(const uint8_t* r) { int m = r[0x10]; return (m == 7 || m == 9 || m == 0x0B || m == 0x0E) && r[0xF36C] >= 8 && r[0xF36C] <= 0xA0; }

// ---- the ROM ----------------------------------------------------------------------------------

int Zelda::part(int area) {
    if (area == 0x80) return GROVE;
    if (area > 0x80) return ZORA;
    int x = area & 7, y = area >> 3 & 7;
    if (y < 2 && x >= 3 && !(x == 7 && y == 1)) return area & 0x40 ? DARK_MOUNTAIN : LIGHT_MOUNTAIN;
    if ((area & 0x40) && y >= 6 && x < 2) return MIRE;
    return area & 0x40 ? DARK : LIGHT;
}
Spot Zelda::outside(int area, float x, float y) const {
    int gx = int(x) >> 9 & 7, gy = int(y) >> 9 & 7;
    Spot s;
    s.map = part(area >= 0x80 ? area : (area & 0x40) | gy << 3 | gx);
    s.x = x; s.y = y;
    return s;
}

Spot Zelda::person(int room, int kind) const {
    Spot s;
    s.map = room; s.x = (room & 15) * 512.f + 256; s.y = (room >> 4) * 512.f + 256; s.known = false;
    if (kind < 0) return s;
    int p = w(0x89, 0xD62E + room * 2) + 1;
    for (int i = 0; i < 40 && b(0x89, p) != 0xFF; i++, p += 3) if (b(0x89, p + 2) == kind && b(0x89, p + 1) < 0xE0) {
        s.x = (room & 15) * 512.f + (b(0x89, p + 1) & 31) * 16 + 8; s.y = (room >> 4) * 512.f + (b(0x89, p) & 31) * 16 + 8;
        s.known = true;
        break;
    }
    return s;
}

std::vector<Spot> Zelda::peopleOutside(int area, int kind, const uint8_t* r) const {
    std::vector<Spot> v;
    int table = area >= 0x40 || r[0xF3C5] >= 3 ? 0xCA21 : r[0xF3C5] == 2 ? 0xC901 : 0xC881, p = w(0x89, table + area * 2);
    for (int i = 0; i < 40 && b(0x89, p) != 0xFF; i++, p += 3) if (b(0x89, p + 2) == kind)
        v.push_back(outside(area, (area & 7) * 512.f + b(0x89, p + 1) * 16 + 8, (area >> 3 & 7) * 512.f + b(0x89, p) * 16 + 8));
    return v;
}

// The doors in the outer walls of a room.
std::vector<Zelda::Door> Zelda::doors(int room) const {
    static const int TILE[4][3] = {{0x21C, 0x23C, 0x25C}, {0x1D1C, 0x1D3C, 0x1D5C}, {0x784, 0xF84, 0x1784}, {0x7F4, 0xFF4, 0x17F4}};
    std::vector<Door> v;
    int at = 0x8000 + room * 3, p = w(0x1F, at), bank = b(0x1F, at + 2);
    p += 2;
    for (int layer = 0; layer < 3; layer++) {
        bool list = false;
        for (int i = 0; i < 600; i++) {
            int a = w(bank, p);
            if (a == 0xFFFF) { p += 2; break; }
            if (a == 0xFFF0) { p += 2; list = true; break; }
            p += 3;
        }
        if (list) for (int i = 0; i < 40; i++, p += 2) {
            int a = w(bank, p);
            if (a == 0xFFFF) { p += 2; break; }
            int place = a >> 4 & 15, dir = a & 3;
            bool outer = dir == 0 || dir == 2 ? place < 6 : place >= 6 && place < 12;
            if (!outer) continue;
            int t = TILE[dir][place % 3];
            v.push_back({dir, place % 3, (room & 15) * 512.f + (t >> 1 & 63) * 8 + 16, (room >> 4) * 512.f + (t >> 7 & 63) * 8 + 16});
        }
    }
    return v;
}

// ---- what the searches ask -------------------------------------------------------------------

View Zelda::view(const uint8_t* r) const {
    View v;
    if (!playing(r)) return v;
    v.x = w16(r, 0x22) + 8.f; v.y = w16(r, 0x20) + 14.f;
    v.camX = float(w16(r, 0xE2)); v.camY = float(w16(r, 0xE8));
    v.top = 40;                                     // below hearts and items
    int m = r[0x10];
    if (r[0x1B]) { v.map = w16(r, 0xA0); if (v.map >= 0x128) { v.map = -1; return v; } }
    else v.map = outside(r[0x8A], v.x, v.y).map;
    v.show = (m == 7 || m == 9 || m == 0x0B) && r[0x11] == 0 && r[0x13] == 0x0F;
    return v;
}

int Zelda::storyStep(const uint8_t* r) const {
    int i = 0;
    while (i < STEPS && STORY[i].done(r)) i++;
    return i;
}
int Zelda::beatCount() const { return STEPS; }
std::string Zelda::beatTitle(int i) const { return i >= 0 && i < STEPS ? STORY[i].title : "Story complete"; }

std::vector<Spot> Zelda::goals(int step, const Snapshot& s) const {
    std::vector<Spot> v;
    if (step >= STEPS) return v;
    const Step& t = STORY[step];
    if (t.where == Room) {
        v.push_back(person(t.place, t.kind));
        if (t.entrance >= 0 && t.entrance != t.place) {           // at least show the way to the front door
            Spot door = person(t.entrance, -1);
            door.extra = 4000;
            v.push_back(door);
        }
    } else if (t.where == Overworld) {
        if (t.kind >= 0) v = peopleOutside(t.place, t.kind, s.ram.data());
        if (v.empty()) v.push_back(outside(t.place, (t.place & 7) * 512.f + 256, (t.place >> 3 & 7) * 512.f + 256));
    } else { Spot p; p.map = t.place; p.known = false; v.push_back(p); }
    return v;
}

std::vector<std::pair<std::string, std::vector<Spot>>> Zelda::sideGoals(const Snapshot& s) const {
    const uint8_t* r = s.ram.data();
    std::vector<Spot> chest, heart;
    int count[0x128] = {}, here = r[0x1B] ? w16(r, 0xA0) : -1;
    for (int i = 0; i < 168; i++) {
        int room = w(0x81, 0xE96E + i * 3) & 0x7FFF;
        if (room >= 0x128) continue;
        int k = count[room]++;
        if (k > 5 || room == here || w16(r, ROOMS + room * 2) & 0x10 << k) continue;
        chest.push_back(person(room, -1));
    }
    for (auto& c : chests(r, here)) chest.push_back(c);
    for (int room = 0; room < 0x128; room++) {
        Spot p = person(room, 0xEB);
        if (p.known && !(w16(r, ROOMS + room * 2) & 0x400) && !(room == here && r[0x403] & 0x40)) heart.push_back(p);
    }
    for (int area = 0; area < 0x80; area++) if (!(r[AREAS + area] & 0x40)) for (auto& p : peopleOutside(area, 0xEB, r)) heart.push_back(p);
    std::vector<std::pair<std::string, std::vector<Spot>>> v;
    if (!chest.empty()) v.push_back({"nearest unopened chest", chest});
    if (!heart.empty()) v.push_back({"nearest Piece of Heart", heart});
    return v;
}

std::vector<Way> Zelda::ways(const Spot& at, const Snapshot& s) const {
    std::vector<Way> v;
    const uint8_t* r = s.ram.data();
    auto add = [&](const Spot& from, const Spot& to, int cost, const char* hint = "") {
        Way t; t.at = from; t.to = to; t.cost = cost; t.hint = hint;
        v.push_back(t);
    };
    auto arrival = [&](int entrance) {                             // where Link stands behind a front door
        Spot t;
        t.map = w(0x82, 0xC813 + entrance * 2); t.x = w(0x82, 0xD063 + entrance * 2) + 8.f; t.y = w(0x82, 0xCF59 + entrance * 2) + 14.f;
        return t;
    };
    struct Front { Spot at; int entrance; };
    auto fronts = [&](bool holes) {
        std::vector<Front> f;
        for (int i = 0; i < (holes ? 19 : 129); i++) {
            int area = holes ? w(0x9B, 0xB826 + i * 2) : w(0x9B, 0xB96F + i * 2), pos = holes ? (w(0x9B, 0xB800 + i * 2) + 0x400) & 0xFFFF : w(0x9B, 0xBA71 + i * 2);
            int e = holes ? b(0x9B, 0xB84C + i) : b(0x9B, 0xBB73 + i);
            if (area >= 0x80 || e >= 133) continue;
            f.push_back({outside(area, (area & 7) * 512.f + (pos >> 1 & 63) * 16 + 8, (area >> 3 & 7) * 512.f + (pos >> 7 & 63) * 16 + 8), e});
        }
        return f;
    };

    if (at.map >= LIGHT) {
        for (int holes = 0; holes < 2; holes++) for (auto& f : fronts(holes)) if (f.at.map == at.map && arrival(f.entrance).map < 0x128) add(f.at, arrival(f.entrance), holes ? 6 : 0);
        Spot here = at;
        here.known = false;                                        // something to do anywhere
        const bool light = at.map == LIGHT || at.map == LIGHT_MOUNTAIN, late = r[0xF3C5] >= 3;
        if (!light && at.map < GROVE && r[0xF353] == 2) add(here, outside((int(at.y) >> 9 & 7) << 3 | (int(at.x) >> 9 & 7), at.x, at.y), 30, "use the Magic Mirror");
        if (light && r[0xF34C] == 3) for (int i = 0; i < 8; i++)
            add(here, outside(w(0x82, 0xEAE5 + i * 2) & 0x3F, float(w(0x82, 0xEB8F + i * 2)), float(w(0x82, 0xEB6D + i * 2))), 120, "play the flute");
        if (light && late) {
            for (int area = 0; area < 0x40; area++) {
                int p = w(0x9B, 0xC2F9 + area * 2);
                for (int i = 0; i < 60 && w(0x9B, p) != 0xFFFF; i++, p += 3) if (b(0x9B, p + 2) == 0x82) {
                    int pos = w(0x9B, p);
                    Spot from = outside(area, (area & 7) * 512.f + (pos >> 1 & 63) * 16 + 8, (area >> 3 & 7) * 512.f + (pos >> 7 & 63) * 16 + 8);
                    if (from.map == at.map) add(from, outside(area | 0x40, from.x, from.y), r[0xF354] >= 2 ? 40 : 3000, "a warp tile under the rock");
                }
            }
            if (at.map == LIGHT) add(here, outside(0x5B, 2040, 1700), 200, "use the warp at the gate of Hyrule Castle");
            else add(here, outside(0x43, at.x, at.y), 150, "use the warp on Death Mountain");
        }
        if (at.map == LIGHT) {
            Spot g; g.map = GROVE; g.x = g.y = 256;
            add(outside(0x00, 136, 56), g, 10, "northwest corner of the Lost Woods");
            g.map = ZORA;
            add(outside(0x0F, 7 * 512 + 256, 512 + 48), g, 10, "swim up the waterfall");
            // The cave with the old man leads up the mountain.
            Spot foot, top;
            foot.map = top.map = -1;
            for (auto& f : fronts(false)) { int room = arrival(f.entrance).map; if (room == 0xF0 && f.at.map == LIGHT) foot = f.at; if (room == 0xF1 && f.at.map == LIGHT_MOUNTAIN) top = f.at; }
            if (foot.map >= 0 && top.map >= 0) add(foot, top, r[0xF354] ? 60 : 900, "through the cave");
        }
        return v;
    }
    if (at.map < 0 || at.map >= 0x128) return v;

    const int room = at.map;
    const bool live = r[0x1B] && w16(r, 0xA0) == room;
    // Out through the front door.
    Spot street;
    street.map = -1;
    for (int i = 0; i < 79; i++) if (w(0x82, 0xDD8A + i * 2) == room) street = outside(b(0x82, 0xDE28 + i), w(0x82, 0xE0EF + i * 2) + 8.f, w(0x82, 0xE051 + i * 2) + 14.f);
    if (street.map < 0 && live && r[0xC14C] < 0x80) street = outside(r[0xC14C], w16(r, 0xC14A) + 8.f, w16(r, 0xC148) + 14.f);
    bool out = false;
    if (street.map >= 0) for (int pass = 0; pass < 2 && !out; pass++) for (int e = 0; e < 133 && !out; e++)
        if (arrival(e).map == room && (pass || !live || e == r[0x10E])) { add(arrival(e), street, 0); out = true; }
    if (!out) for (auto& f : fronts(false)) if (arrival(f.entrance).map == room) { Spot t = f.at; t.y += 16; add(arrival(f.entrance), t, 0); }

    // To the rooms next to it, where both have a door in the shared wall.
    static const int NEXT[4] = {-16, 16, -1, 1};
    if (room < 0x100) for (auto& d : doors(room)) {
        int to = room + NEXT[d.dir];
        if (to < 0 || to >= 0x100 || (d.dir >= 2 && (to >> 4) != (room >> 4))) continue;
        for (auto& o : doors(to)) if (o.dir == (d.dir ^ 1) && o.column == d.column) {
            Spot a, z;
            a.map = room; a.x = d.x; a.y = d.y; z.map = to; z.x = o.x; z.y = o.y;
            add(a, z, 2);
            break;
        }
    }
    // Stairs and holes: the head of the room has where they lead. Stairs are seen in the room that is loaded.
    const int head = w(0x04, 0xF502 + room * 2);
    for (int i = 0; i < 5; i++) {
        int to = b(0x04, head + 9 + i);
        if (!to) continue;
        Spot from, z;
        from.map = room; from.known = false; from.x = (room & 15) * 512.f + 256; from.y = (room >> 4) * 512.f + 256;
        z.map = to | (room & 0x100); z.x = (z.map & 15) * 512.f + 256; z.y = (z.map >> 4) * 512.f + 256;
        if (z.map >= 0x128) continue;
        if (live && i) {
            int n = 0; float sx = 0, sy = 0;
            for (int k = 0; k < 0x2000; k++) { int a = r[0x12000 + k]; if (a >= 0x30 && a < 0x38 && (a & 3) == i - 1) { n++; sx += float(k & 63); sy += float(k >> 6 & 63); } }
            if (!n) continue;
            from.known = true; from.x = (room & 15) * 512.f + sx / n * 8 + 4; from.y = (room >> 4) * 512.f + sy / n * 8 + 4;
        }
        add(from, z, i ? 8 : 90, i ? "" : "drop down a hole");
    }
    return v;
}

Field Zelda::field(const Spot& at, const Snapshot& s) const {
    const uint8_t* r = s.ram.data();
    const float x0 = at.x, y0 = at.y;
    if (at.map >= 0x128 || !r[0x1B] || w16(r, 0xA0) != at.map)
        return [=](float x, float y) { return int(std::abs(x - x0) + std::abs(y - y0)) / 16; };
    // The room that is loaded: around walls and holes. Two layers of 64 x 64 squares of 8 pixels.
    auto cost = std::make_shared<std::vector<int>>(4096, INF);
    auto cell = [](float x, float y) { return (int(y) >> 3 & 63) * 64 + (int(x) >> 3 & 63); };
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    int start = cell(x0, y0);
    (*cost)[size_t(start)] = 0;
    q.push({0, start});
    const int layer = r[0xEE] ? 0x1000 : 0;
    while (!q.empty()) {
        int c = q.top().first, i = q.top().second;
        q.pop();
        if (c > (*cost)[size_t(i)]) continue;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; d++) {
            int x = (i & 63) + dx[d], y = (i >> 6) + dy[d];
            if (x < 0 || y < 0 || x > 63 || y > 63) continue;
            int j = y * 64 + x, a = r[0x12000 + layer + j], k = c + (a >= 1 && a <= 3 ? 40 : a == 0x20 ? 30 : 1);
            if (k < (*cost)[size_t(j)]) { (*cost)[size_t(j)] = k; q.push({k, j}); }
        }
    }
    return [=](float x, float y) { return (*cost)[size_t(cell(x, y))] / 2; };
}

std::vector<Spot> Zelda::chests(const uint8_t* r, int map) const {
    std::vector<Spot> v;
    if (!r[0x1B] || map < 0 || map >= 0x128 || w16(r, 0xA0) != map) return v;
    for (int k = 0; k < 6 && k < w16(r, 0x496) / 2; k++) {
        if (w16(r, 0x402) & 0x100 << k) continue;
        int t = w16(r, 0x6E0 + k * 2) & 0x1FFF;
        Spot s;
        s.map = map; s.x = (map & 15) * 512.f + (t >> 1 & 63) * 8 + 8; s.y = (map >> 4) * 512.f + (t >> 7 & 63) * 8 + 8;
        v.push_back(s);
    }
    return v;
}

uint32_t Zelda::storyHash(const uint8_t* r) const {
    uint32_t h = 2166136261u;
    auto mix = [&](int v) { h = (h ^ uint32_t(v)) * 16777619u; };
    for (int i = 0; i < 0x300; i++) mix(r[ROOMS + i]);              // rooms and areas
    for (int i = 0; i < 0x20; i++) mix(r[0xF340 + i]);
    for (int i : {0xF374, 0xF37A, 0xF3C5, 0xF3C6, 0xF3C9, 0xF3CC, 0x402, 0x403}) mix(r[i]);
    return h;
}

// ---- cheats ----------------------------------------------------------------------------------

void Zelda::cheats(uint8_t* r) {
    if (!playing(r)) return;
    if (settings.fullGauge) {
        r[0xF36E] = 0x80;
        r[0xF377] = std::max<uint8_t>(r[0xF377], 30);
        r[0xF343] = std::max<uint8_t>(r[0xF343], 10);
    }
    if (settings.second && r[0xF36D]) r[0xF36D] = r[0xF36C];
}
bool Zelda::addGold(uint8_t* r, int n) {
    if (!playing(r)) return false;
    int v = std::min(999, w16(r, 0xF360) + n);                      // the counter runs up to it
    r[0xF360] = uint8_t(v); r[0xF361] = uint8_t(v >> 8);
    return true;
}

std::string Zelda::debugExtra(const uint8_t* r) const {
    char t[200];
    std::snprintf(t, sizeof t, "module %02X:%02X light %02X inside %d room %03X area %02X way in %02X progress %02X follower %02X\nitems ", r[0x10], r[0x11], r[0x13], r[0x1B], w16(r, 0xA0), r[0x8A], r[0x10E], r[0xF3C5], r[0xF3CC]);
    std::string s = t;
    for (int i = 0; i < 0x40; i++) { std::snprintf(t, sizeof t, "%02X", r[0xF340 + i]); s += t; }
    return s;
}
