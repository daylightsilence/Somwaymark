// Reads maps, exits, scripts and landing spots out of the player's own ROM.
// Formats follow the public disassembly notes (verdite-project, cidwel); no game data is included.
#include "som.h"
#include <algorithm>
#include <bitset>
#include <cstring>
#include <queue>

namespace som {

bool Rom::load(const uint8_t* data, size_t size) {
    valid_ = false;
    if (size < 0x200000) return false;
    d_.assign(data, data + size);
    if (std::memcmp(d_.data() + 0xFFC0, "Secret of MANA", 14) != 0) return false;
    if (d_[0xFFD9] != 1) return false;                       // USA only
    // The three map tables must look like the ones we know how to read.
    for (uint32_t t : {0xC84000u, 0xC85000u, 0xC87000u}) {
        int first = w(t);
        if (first < 0x4000) return false;
    }
    return valid_ = true;
}

int Rom::headerByte3(int map) const { return b(0xC80000 + w(0xC87000 + 2 * map) + 3); }

std::vector<int> Rom::triggers(int map) const {
    std::vector<int> v;
    int p = w(0xC84000 + 2 * map), n = 0;
    // A map with an empty list reads on into the next map's words, as the game does.
    for (int k = map + 1; k < 512; k++) {
        int q = w(0xC84000 + 2 * k);
        if (q == p) continue;
        n = q > p ? (q - p) / 2 : 0;
        break;
    }
    n = std::min(n, 70);
    for (int i = 0; i < n; i++) v.push_back(w(0xC80000 + p + 2 * i) & 0xFFF);
    return v;
}

std::vector<Entity> Rom::entities(int map) const {
    std::vector<Entity> v;
    if (map < 0 || map > 510) return v;
    int p = w(0xC87000 + 2 * map), q = w(0xC87000 + 2 * map + 2);
    int n = (q - p - 8) / 8;
    if (q <= p || n < 1 || n > 48) return v;
    for (int i = 0; i < n; i++) {
        uint32_t a = 0xC80000 + p + 8 + 8 * i;
        Entity e;
        e.flag = b(a); e.lo = b(a + 1) >> 4; e.hi = b(a + 1) & 15;
        e.x = b(a + 2) & 0x7F; e.y = b(a + 3) & 0x7F;
        e.layer = b(a + 4) >> 3 & 1;
        e.type = b(a + 5); e.event = w(a + 6) & 0xFFF;
        v.push_back(e);
    }
    return v;
}

Pos Rom::door(int id) const {
    uint32_t a = 0xC83000 + 4 * (id & 0x3FF);
    Pos p;
    p.map = b(a) | (b(a + 1) & 1) << 8;
    p.x = b(a + 1) >> 1; p.y = b(a + 2) >> 1; p.layer = b(a + 2) & 1;
    return p;
}

int Rom::landing(int cell) const { return w(0xC67780 + 3 * (cell & 255)) & 0x1FF; }

Pos Rom::landingPos(int cell) const {
    uint32_t a = 0xC67780 + 3 * (cell & 255);
    Pos p;
    p.map = landing(cell);
    p.x = b(a + 1) >> 1; p.y = b(a + 2) >> 1; p.layer = b(a + 2) & 1;
    return p;
}

// ---- event scripts -------------------------------------------------------------------------

namespace {
struct Walker {
    const Rom& r;
    ScriptInfo& out;
    ScriptPaths* all = nullptr;                    // set: also follow what the flags do not allow yet
    int budget = 4000;
    std::vector<Need> needs;                       // of the path that is being followed
    std::bitset<256> own;                          // flags this path has set itself

    uint32_t start(int ev) const {
        ev &= 0x7FF;
        return ev < 0x400 ? 0xC90000 + r.w(0xC90000 + 2 * ev) : 0xCA0000 + r.w(0xCA0000 + 2 * (ev - 0x400));
    }
    void finish(int warp) {
        if (all && warp >= 0 && all->warps.size() < 64) all->warps.push_back({warp, needs});
        if (warp < 0) out.mayStay = true;
        else if (std::find(out.warps.begin(), out.warps.end(), warp) == out.warps.end()) out.warps.push_back(warp);
    }
    void wrote(int f, int from, int to) {
        own.set(size_t(f));
        if (all && from != to && all->changes.size() < 256) all->changes.push_back({f, from, to, needs});
        if (to > from && std::find(out.raises.begin(), out.raises.end(), f) == out.raises.end()) out.raises.push_back(uint8_t(f));
        if (std::find(out.writes.begin(), out.writes.end(), f) == out.writes.end()) out.writes.push_back(uint8_t(f));
    }
    void walk(uint32_t p, uint32_t ret, int warp, const Flags* known, int depth) {
        Flags f{};
        if (known) f = *known;
        const Flags* fp = known ? &f : nullptr;
        while (budget-- > 0) {
            int op = r.b(p), a = r.b(p + 1), c = r.b(p + 2);
            if (op >= 0x50) {
                int options = 0;
                bool choose = false;
                while (budget-- > 0) {
                    int t = r.b(p);
                    if (t < 0x50) break;
                    if (t == 0x7D) return finish(warp);          // staff roll
                    p++;
                    if (t == 0x58) options = 0;
                    if (t == 0x5A) options++;
                    if ((t >= 0x54 && t <= 0x57) || t == 0x59 || t == 0x5A || t == 0x5C) p++;
                    if (t == 0x5B) { choose = true; break; }
                }
                if (choose) {
                    if (depth > 24) return;
                    for (int i = 0; i <= options; i++) {
                        if (i == 0 && r.b(p) == 0 && r.b(p + 1) == 0) continue;
                        const auto keep = own;
                        walk(p + 2 * i, ret, warp, fp, depth + 1);
                        own = keep;
                    }
                    return;
                }
                continue;
            }
            int skip = 0;     // length of a conditional
            int known2 = -1;  // 1 true, 0 false
            switch (op) {
                case 0x00: return finish(warp);
                case 0x02: if (!ret) return finish(warp); p = ret; ret = 0; continue;
                case 0x0D: return finish(warp);
                case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
                    p = start((op & 7) << 8 | a); continue;
                case 0x18: case 0x19: case 0x1A: case 0x1B: warp = (op & 3) << 8 | a; p += 2; continue;
                case 0x1C: return finish(warp);
                case 0x1D: warp = 0x10000 | (a & 0x3F); p += 2; continue;
                case 0x1F: if (a == 3 || a == 4 || a == 7) return finish(warp); p += 2; continue;
                case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
                    ret = p + 2; p = start((op & 7) << 8 | a); continue;
                case 0x29: wrote(a, f[a] & 15, std::min(15, (f[a] & 15) + 1)); f[a] = uint8_t((f[a] & 0xF0) | std::min(15, (f[a] & 15) + 1)); p += 2; continue;
                case 0x2A: wrote(a, f[a] & 15, std::max(0, (f[a] & 15) - 1)); f[a] = uint8_t((f[a] & 0xF0) | std::max(0, (f[a] & 15) - 1)); p += 2; continue;
                case 0x30: wrote(a, f[a] & 15, c & 15); f[a] = uint8_t((f[a] & 0xF0) | (c & 15)); p += 3; continue;
                case 0x2D: p += (a == 5 || a == 6 || (a >= 0x80 && a <= 0x8F)) ? 4 : 2; continue;
                case 0x1E: case 0x28: case 0x2B: case 0x2C: case 0x2E: case 0x2F: p += 2; continue;
                case 0x31: case 0x32: case 0x33: case 0x34: case 0x36: case 0x37: case 0x43: p += 3; continue;
                case 0x39: case 0x3A: case 0x48: p += 4; continue;
                case 0x40: case 0x41: p += 5; continue;
                case 0x3D: case 0x3E: case 0x3F: case 0x44: case 0x45: case 0x46: case 0x47: case 0x4F: return;
                case 0x38: case 0x3B: case 0x3C: skip = 2; break;
                case 0x42:
                    skip = 3;
                    if (fp) known2 = f[a] >= (c >> 4) && f[a] <= (c & 15);
                    break;
                case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: skip = 4; break;
                default: p++; continue;
            }
            p += skip;
            // The answer to a question and "not enough gold" are no conditions one could fulfil elsewhere.
            if (all && op == 0x42 && (a == 0x0A || a == 0x0F) && !own[size_t(a)]) known2 = -1;
            if (all && known2 >= 0 && !own[size_t(a)] && needs.size() < 3 && depth < 16) {
                const Need need{a, c >> 4, c & 15, known2 == 1};
                int v = need.outside ? (need.hi < 15 ? need.hi + 1 : need.lo - 1) : f[a] < need.lo ? need.lo : need.hi;
                if (v >= 0 && need.met(v)) {
                    Flags g = f;
                    g[a] = uint8_t((f[a] & 0xF0) | v);
                    const auto keep = own;
                    needs.push_back(need);
                    walk(known2 ? p + 2 : p, ret, warp, &g, depth + 1);
                    needs.pop_back();
                    own = keep;
                }
            }
            if (known2 == 1) continue;
            if (known2 == 0) { p += 2; continue; }
            if (depth > 24) return;
            const auto keep = own;
            walk(p + 2, ret, warp, fp, depth + 1);   // test false
            own = keep;
        }
    }
};
}  // namespace

ScriptInfo Rom::script(int event, const Flags* flags) const {
    ScriptInfo s;
    event &= 0xFFF;
    if (event >= 0x800) {
        if (event < 0xC00) s.warps.push_back(event & 0x3FF);
        else if (event >= 0xD00 && event < 0xD80) s.warps.push_back(0x10000 | (event & 0x7F));
        else s.mayStay = true;
        return s;
    }
    Walker w{*this, s, nullptr, 4000, {}, {}};
    w.walk(w.start(event), 0, -1, flags, 0);
    return s;
}

ScriptPaths Rom::paths(int event, const Flags& flags) const {
    ScriptPaths all;
    if (event <= 0 || event >= 0x800) return all;
    ScriptInfo s;
    Walker w{*this, s, &all, 12000, {}, {}};
    w.walk(w.start(event), 0, -1, &flags, 0);
    return all;
}

// ---- tile layers ---------------------------------------------------------------------------

namespace {
struct Stream {
    const Rom& r; uint32_t p; uint8_t* mem;
    struct Sub { int dims; uint32_t at; };
    // Decodes w x h cells at base; stamps are noted in `pending` (null while drawing a stamp).
    void body(int base, int w, int h, std::vector<std::pair<int, int>>* pending) {
        int row = 0, col = 0;
        auto at = [&](int rr, int cc) -> uint8_t& { return mem[(base + rr * 128 + cc) & 0xFFFF]; };
        auto adv = [&] { if (++col >= w) { col = 0; row++; } };
        auto put = [&](int v) { at(row, col) = uint8_t(v); adv(); };
        auto back = [&](int k) -> int {
            int rr = row, cc = col - k;
            while (cc < 0) { cc += w; rr--; }
            return at(rr, cc);
        };
        while (row < h) {
            int a = r.b(p++);
            if (a < 0xC0) put(a);
            else if (a < 0xE0) {
                int v = back(((a >> 3) & 3) + 1);
                for (int i = (a & 7) + 1; i-- && row < h;) put(v);
            } else if (a < 0xE8) {
                int up = 1, n = (a & 7) + 1;
                if (a == 0xE0) { int b = r.b(p++); up = b & 0x80 ? 2 : 1; n = (b & 0x7F) + 1; }
                while (n-- && row < h) put(at(row - up, col));
            } else if (a < 0xF0) {
                int b = r.b(p++), k = ((a & 7) * 2 + (b >> 7)) + 1, n = (b & 0x7F) + 1;
                while (n-- && row < h) put(back(k));
            } else if (a < 0xF8) {
                int n = (a & 7) + 1, step = 1;
                if (a == 0xF0) { int b = r.b(p++); n = (b & 0x7F) + 1; step = b & 0x80 ? -1 : 1; }
                int v = back(1);
                while (n-- && row < h) { v = (v + step) & 0xFF; put(v); }
            } else {
                if (pending) pending->push_back({a & 7, base + row * 128 + col});
                adv();
            }
        }
    }
};
}  // namespace

void Rom::piece(int id, uint8_t* mem, int dest, int& w, int& h) const {
    int t0 = this->w(0xCD0000), t1 = this->w(0xCD0002), t2 = this->w(0xCD0004);
    uint32_t bank = id < t0 ? 0xCD0000 : id < t1 ? 0xCE0000 : id < t2 ? 0xCF0000 : 0xCC0000;
    uint32_t p = bank + this->w(0xCD0004 + 2 * id);
    int d0 = b(p), d1 = b(p + 1);
    w = (d0 >> 1) + 1; h = (d1 >> 1) + 1;
    Stream s{*this, p + 2, mem};
    std::vector<Stream::Sub> subs;
    if ((d0 | d1) & 1) {
        for (int guard = 0; guard < 0x4000;) {
            int dims = b(s.p++);
            subs.push_back({dims, s.p});
            int v;
            do { v = b(s.p++); guard++; } while (v < 0xF8 && guard < 0x4000);
            if (v == 0xFF || subs.size() >= 8) break;
        }
    }
    std::vector<std::pair<int, int>> pending;
    s.body(dest, w, h, &pending);
    for (auto& q : pending) {
        if (q.first >= int(subs.size())) continue;
        Stream t{*this, subs[q.first].at, mem};
        t.body(q.second, (subs[q.first].dims & 15) + 1, (subs[q.first].dims >> 4) + 1, nullptr);
    }
}

MapGrid Rom::grid(int map, const Flags& flags) const {
    MapGrid g;
    if (map < 0 || map > 510) return g;
    uint32_t hdr = 0xC80000 + w(0xC87000 + 2 * map);
    uint32_t p = w(0xC85000 + 2 * map), end = w(0xC85000 + 2 * map + 2);
    if (end <= p || end - p > 0x800) return g;
    std::vector<uint8_t> mem(0x10000, 0);
    int origin[2] = {0, 0x4000}, layer = 0;
    while (p < end) {
        int m = b(0xC80000 + p);
        if (m >= 0xFE) {
            p++;
            layer = m == 0xFF;
            origin[layer] = (layer ? 0x4000 : 0) + (b(0xC80000 + p + 4) >> 1 << 7) + (b(0xC80000 + p + 3) >> 1);
        }
        uint32_t a = 0xC80000 + p;
        int v = flags[b(a)], rng = b(a + 1), b2 = b(a + 2), b3 = b(a + 3), b4 = b(a + 4);
        if ((rng >> 4) <= v && v <= (rng & 15)) {
            int pw = 0, ph = 0;
            piece(b2 | (b3 & 1) << 8 | (b4 & 1) << 9, mem.data(), (b4 >> 1 << 7) + (b3 >> 1) + (layer ? 0x4000 : 0), pw, ph);
            if (!layer && !g.w) { g.w = pw; g.h = ph; }
            if (layer && !g.w2) { g.w2 = pw; g.h2 = ph; }
        }
        p += 5;
    }
    if (!g.w) return g;
    int h2 = b(hdr + 2), h3 = b(hdr + 3);
    g.base = 0xC0 - (h3 & 3);
    g.entry = h3 >> 2 & 1;
    for (int l = 0; l < 2; l++) {
        bool alt = h2 & (l ? 0x80 : 0x40);
        uint32_t idx = 0xCB0400 + 0x180 * (h2 & 0x3F) + (alt ? 0xC0 : 0);
        for (int k = 0; k < 192; k++) {
            uint32_t e = 0xCB0000 + 4 * b(idx + k);
            g.attr[l][k] = b(e) | b(e + 1) << 8 | b(e + 2) << 16 | uint32_t(b(e + 3)) << 24;
        }
        g.tiles[l].assign(0x4000, 0);
        int W = l ? g.w2 : g.w, H = l ? g.h2 : g.h, n = 0;
        for (int y = 0; y < H && y < 128; y++)
            for (int x = 0; x < W && x < 128; x++) {
                int t = mem[(origin[l] + y * 128 + x) & 0xFFFF];
                if (t < 0xC0 && g.attr[l][t] & 0x8000) {      // exit tile: gets a number of its own
                    int id = 0xC0 | (n++ & 63);
                    g.attr[l][id] = g.attr[l][t];
                    t = id;
                }
                g.tiles[l][y * 128 + x] = uint8_t(t);
            }
    }
    g.ok = true;
    return g;
}

std::vector<int> flood(const MapGrid& g, int x0, int y0, int layer0) {
    constexpr int INF = 1 << 28;
    std::vector<int> cost(0x8000, INF);
    if (!g.ok) return cost;
    if (layer0 && !g.w2) layer0 = 0;
    auto inside = [&](int l, int x, int y) { return x >= 0 && y >= 0 && x < (l ? g.w2 : g.w) && y < (l ? g.h2 : g.h); };
    if (!inside(layer0, x0, y0)) {
        x0 = std::max(0, std::min(x0, g.w - 1)); y0 = std::max(0, std::min(y0, g.h - 1));
        if (!inside(layer0, x0, y0)) layer0 = 0;
    }
    auto prop = [&](int i) { return g.attr[i >> 14][g.tiles[i >> 14][i & 0x3FFF]]; };
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    int s = layer0 << 14 | y0 << 7 | x0;
    cost[s] = 0;
    q.push({0, s});
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    while (!q.empty()) {
        auto [c, i] = q.top(); q.pop();
        if (c > cost[i]) continue;
        int l = i >> 14, x = i & 127, y = i >> 7 & 127;
        uint32_t here = prop(i);
        bool trig = g.tiles[l][i & 0x3FFF] >= g.base;
        int leave = trig && i != s ? 30 : 0;                    // walking over an exit normally takes it
        for (int d = 0; d < 4; d++) {
            int nx = x + dx[d], ny = y + dy[d];
            if (!inside(l, nx, ny)) continue;
            int j = l << 14 | ny << 7 | nx;
            uint32_t to = prop(j);
            int step = 1 + leave, a = here & 7, b = to & 7;
            if (b == 3) step += 60;
            else if ((a == 1 && b == 2) || (a == 2 && b == 1)) step += 60;
            if (c + step < cost[j]) { cost[j] = c + step; q.push({cost[j], j}); }
        }
        if (here & 8) {                                          // tile that switches between the two floors
            int o = 1 - l, j = o << 14 | (i & 0x3FFF);
            if (inside(o, x, y) && c + 1 < cost[j]) { cost[j] = c + 1; q.push({cost[j], j}); }
        }
    }
    return cost;
}

}  // namespace som
