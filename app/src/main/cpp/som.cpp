#include "som.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <queue>
#include <set>

namespace som {
#include "som_story.inc"

namespace {
constexpr int INF = 1 << 28;
constexpr int GOLD = 0xCC6A, ITEMS = 0xCC48, FLAGS = 0xCF00, ACTORS = 0xE000, EXP = 0x18D, GAUGE = 0x1ED;
constexpr int MAX9 = 9999999;
int w16(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8; }
int w24(const uint8_t* r, int a) { return r[a] | r[a + 1] << 8 | r[a + 2] << 16; }
void put24(uint8_t* r, int a, int v) { r[a] = uint8_t(v); r[a + 1] = uint8_t(v >> 8); r[a + 2] = uint8_t(v >> 16); }
Flags flagsOf(const uint8_t* r) { Flags f; std::memcpy(f.data(), r + FLAGS, 256); return f; }
bool hasItem(const uint8_t* r, int id) {
    for (int i = 0; i < 12; i++) if (r[ITEMS + i] != 0xFF && (r[ITEMS + i] & 31) == id) return true;
    return false;
}
bool playing(const uint8_t* r) { return (r[ACTORS] & 0x7F) == 1 && w16(r, ACTORS + 0x184) > 0; }
int leader(const uint8_t* r) {
    for (int i = 0; i < 3; i++) if (r[ACTORS + i * 0x200] == 1 && (r[ACTORS + i * 0x200 + 0x2C] & 1)) return i;
    return 0;
}
Pos leaderPos(const uint8_t* r) {
    int a = ACTORS + leader(r) * 0x200;
    Pos p;
    p.map = w16(r, 0xDC) & 0x1FF;
    p.x = w16(r, a + 2) >> 4; p.y = w16(r, a + 4) >> 4;
    p.layer = r[a + 0x0B] >> 7;
    return p;
}
bool has(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }
}  // namespace

Game::~Game() { if (worker_.joinable()) worker_.join(); }

bool Game::init(const uint8_t* rom, size_t size) {
    if (worker_.joinable()) worker_.join();
    reset();
    return rom_.load(rom, size);
}

void Game::reset() {
    expValid_ = false;
    std::lock_guard<std::mutex> l(m_);
    ticket_++;
    key_ = 0;
    resultMap_ = -1;
    result_ = Result();
}

// ---- cheats --------------------------------------------------------------------------------

bool Game::addGold(uint8_t* r, int amount) {
    if (!rom_.valid() || !playing(r)) return false;
    put24(r, GOLD, std::min(MAX9, w24(r, GOLD) + amount));
    return true;
}

bool Game::addExp(uint8_t* r, int amount) {
    if (!rom_.valid() || !playing(r)) return false;
    for (int i = 0; i < 3; i++) {
        int a = ACTORS + i * 0x200;
        if (r[a] == 1) put24(r, a + EXP, std::min(MAX9, w24(r, a + EXP) + amount));
    }
    expValid_ = false;        // do not multiply what we just added
    return true;
}

// ---- story ---------------------------------------------------------------------------------

int Game::beatCount() const { return int(STORY.size()); }
std::string Game::beatTitle(int i) const { return i >= 0 && i < beatCount() ? STORY[i].title : "Story complete"; }
void Game::setBeat(int i) { forced_ = i < 0 ? -1 : std::min(i, beatCount() - 1); if (forced_ >= 0) beatShown_ = forced_; std::lock_guard<std::mutex> l(m_); key_ = 0; }

// A boss is a map object of type $57-$7F that only exists while a flag is in a range.
bool Game::bossBeaten(int map, const Flags& f, bool& known) const {
    bool any = false, alive = false;
    for (auto& e : rom_.entities(map))
        if (e.type >= 0x57 && e.type <= 0x7F && e.hi < 15) { any = true; if (f[e.flag] <= e.hi) alive = true; }
    known = any;
    return any && !alive;
}

int Game::currentBeat(const uint8_t* r) const {
    if (forced_ >= 0) return forced_;
    Flags f = flagsOf(r);
    int n = beatCount(), proven = 0;
    std::vector<char> done(n, 0);
    for (int i = 0; i < n; i++) {
        const Step& s = STORY[i];
        for (auto& d : s.done) if ((f[d.flag] & 15) >= d.atLeast) done[i] = 1;
        if (!done[i] && !s.bosses.empty()) {
            bool all = true;
            for (int m : s.bosses) { bool known = false; if (!bossBeaten(m, f, known) || !known) all = false; }
            if (all) done[i] = 1;
        }
        if (done[i] && s.strong) proven = std::max(proven, s.group);
    }
    for (int i = 0; i < n; i++) if (!done[i] && STORY[i].group >= proven) return i;
    return n;
}

Goal Game::goalFor(int i, const Flags& f) const {
    Goal g;
    if (i < 0 || i >= beatCount()) { g.title = "Story complete"; return g; }
    const Step& s = STORY[i];
    g.title = s.title; g.maps = s.maps; g.flags = s.flags;
    for (int m : s.bosses) { bool k = false; if (!bossBeaten(m, f, k)) g.bosses.push_back(m); }
    return g;
}

std::vector<Goal> Game::sideGoals(const uint8_t* r) const {
    std::vector<Goal> v;
    for (auto& s : SIDES) {
        if ((r[FLAGS + s.need.flag] & 15) < s.need.atLeast) continue;
        if (s.drum && !hasItem(r, 7)) continue;
        if (s.item >= 0 && hasItem(r, s.item)) continue;
        std::vector<int> open = s.flags;
        if (!s.chests.empty()) {
            open.clear();
            for (int c : s.chests) if (!(r[FLAGS + c] & 15)) open.push_back(c);
            if (open.empty()) continue;
        }
        Goal g; g.title = s.title; g.maps = s.maps; g.flags = open;
        v.push_back(g);
    }
    return v;
}

// ---- route finding -------------------------------------------------------------------------

Route Game::find(const Pos& from, const MapGrid& live, const Pos& savedPos, const Goal& goal, const Flags& flags,
                 bool strict, bool air) const {
    struct Node { Pos p; int cost; int back; Pos backPos; Route first; bool start; };
    struct Spot { int x, y, layer, event; };
    Route best;
    best.cost = INF;
    std::vector<Node> nodes;
    std::map<int, std::shared_ptr<MapGrid>> grids;
    std::set<std::tuple<int, int, int, int>> seen;
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    std::map<int, ScriptInfo> scripts;
    const Flags* fp = strict ? &flags : nullptr;
    auto script = [&](int ev) -> const ScriptInfo& {
        auto it = scripts.find(ev);
        return it != scripts.end() ? it->second : scripts[ev] = rom_.script(ev, fp);
    };
    auto grid = [&](int m) {
        auto& g = grids[m];
        if (!g) g = std::make_shared<MapGrid>(rom_.grid(m, flags));
        return g;
    };
    auto exists = [&](const Entity& e) { return flags[e.flag] >= e.lo && flags[e.flag] <= e.hi; };
    auto writes = [&](int ev) {
        if (ev >= 0x800 || ev == 0) return false;
        // Always judged with the real flags: a villager who has nothing new to say is no goal.
        ScriptInfo s = rom_.script(ev, &flags);
        for (int f : goal.flags) if (std::find(s.writes.begin(), s.writes.end(), uint8_t(f)) != s.writes.end()) return true;
        return false;
    };
    auto add = [&](Node n) {
        if (n.p.map < 0 || n.p.map > 510 || nodes.size() > 1500) return;
        if (!n.start && !seen.insert({n.p.map, n.p.x, n.p.y, n.p.layer}).second) return;
        nodes.push_back(n);
        q.push({n.cost, int(nodes.size()) - 1});
    };
    if (air) {
        std::map<int, std::vector<int>> cells;
        for (int c = 0; c < 256; c++) cells[rom_.landing(c)].push_back(c);
        for (auto& kv : cells) {
            Node n{}; n.p = rom_.landingPos(kv.second[0]); n.cost = 0; n.back = -1;
            n.first.flyCells = kv.second;
            add(n);
        }
    } else {
        Node n{}; n.p = from; n.back = savedPos.map; n.backPos = savedPos;
        n.start = true;
        add(n);
    }
    int popped = 0;
    while (!q.empty() && popped < 700) {
        const int c = q.top().first, id = q.top().second; q.pop();
        if (c >= best.cost) break;
        popped++;
        Node n = nodes[id];
        std::shared_ptr<MapGrid> g = n.start ? std::shared_ptr<MapGrid>(&const_cast<MapGrid&>(live), [](MapGrid*) {}) : grid(n.p.map);
        auto words = rom_.triggers(n.p.map);
        auto ents = rom_.entities(n.p.map);
        // Some maps send you straight on when you enter.
        if (!n.start && (rom_.headerByte3(n.p.map) & 4) && !words.empty()) {
            ScriptInfo s = rom_.script(words[0], &flags);
            if (!s.mayStay && s.warps.size() == 1 && s.warps[0] < 0x10000) {
                Pos to = rom_.door(s.warps[0]);
                if (to.map != n.p.map) { Node k = n; k.p = to; k.cost = c + 5; add(k); continue; }
            }
        }
        std::vector<int> cost = flood(*g, n.p.x, n.p.y, n.p.layer);
        auto reach = [&](int x, int y, int l) {
            if (x < 0 || y < 0 || x > 127 || y > 127) return INF;
            int v = cost[l << 14 | y << 7 | x];
            for (int d = 0; d < 4; d++) {
                int xx = x + (d == 0) - (d == 1), yy = y + (d == 2) - (d == 3);
                if (xx >= 0 && yy >= 0 && xx < 128 && yy < 128) v = std::min(v, cost[l << 14 | yy << 7 | xx]);
            }
            return std::min(v, l ? INF : std::min(INF, cost[1 << 14 | y << 7 | x] + 5));
        };
        // Exits: cheapest tile of each trigger number.
        std::map<int, std::pair<int, int>> exits;     // word index -> cost, cell
        for (int l = 0; l < 2; l++) {
            int W = l ? g->w2 : g->w, H = l ? g->h2 : g->h;
            for (int y = 0; y < H && y < 128; y++) for (int x = 0; x < W && x < 128; x++) {
                int i = l << 14 | y << 7 | x, t = g->tiles[l][i & 0x3FFF];
                if (t < g->base || cost[i] >= INF) continue;
                int k = t - g->base + g->entry;
                auto it = exits.find(k);
                if (it == exits.end() || cost[i] < it->second.first) exits[k] = {cost[i], i};
            }
        }
        // Is the goal here?
        auto offer = [&](int extra, bool exact, Spot s) {
            if (c + extra >= best.cost) return;
            Route r = n.first;
            r.found = true; r.cost = c + extra; r.goalMap = n.p.map; r.exact = exact;
            if (n.start) { r.here = true; r.x = s.x; r.y = s.y; r.layer = s.layer; r.event = s.event; }
            best = r;
        };
        for (int m : goal.bosses) if (m == n.p.map) {
            bool any = false;
            for (auto& e : ents) if (e.type >= 0x57 && e.type <= 0x7F && exists(e)) {
                any = true;
                offer(std::min(4000, reach(e.x, e.y, e.layer)), true, {e.x, e.y, e.layer, e.event});
            }
            if (!any) offer(3000, false, {});
        }
        if (has(goal.maps, n.p.map)) {
            bool any = false;
            for (auto& e : ents) if (exists(e) && writes(e.event)) {
                any = true;
                offer(std::min(4000, reach(e.x, e.y, e.layer)), true, {e.x, e.y, e.layer, e.event});
            }
            for (auto& x : exits) if (x.first < int(words.size()) && writes(words[x.first])) {
                any = true;
                offer(x.second.first, true, {x.second.second & 127, x.second.second >> 7 & 127, x.second.second >> 14, -1});
            }
            if (!any) offer(5000 + 20 * int(std::find(goal.maps.begin(), goal.maps.end(), n.p.map) - goal.maps.begin()), false, {});
        }
        // Ways out.
        auto go = [&](int warp, int extra, Route first, int cell) {
            Node k{};
            if (warp >= 0x10000) {                                 // a flight that lands by itself
                uint32_t a = 0xC67C80 + 4 * (warp & 0x7F);
                int cx = rom_.b(a + 2), cy = rom_.b(a + 3);        // target cell, 16 pixels each
                int px = cx * 16, py = cy * 16;
                k.p = rom_.landingPos((py >> 10 & 3) * 64 + (px >> 10 & 3) * 16 + (py >> 8 & 3) * 4 + (px >> 8 & 3));
            } else k.p = rom_.door(warp);
            if (k.p.map == n.p.map && warp >= 0x10000) return;
            k.cost = c + extra + 15;
            k.back = n.p.map;
            k.backPos = n.p; k.backPos.x = cell & 127; k.backPos.y = cell >> 7 & 127; k.backPos.layer = cell >> 14 & 1;
            k.first = n.start ? first : n.first;
            add(k);
        };
        for (auto& x : exits) {
            if (x.first >= int(words.size())) continue;
            Route f; f.trigger = x.first;
            f.x = x.second.second & 127; f.y = x.second.second >> 7 & 127; f.layer = x.second.second >> 14;
            for (int wp : script(words[x.first]).warps) go(wp, x.second.first, f, x.second.second);
        }
        for (auto& e : ents) {
            if (!exists(e) || e.event == 0) continue;
            const ScriptInfo& s = script(e.event);
            if (s.warps.empty()) continue;
            Route f; f.viaObject = true; f.event = e.event; f.x = e.x; f.y = e.y; f.layer = e.layer;
            int rc = std::min(4000, reach(e.x, e.y, e.layer));
            for (int wp : s.warps) go(wp, rc + 25, f, e.layer << 14 | e.y << 7 | e.x);
        }
        // "Back outside" tiles return to wherever you came from.
        if (n.back >= 0 && n.back != n.p.map) {
            int bestCost = INF, cell = 0;
            for (int l = 0; l < 2; l++) {
                int W = l ? g->w2 : g->w, H = l ? g->h2 : g->h;
                for (int y = 0; y < H && y < 128; y++) for (int x = 0; x < W && x < 128; x++) {
                    int i = l << 14 | y << 7 | x;
                    if (g->attr[l][g->tiles[l][i & 0x3FFF]] & 0x1000 && cost[i] < bestCost) { bestCost = cost[i]; cell = i; }
                }
            }
            if (bestCost < INF) {
                Node k{};
                k.p = n.backPos;
                k.p.map = n.back;
                k.cost = c + bestCost + 15; k.back = -1;
                Route f; f.returnTile = true; f.x = cell & 127; f.y = cell >> 7 & 127; f.layer = cell >> 14;
                k.first = n.start ? f : n.first;
                add(k);
            }
        }
    }
    return best;
}

MapGrid Game::liveGrid(const uint8_t* r, int base, int entry) {
    MapGrid g;
    g.w = std::min<int>(r[0x9C], 128); g.h = std::min<int>(r[0x9D], 128);
    if (r[0xB9]) { g.w2 = std::min<int>(r[0xA0], 128); g.h2 = std::min<int>(r[0xA1], 128); }
    g.base = base; g.entry = entry;
    const uint8_t* b7f = r + 0x10000;
    for (int l = 0; l < 2; l++) {
        g.tiles[l].assign(b7f + l * 0x4000, b7f + l * 0x4000 + 0x4000);
        for (int k = 0; k < 256; k++) {
            const uint8_t* a = b7f + (l ? 0xBC00 : 0xB800) + 4 * k;
            g.attr[l][k] = a[0] | a[1] << 8 | a[2] << 16 | uint32_t(a[3]) << 24;
        }
    }
    g.ok = g.w > 0 && g.h > 0;
    return g;
}

void Game::startSearch(const uint8_t* r, const Pos& p) {
    auto s = std::make_shared<Shot>();
    s->from = p;
    s->live = liveGrid(r, r[0x4D] >= 0xBD && r[0x4D] <= 0xC0 ? r[0x4D] : 0xC0 - (r[0xB8] & 3), r[0xB8] >> 2 & 1);
    // Where the last door was taken: the camera saved then was centred on the party.
    s->saved.map = w16(r, 0xCE08) & 0x1FF;
    s->saved.layer = r[0xCE0A] >> 7;
    s->saved.x = ((w16(r, s->saved.layer ? 0xCE04 : 0xCE00) + 0x80) >> 4) & 127;
    s->saved.y = ((w16(r, s->saved.layer ? 0xCE06 : 0xCE02) + 0x70) >> 4) & 127;
    s->flags = flagsOf(r);
    s->story = goalFor(beatShown_, s->flags);
    s->sides = sideGoals(r);
    s->wantStory = settings.story; s->wantSide = settings.side;
    s->flammie = hasItem(r, 7);
    s->hasPin = false;
    for (auto& pin : pins_) if (pin.beat == beatShown_) { s->hasPin = true; s->pin = pin.p; }
    if (worker_.joinable()) worker_.join();
    busy_ = true;
    uint32_t t = ++ticket_;
    worker_ = std::thread([this, s, t] { work(s, t); busy_ = false; });
}

void Game::work(std::shared_ptr<Shot> s, uint32_t ticket) {
    auto best = [&](const Goal& g) {
        Route r = find(s->from, s->live, s->saved, g, s->flags, true, false);
        if (!r.found) r = find(s->from, s->live, s->saved, g, s->flags, false, false);
        if (s->flammie && !r.here && (!r.found || r.cost > 350)) {
            Route a = find(s->from, s->live, s->saved, g, s->flags, true, true);
            if (a.found && (!r.found || a.cost + 250 < r.cost)) return a;
        }
        return r;
    };
    Result res;
    if (s->wantStory) {
        Goal g = s->story;
        if (s->hasPin) { g.maps = {s->pin.map}; g.bosses.clear(); g.flags.clear(); }
        if (!g.maps.empty() || !g.bosses.empty()) res.story = best(g);
        if (s->hasPin && res.story.here) {
            res.story.exact = true; res.story.event = -1;
            res.story.x = s->pin.x; res.story.y = s->pin.y; res.story.layer = s->pin.layer;
        }
    }
    if (s->wantSide) {
        for (auto& g : s->sides) {
            if (ticket != ticket_) return;
            Route r = best(g);
            if (r.found && (!res.side.found || r.cost < res.side.cost)) { res.side = r; res.sideTitle = g.title; }
        }
    }
    std::lock_guard<std::mutex> l(m_);
    if (ticket != ticket_) return;
    result_ = res;
    resultMap_ = s->from.map;
}

// ---- every frame ---------------------------------------------------------------------------

void Game::frame(uint8_t* r) {
    if (!rom_.valid()) return;
    frames_++;
    bool in = playing(r);
    int map = w16(r, 0xDC) & 0x1FF;
    bool lit = (r[0xE6] & 0x8F) == 0x0F;
    if (in && settings.fullGauge)
        for (int i = 0; i < 3; i++) if (r[ACTORS + i * 0x200] == 1) r[ACTORS + i * 0x200 + GAUGE] = 0;

    // Experience multiplier: whatever a fight added is added again (n - 1) times.
    if (!in || map != expMap_ || !lit) expValid_ = false;
    if (in && lit) {
        for (int i = 0; i < 3; i++) {
            int a = ACTORS + i * 0x200 + EXP;
            uint32_t now = w24(r, a);
            if (expValid_ && settings.expMultiplier > 1 && r[ACTORS + i * 0x200] == 1 && now > lastExp_[i] && now - lastExp_[i] <= 0xFFFF) {
                int64_t v = int64_t(now) + int64_t(now - lastExp_[i]) * (settings.expMultiplier - 1);
                now = uint32_t(std::min<int64_t>(v, MAX9));
                put24(r, a, int(now));
            }
            lastExp_[i] = now;
        }
        expValid_ = true;
        expMap_ = map;
    }

    flying_ = in && (r[0xFF] & 0x80) && (r[0xFF] & 1) == 0;
    field_ = in && lit && !flying_ && r[0xD0] == 0 && r[0x7D] != 1 && r[0xFF] == 0 && r[0x9C] != 0;
    camX_ = w16(r, 0xA8); camY_ = w16(r, 0xAA); cam2X_ = w16(r, 0xAC); cam2Y_ = w16(r, 0xAE);
    mapW_ = w16(r, 0xC0); mapH_ = w16(r, 0xC2);
    arrow_ = sideArrow_ = false;
    if (!in) { status_.clear(); return; }

    if (frames_ % 10 == 0 || frames_ < 3) {
        beatShown_ = currentBeat(r);
        flammieOwned_ = hasItem(r, 7);
    }
    Pos me = leaderPos(r);
    if (field_ && frames_ % 20 == 0 && !busy_) {
        uint32_t h = 2166136261u;
        auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
        for (int i = 0; i < 0xF0; i++) if (i != 0x0A && i != 0x0F) mix(r[FLAGS + i]);
        mix(map); mix(beatShown_); mix(settings.story * 2 + settings.side); mix(flammieOwned_); mix(uint32_t(pins_.size()));
        for (auto& p : pins_) { mix(p.beat); mix(p.p.map); mix(p.p.x); mix(p.p.y); }
        mix(frames_ / 1800);                         // look again now and then: the party has moved
        if (h == 0) h = 1;
        std::unique_lock<std::mutex> l(m_);
        bool go = h != key_;
        if (go) key_ = h;
        l.unlock();
        if (go) startSearch(r, me);
    }

    Result res;
    int forMap;
    { std::lock_guard<std::mutex> l(m_); res = result_; forMap = resultMap_; }

    // Place the two routes on the current map.
    auto place = [&](const Route& route, Marker& m) {
        if (!field_ || forMap != map || !route.found || !route.flyCells.empty() || (route.here && !route.exact)) { m.on = false; return; }
        if (m.on && frames_ % 6) {
            // cheap follow-up below
        } else {
            m.on = true; m.layer = route.layer; m.event = route.event;
            m.x = route.x * 16 + 8; m.y = route.y * 16 + 8;
            if (route.trigger >= 0) {
                int base = r[0x4D], entry = r[0xB8] >> 2 & 1, bd = INF;
                if (base < 0xBD || base > 0xC0) base = 0xC0 - (r[0xB8] & 3);
                int want = route.trigger - entry + base;
                const uint8_t* t = r + 0x10000 + route.layer * 0x4000;
                int W = std::min<int>(route.layer ? r[0xA0] : r[0x9C], 128), H = std::min<int>(route.layer ? r[0xA1] : r[0x9D], 128);
                for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (t[y << 7 | x] == want) {
                    // Stay close to the tile the route picked, so a door elsewhere on the map is not taken for it.
                    int d = (std::abs(x - me.x) + std::abs(y - me.y)) + 2 * (std::abs(x - route.x) + std::abs(y - route.y));
                    if (d < bd) { bd = d; m.x = x * 16 + 8; m.y = y * 16 + 8; }
                }
            }
        }
        if (route.event > 0) for (int s = 3; s < 12; s++) {      // people walk about: follow them
            int a = ACTORS + s * 0x200;
            if (r[a] == 1 && (w16(r, a + 0x3E) & 0xFFF) == route.event) { m.x = w16(r, a + 2); m.y = w16(r, a + 4); m.layer = r[a + 0x0B] >> 7; }
        }
    };
    Marker st = story_;
    place(settings.story ? res.story : Route(), st);
    story_ = st;
    sides_.clear();
    if (settings.side && field_) {
        Marker s; place(res.side, s);
        if (s.on) sides_.push_back(s);
        for (auto& e : rom_.entities(map)) {                     // unopened chests on this map
            bool chest = (e.flag >= 0xD0 && e.flag <= 0xE7);
            if (!chest || r[FLAGS + e.flag] < e.lo || r[FLAGS + e.flag] > e.hi || e.hi == 15) continue;
            sides_.push_back({true, e.x * 16 + 8, e.y * 16 + 8, e.layer, e.event, true});
        }
    }

    // In the air: point towards the nearest place to land.
    auto aim = [&](const Route& route, float& ax, float& ay) {
        if (!flying_ || route.flyCells.empty()) return false;
        int fx = w16(r, 0xFA) & 0xFFF, fy = w16(r, 0xFC) & 0xFFF;
        float bd = 1e9f, bx = 0, by = 0;
        for (int c : route.flyCells) {
            int cx = ((c >> 4 & 3) * 4 + (c & 3)) * 256 + 128, cy = ((c >> 6 & 3) * 4 + (c >> 2 & 3)) * 256 + 128;
            float dx = float(((cx - fx + 2048) & 0xFFF) - 2048), dy = float(((cy - fy + 2048) & 0xFFF) - 2048);
            float d = dx * dx + dy * dy;
            if (d < bd) { bd = d; bx = dx; by = dy; }
        }
        float h = float(w16(r, 0xF6) & 0x3FF) * 6.2831853f / 1024.f;
        float fwd = -bx * std::sin(h) - by * std::cos(h), right = bx * std::cos(h) - by * std::sin(h);
        float n = std::max(1.f, std::sqrt(fwd * fwd + right * right));
        ax = right / n; ay = -fwd / n;
        if (bd < 128.f * 128.f) ax = ay = 0;                     // above it
        return true;
    };
    arrow_ = settings.story && aim(res.story, arrowX_, arrowY_);
    sideArrow_ = settings.side && aim(res.side, sideArrowX_, sideArrowY_);

    if (frames_ % 15 == 0) {
        std::string t;
        if (settings.story) {
            t = beatTitle(beatShown_);
            const Route& s = res.story;
            if (beatShown_ < beatCount() && forMap == map && field_) {
                if (!s.found) t += " (no route known from here)";
                else if (!s.flyCells.empty()) t += " (call Flammie)";
                else if (s.here && !s.exact) t += " (somewhere on this map)";
            } else if (arrow_ && arrowX_ == 0 && arrowY_ == 0) t += " (land here)";
        }
        if (settings.side && res.side.found) t += (t.empty() ? "Side: " : "\nSide: ") + res.sideTitle;
        std::lock_guard<std::mutex> l(m_);
        status_ = t;
    }
}

std::string Game::status() { std::lock_guard<std::mutex> l(m_); return status_; }

bool Game::pinHere(const uint8_t* r) {
    if (!rom_.valid() || !playing(r)) return false;
    clearPin();
    pins_.push_back({beatShown_, leaderPos(r)});
    return true;
}
void Game::clearPin() {
    pins_.erase(std::remove_if(pins_.begin(), pins_.end(), [&](const Pin& p) { return p.beat == beatShown_; }), pins_.end());
}
std::string Game::pins() {
    std::string s; char b[80];
    for (auto& p : pins_) { std::snprintf(b, sizeof b, "%d %d %d %d %d\n", p.beat, p.p.map, p.p.x, p.p.y, p.p.layer); s += b; }
    return s;
}
void Game::loadPins(const std::string& t) {
    pins_.clear();
    const char* c = t.c_str(); int n = 0; Pin p;
    while (std::sscanf(c, "%d %d %d %d %d%n", &p.beat, &p.p.map, &p.p.x, &p.p.y, &p.p.layer, &n) == 5) { pins_.push_back(p); c += n; }
}

std::string Game::debugInfo(const uint8_t* r) {
    if (!rom_.valid()) return "Markers and cheats need the USA version of Secret of Mana.";
    Result res; int fm; { std::lock_guard<std::mutex> l(m_); res = result_; fm = resultMap_; }
    Pos p = leaderPos(r);
    char b[400];
    int a = ACTORS + leader(r) * 0x200;
    std::snprintf(b, sizeof b, "step %d map %d tile %d,%d,%d cam %d,%d screen %d,%d size %dx%d\nroute map %d found %d here %d exact %d cost %d exit %d event %X back %d to %d fly %d\nflags ",
        beatShown_, p.map, p.x, p.y, p.layer, camX_, camY_, w16(r, a + 0x20), w16(r, a + 0x22), r[0x9C], r[0x9D],
        fm, res.story.found, res.story.here, res.story.exact, res.story.found ? res.story.cost : -1, res.story.trigger,
        res.story.event < 0 ? 0 : res.story.event, res.story.returnTile, res.story.goalMap, int(res.story.flyCells.size()));
    std::string s = b;
    for (int i = 0; i < 0x60; i++) { std::snprintf(b, sizeof b, "%X", r[FLAGS + i] & 15); s += b; if (i % 16 == 15) s += ' '; }
    s += "| ";
    for (int i = 0x90; i < 0xE8; i++) { std::snprintf(b, sizeof b, "%X", r[FLAGS + i] & 15); s += b; if (i % 16 == 15) s += ' '; }
    return s;
}

// ---- drawing -------------------------------------------------------------------------------

namespace {
void blend(uint16_t& px, uint32_t rgb, float a) {
    if (a <= 0) return;
    if (a > 1) a = 1;
    float r = float(px >> 11) / 31 * 255, g = float(px >> 5 & 63) / 63 * 255, b = float(px & 31) / 31 * 255;
    r += (float(rgb >> 16 & 255) - r) * a; g += (float(rgb >> 8 & 255) - g) * a; b += (float(rgb & 255) - b) * a;
    px = uint16_t(int(r * 31 / 255 + .5f) << 11 | int(g * 63 / 255 + .5f) << 5 | int(b * 31 / 255 + .5f));
}
constexpr uint32_t YELLOW = 0xFFDC28, BLUE = 0x3C9CFF;
}

// sx, sy are in a 256 x 224 picture; hi-res frames are scaled.
void Game::drawMark(uint16_t* fb, int w, int h, int pitch, float sx, float sy, uint32_t rgb, float scale) const {
    float kx = w / 256.f, ky = h > 300 ? 2.f : 1.f;
    const float L = 14, R = 242, T = 14, B = 186;                 // keep clear of the edge and the HUD
    // Off screen: slide the mark along the line from the middle of the picture to the edge.
    bool off = sx < L || sx > R || sy < T || sy > B;
    float cx = sx, cy = sy;
    if (off) {
        float dx = sx - 128, dy = sy - 100, t = 1;
        if (dx > 0) t = std::min(t, (R - 128) / dx); else if (dx < 0) t = std::min(t, (L - 128) / dx);
        if (dy > 0) t = std::min(t, (B - 100) / dy); else if (dy < 0) t = std::min(t, (T - 100) / dy);
        cx = 128 + dx * t; cy = 100 + dy * t;
    }
    float pulse = 0.5f + 0.5f * std::sin(frames_ * 0.10f);
    float rx = (off ? 6.f : 10.f + 1.5f * pulse) * scale, ry = off ? rx : rx * 0.72f;
    float ax = sx - cx, ay = sy - cy, al = std::max(0.001f, std::sqrt(ax * ax + ay * ay));
    ax /= al; ay /= al;
    int ext = 16;
    for (int py = int((cy - ext) * ky); py <= int((cy + ext) * ky); py++) {
        if (py < 0 || py >= h) continue;
        for (int px = int((cx - ext) * kx); px <= int((cx + ext) * kx); px++) {
            if (px < 0 || px >= w) continue;
            float x = (px + .5f) / kx - cx, y = (py + .5f) / ky - cy;
            float e = std::sqrt(x * x / (rx * rx) + y * y / (ry * ry));
            float d = std::fabs(e - 1.f) * std::min(rx, ry);       // distance to the ring, about
            uint16_t& p = fb[py * pitch + px];
            blend(p, 0x101010, (2.6f - d) * 0.75f);
            if (e < 1) blend(p, rgb, 0.16f + 0.10f * pulse);
            blend(p, rgb, 1.7f - d);
            if (off) {                                             // pointer outside the ring
                float u = x * ax + y * ay, v = std::fabs(-x * ay + y * ax), tip = rx + 7;
                float in = std::min(u - rx - 1.5f, (tip - u) * 0.85f - v);
                blend(p, 0x101010, (in + 1.4f) * 0.75f);
                blend(p, rgb, in + 0.5f);
            }
        }
    }
}

void Game::draw(uint16_t* fb, int w, int h, int pitch) {
    if (!rom_.valid() || !fb || w < 256 || h < 200) return;
    auto mark = [&](const Marker& m, uint32_t rgb, float scale) {
        int cx = m.layer ? cam2X_ : camX_, cy = m.layer ? cam2Y_ : camY_;
        // The camera wraps around the map; near the left or top edge it reads as a large number.
        if (mapW_ > 0 && cx > mapW_ - 128) cx -= mapW_;
        if (mapH_ > 0 && cy > mapH_ - 112) cy -= mapH_;
        drawMark(fb, w, h, pitch, float(m.x - cx), float(m.y - cy), rgb, scale);
    };
    if (field_) {
        for (size_t i = 0; i < sides_.size(); i++) {
            const Marker& m = sides_[i];
            int dx = m.x - (m.layer ? cam2X_ : camX_), dy = m.y - (m.layer ? cam2Y_ : camY_);
            if (m.chest && (dx < 14 || dx > 242 || dy < 14 || dy > 186)) continue;   // chests: only when in view
            mark(m, BLUE, 0.9f);
        }
        if (story_.on) mark(story_, YELLOW, 1.f);
    }
    auto fly = [&](float ax, float ay, uint32_t rgb, float y) {
        if (ax == 0 && ay == 0) drawMark(fb, w, h, pitch, 128, y, rgb, 1.f);
        else drawMark(fb, w, h, pitch, 128 + ax * 4000, y + ay * 4000, rgb, 1.f);
    };
    if (sideArrow_) fly(sideArrowX_, sideArrowY_, BLUE, 100);
    if (arrow_) fly(arrowX_, arrowY_, YELLOW, 100);
}

}  // namespace som
