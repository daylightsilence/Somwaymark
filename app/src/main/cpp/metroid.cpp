// Super Metroid. Rooms, doors and items are read from the player's own ROM. Formats follow the
// snesrev/sm project (MIT); item numbers follow theonlydude/RandomMetroidSolver. No game data is included.
#include "metroid.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {
constexpr int INF = 1 << 28, SHIP = 0x91F8, CERES = 0xDF45;
int w16(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8; }
bool has(const uint8_t* r, int bit) { return w16(r, 0x9A4) & bit; }
bool beam(const uint8_t* r, int bit) { return w16(r, 0x9A8) & bit; }
bool boss(const uint8_t* r, int area, int bit) { return r[0xD828 + area] & bit; }
bool event(const uint8_t* r, int n) { return r[0xD820 + (n >> 3)] >> (n & 7) & 1; }
int area(const uint8_t* r) { return w16(r, 0x79F); }
enum { MORPH = 4, BOMBS = 0x1000, SPEED = 0x2000, GRAPPLE = 0x4000 };

struct Step { const char* title; int item, room; bool (*done)(const uint8_t*); };      // an item number, or a room
#define DONE(x) [](const uint8_t* r) -> bool { (void)r; return x; }
const Step STORY[] = {
    {"Ceres: find the baby Metroid", -1, 0xE0B5, DONE(area(r) != 6 || boss(r, 6, 1))},
    {"Ceres: get back to your ship", -1, CERES, DONE(area(r) != 6)},
    {"Blue Brinstar: get the Morphing Ball", 0x1A, 0, DONE(has(r, MORPH))},
    {"Blue Brinstar: get the first Missiles", 0x22, 0, DONE(w16(r, 0x9C8) > 0)},
    {"Crateria: get the Bombs", 0x07, 0, DONE(has(r, BOMBS))},
    {"Pink Brinstar: defeat Spore Spawn", -1, 0x9DC7, DONE(boss(r, 1, 2) || w16(r, 0x9CC) > 0)},
    {"Pink Brinstar: get the Super Missiles", 0x0E, 0, DONE(w16(r, 0x9CC) > 0)},
    {"Norfair: get the Hi-Jump Boots", 0x35, 0, DONE(has(r, 0x100))},
    {"Brinstar: defeat Kraid", -1, 0xA59F, DONE(boss(r, 1, 1))},
    {"Brinstar: get the Varia Suit", 0x30, 0, DONE(has(r, 1))},
    {"Norfair: get the Speed Booster", 0x42, 0, DONE(has(r, SPEED))},
    {"Norfair: get the Ice Beam", 0x32, 0, DONE(beam(r, 2))},
    {"Red Brinstar: get the Power Bombs", 0x28, 0, DONE(w16(r, 0x9D0) > 0)},
    {"Norfair: get past Crocomire to the Grapple Beam", 0x3C, 0, DONE(has(r, GRAPPLE))},
    {"Wrecked Ship: defeat Phantoon", -1, 0xCD13, DONE(boss(r, 3, 1))},
    {"Wrecked Ship: get the Gravity Suit", 0x87, 0, DONE(has(r, 0x20))},
    {"Maridia: defeat Botwoon", -1, 0xD95E, DONE(boss(r, 4, 2))},
    {"Maridia: defeat Draygon", -1, 0xDA60, DONE(boss(r, 4, 1))},
    {"Maridia: get the Space Jump", 0x9A, 0, DONE(has(r, 0x200))},
    {"Lower Norfair: get the Screw Attack", 0x4F, 0, DONE(has(r, 8))},
    {"Lower Norfair: defeat Ridley", -1, 0xB32E, DONE(boss(r, 2, 1))},
    {"Go to the statues above Tourian", -1, 0xA66A, DONE(event(r, 0x0A) || area(r) == 5 || event(r, 0x0E))},
    {"Tourian: defeat Mother Brain", -1, 0xDD58, DONE(event(r, 0x0E))},
    {"Escape to your ship", -1, SHIP, DONE(false)},
};
constexpr int STEPS = int(sizeof STORY / sizeof STORY[0]);
}  // namespace

bool Metroid::init(const uint8_t* rom, size_t size) {
    stop();
    ready_ = false;
    places_.clear();
    if (size < 0x300000 || std::memcmp(rom + 0x7FC0, "Super Metroid", 13)) return false;
    rom_.assign(rom, rom + size);
    if (isRoom(SHIP) && b(0x8F, SHIP + 1) == 0 && isRoom(CERES) && b(0x8F, CERES + 1) == 6) return true;
    rom_.clear();
    return false;
}

bool Metroid::isRoom(int p) const {
    if (p < 0x9000 || p > 0xEFFF) return false;
    int wide = b(0x8F, p + 4), high = b(0x8F, p + 5);
    return b(0x8F, p + 1) < 8 && wide >= 1 && wide <= 16 && high >= 1 && high <= 16 && w(0x8F, p + 9) >= 0x8000;
}

std::vector<uint8_t> Metroid::unpack(int bank, int addr) const {
    std::vector<uint8_t> out;
    size_t p = size_t(bank & 0x7F) * 0x8000 + size_t(addr & 0x7FFF);
    auto next = [&] { return p < rom_.size() ? int(rom_[p++]) : (p++, 0xFF); };
    while (p < rom_.size() && out.size() < 0x10000) {
        int c = next();
        if (c == 0xFF) return out;
        int kind = c & 0xE0, n = (c & 0x1F) + 1;
        if (kind == 0xE0) { kind = c << 3 & 0xE0; n = ((c & 3) << 8 | next()) + 1; }
        if (kind & 0x80) {
            int flip = kind & 0x20 ? 0xFF : 0;
            size_t from;
            if (kind >= 0xC0) { size_t back = size_t(next()); if (!back || back > out.size()) return {}; from = out.size() - back; }
            else { from = size_t(next()); from |= size_t(next()) << 8; }
            for (int i = 0; i < n; i++, from++) { if (from >= out.size()) return {}; out.push_back(uint8_t(out[from] ^ flip)); }
        } else if (kind == 0x20) { int v = next(); out.insert(out.end(), size_t(n), uint8_t(v)); }
        else if (kind == 0x40) { int v[2]; v[0] = next(); v[1] = next(); for (int i = 0; i < n; i++) out.push_back(uint8_t(v[i & 1])); }
        else if (kind == 0x60) { int v = next(); for (int i = 0; i < n; i++) out.push_back(uint8_t(v++)); }
        else for (int i = 0; i < n; i++) out.push_back(uint8_t(next()));
    }
    return {};
}

std::vector<int> Metroid::states(int room) const {
    std::vector<int> v;
    int p = room + 11;
    for (int i = 0; i < 12; i++) {
        int test = w(0x8F, p);
        p += 2;
        if (test == 0xE5E6) { v.push_back(p); break; }
        int skip = test == 0xE612 || test == 0xE629 ? 1 : test == 0xE5EB ? 2 : 0;       // an event or boss; a door
        if (test < 0xE5EB || test > 0xE6A0) break;
        v.push_back(w(0x8F, p + skip));
        p += skip + 2;
    }
    return v;
}

void Metroid::lists(int room, Place& place) const {
    for (int s : states(room)) {
        int p = w(0x8F, s + 20);
        if (p < 0x8000) continue;
        for (int i = 0; i < 80 && w(0x8F, p); i++, p += 6) {
            int kind = w(0x8F, p), number = w(0x8F, p + 4);
            float x = b(0x8F, p + 2) * 16.f + 8, y = b(0x8F, p + 3) * 16.f + 8;
            if (kind >= 0xEED7 && kind <= 0xEFCF) {
                bool known = false;
                for (auto& t : place.things) known |= t.number == (number & 0xFF);
                if (!known) place.things.push_back({number & 0xFF, x, y});
            } else if (kind >= 0xC842 && kind <= 0xC89C && (kind - 0xC842) % 6 == 0) {
                bool known = false;
                for (auto& t : place.locks) known |= t.x == x && t.y == y;
                if (!known) place.locks.push_back({(kind - 0xC842) / 24, number & 0xFF, x, y});     // 0 grey, 1 yellow, 2 green, 3 red
            }
        }
    }
}

void Metroid::begin() {
    if (ready_) return;
    ready_ = true;
    std::vector<int> todo{SHIP, CERES};
    while (!todo.empty() && places_.size() < 400) {
        int room = todo.back();
        todo.pop_back();
        if (places_.count(room) || !isRoom(room)) continue;
        Place& p = places_[room];
        auto all = states(room);
        if (all.empty()) continue;
        p.w = b(0x8F, room + 4) * 16; p.h = b(0x8F, room + 5) * 16;
        auto d = unpack(b(0x8F, all.back() + 2), w(0x8F, all.back()));
        const size_t n = size_t(p.w * p.h);
        if (d.size() < 2 + n * 3) { p.w = p.h = 0; continue; }
        const size_t size = size_t(d[0] | d[1] << 8);
        for (size_t i = 0; i < n; i++) { p.block.push_back(d[2 + i * 2 + 1] >> 4); p.extra.push_back(2 + size + i < d.size() ? d[2 + size + i] : 0); }
        lists(room, p);
        bool seen[128] = {};
        for (size_t i = 0; i < n; i++) if (p.block[i] == 9) seen[p.extra[i] & 127] = true;
        for (int k = 0; k < 128; k++) if (seen[k]) { int to = w(0x83, w(0x8F, w(0x8F, room + 9) + 2 * k)); if (to >= 0x8000) todo.push_back(to); }
    }
}

// ---- what the searches ask -------------------------------------------------------------------

View Metroid::view(const uint8_t* r) const {
    View v;
    int state = w16(r, 0x998), room = w16(r, 0x79B);
    if (state < 8 || state > 0x12 || !isRoom(room)) return v;
    v.map = room;
    v.x = float(w16(r, 0xAF6)); v.y = float(w16(r, 0xAFA));
    v.camX = float(w16(r, 0x911)); v.camY = float(w16(r, 0x915));
    v.top = 42;                                             // below the display
    v.show = state == 8 && r[0x51] == 0x0F;
    v.chart = state == 0x0F && w16(r, 0x763) == 0 && r[0x51] == 0x0F;
    if (v.chart) v.bottom = 200;
    return v;
}

bool Metroid::chart(const uint8_t* r, const Spot& s, float& x, float& y) const {
    if (!isRoom(s.map)) return false;
    int px = s.known ? int(s.x) >> 8 : b(0x8F, s.map + 4) / 2, py = s.known ? int(s.y) >> 8 : b(0x8F, s.map + 5) / 2;
    x = float(8 * (b(0x8F, s.map + 2) + px) - int16_t(w16(r, 0xB1)) + 4);
    y = float(8 * (b(0x8F, s.map + 3) + py + 1) - int16_t(w16(r, 0xB3)) + 4);
    return true;
}

int Metroid::storyStep(const uint8_t* r) const {
    int i = 0;
    while (i < STEPS && STORY[i].done(r)) i++;
    return i;
}
int Metroid::beatCount() const { return STEPS; }
std::string Metroid::beatTitle(int i) const { return i >= 0 && i < STEPS ? STORY[i].title : "Story complete"; }

std::vector<Spot> Metroid::goals(int step, const Snapshot&) const {
    std::vector<Spot> v;
    if (step >= STEPS) return v;
    const Step& t = STORY[step];
    if (t.item >= 0) {
        for (auto& p : places_) for (auto& i : p.second.things) if (i.number == t.item) { Spot s; s.map = p.first; s.x = i.x; s.y = i.y; v.push_back(s); }
    } else {
        Spot s;
        s.map = t.room; s.x = b(0x8F, t.room + 4) * 128.f; s.y = b(0x8F, t.room + 5) * 128.f;
        if (t.room == SHIP) { s.x = 0x480; s.y = 0x480; }
        v.push_back(s);
    }
    return v;
}

std::vector<std::pair<std::string, std::vector<Spot>>> Metroid::sideGoals(const Snapshot& s) const {
    std::vector<Spot> v;
    for (auto& p : places_) for (auto& i : p.second.things) if (!taken(s.ram.data(), i.number)) { Spot t; t.map = p.first; t.x = i.x; t.y = i.y; v.push_back(t); }
    if (v.empty()) return {};
    return {{"nearest item", v}};
}

std::vector<Way> Metroid::ways(const Spot& at, const Snapshot& s) const {
    std::vector<Way> v;
    const uint8_t* r = s.ram.data();
    auto it = places_.find(at.map);
    if (it == places_.end()) return v;
    const Place& p = it->second;
    int n[128] = {}; float x[128] = {}, y[128] = {};
    for (size_t i = 0; i < p.block.size(); i++) if (p.block[i] == 9) { int k = p.extra[i] & 127; n[k]++; x[k] += float(int(i) % p.w); y[k] += float(int(i) / p.w); }
    for (int k = 0; k < 128; k++) if (n[k]) {
        int door = w(0x8F, w(0x8F, at.map + 9) + 2 * k), to = w(0x83, door);
        if (!places_.count(to)) continue;                  // a lift stands here; the way on is another block
        Way t;
        t.at.map = at.map; t.at.x = x[k] / n[k] * 16 + 8; t.at.y = y[k] / n[k] * 16 + 8;
        t.to.map = to;
        int cx = b(0x83, door + 4), cy = b(0x83, door + 5);
        if (cx || cy) { t.to.x = cx * 16.f + 8; t.to.y = cy * 16.f + 24; }
        else { t.to.x = b(0x83, door + 6) * 256.f + 128; t.to.y = b(0x83, door + 7) * 256.f + 128; }
        for (auto& l : p.locks) if (std::abs(l.x - t.at.x) < 52 && std::abs(l.y - t.at.y) < 60 && !(r[0xD8B0 + (l.number >> 3)] >> (l.number & 7) & 1)) {
            bool can = l.kind == 1 ? w16(r, 0x9D0) > 0 : l.kind == 2 ? w16(r, 0x9CC) > 0 : l.kind == 3 && (w16(r, 0x9C8) > 0 || w16(r, 0x9CC) > 0);
            t.cost += can ? 4 : l.kind == 0 ? 300 : 3000;
        }
        v.push_back(t);
    }
    return v;
}

Field Metroid::field(const Spot& at, const Snapshot& s) const {
    const uint8_t* r = s.ram.data();
    const float x0 = at.x, y0 = at.y;
    auto it = places_.find(at.map);
    if (it == places_.end() || !it->second.w) return [=](float x, float y) { return int(std::abs(x - x0) + std::abs(y - y0)) / 16; };
    const Place& p = it->second;
    const int wide = p.w, high = p.h;
    const bool live = w16(r, 0x79B) == at.map && w16(r, 0x7A5) == wide && w16(r, 0x7A7) == high;
    const bool bombs = has(r, MORPH) && (has(r, BOMBS) || w16(r, 0x9D0) > 0), power = has(r, MORPH) && w16(r, 0x9D0) > 0, supers = w16(r, 0x9CC) > 0;
    std::vector<int> price(size_t(wide * high));
    for (int i = 0; i < wide * high; i++) {
        int kind = live ? r[0x10002 + i * 2 + 1] >> 4 : p.block[size_t(i)], n = live ? r[0x16402 + i] : p.extra[size_t(i)], c;
        switch (kind) {
            case 0: case 1: case 3: case 4: case 7: case 9: c = 1; break;                   // open, slopes, doors
            case 2: c = 6; break;
            case 0xA: c = 25; break;                                                        // spikes
            case 0xB: c = n >= 0x0E ? (has(r, SPEED) ? 4 : 90) : 4; break;                  // crumbles, or needs speed
            case 0xC: c = n >= 0x08 && n <= 0x09 ? (power ? 4 : 90) : n >= 0x0A && n <= 0x0B ? (supers ? 4 : 90) : 3; break;
            case 0xF: c = bombs ? 4 : 90; break;
            case 5: case 0xD: c = 8; break;                                                 // part of the block beside it
            case 0xE: c = has(r, GRAPPLE) ? 10 : 60; break;
            default: c = 60; break;
        }
        price[size_t(i)] = c;
    }
    if (!has(r, MORPH)) for (int i = wide; i < wide * (high - 1); i++)                       // gaps one block high
        if (price[size_t(i)] < 10 && price[size_t(i - wide)] >= 60 && price[size_t(i + wide)] >= 60) price[size_t(i)] = 90;
    auto cost = std::make_shared<std::vector<int>>(price.size(), INF);
    auto cell = [wide, high](float x, float y) { return std::max(0, std::min(high - 1, int(y) / 16)) * wide + std::max(0, std::min(wide - 1, int(x) / 16)); };
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    int start = cell(x0, y0);
    (*cost)[size_t(start)] = 0;
    q.push({0, start});
    while (!q.empty()) {
        int c = q.top().first, i = q.top().second;
        q.pop();
        if (c > (*cost)[size_t(i)]) continue;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; d++) {
            int x = i % wide + dx[d], y = i / wide + dy[d];
            if (x < 0 || y < 0 || x >= wide || y >= high) continue;
            int j = y * wide + x, k = c + price[size_t(j)];
            if (k < (*cost)[size_t(j)]) { (*cost)[size_t(j)] = k; q.push({k, j}); }
        }
    }
    return [=](float x, float y) { return (*cost)[size_t(cell(x, y))]; };
}

std::vector<Spot> Metroid::chests(const uint8_t* r, int map) const {
    std::vector<Spot> v;
    if (!isRoom(map)) return v;
    Place p;
    lists(map, p);
    for (auto& t : p.things) if (!taken(r, t.number)) { Spot s; s.map = map; s.x = t.x; s.y = t.y; v.push_back(s); }
    return v;
}

uint32_t Metroid::storyHash(const uint8_t* r) const {
    uint32_t h = 2166136261u;
    auto mix = [&](int v) { h = (h ^ uint32_t(v)) * 16777619u; };
    for (int i = 0; i < 0x10; i++) mix(r[0xD820 + i]);
    for (int i = 0; i < 0x20; i++) { mix(r[0xD870 + i]); mix(r[0xD8B0 + i]); }
    for (int i : {0x9A4, 0x9A5, 0x9A8, 0x9A9, 0x9C8, 0x9CC, 0x9D0}) mix(r[i]);
    return h;
}

// ---- cheats ----------------------------------------------------------------------------------

void Metroid::cheats(uint8_t* r) {
    if (w16(r, 0x998) != 8) return;
    auto fill = [&](int now, int most) { r[now] = r[most]; r[now + 1] = r[most + 1]; };
    if (settings.fullGauge) { fill(0x9C6, 0x9C8); fill(0x9CA, 0x9CC); fill(0x9CE, 0x9D0); }
    if (settings.second && w16(r, 0x9C2) > 0) fill(0x9C2, 0x9C4);
}

std::string Metroid::debugExtra(const uint8_t* r) const {
    char t[200];
    std::snprintf(t, sizeof t, "state %02X room %04X area %d light %02X items %04X beams %04X ammo %d %d %d\nflags ", w16(r, 0x998), w16(r, 0x79B), area(r), r[0x51], w16(r, 0x9A4), w16(r, 0x9A8), w16(r, 0x9C8), w16(r, 0x9CC), w16(r, 0x9D0));
    std::string s = t;
    for (int i = 0; i < 0xA0; i++) { std::snprintf(t, sizeof t, "%02X", r[0xD820 + i]); s += t; }
    return s;
}
