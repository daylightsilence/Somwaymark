#include "route.h"
#include "stage.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <queue>
#include <set>
#include <sys/resource.h>
#include "mark.h"

RouteGame::~RouteGame() { if (worker_.joinable()) worker_.join(); }
void RouteGame::stop() { ticket_++; if (worker_.joinable()) worker_.join(); busy_ = false; }

void RouteGame::reset() {
    std::lock_guard<std::mutex> l(m_);
    ticket_++;
    key_ = 0;
    result_ = Result();
}

int RouteGame::pickStep(const uint8_t* r) const { return forced_ >= 0 ? forced_ : storyStep(r); }
void RouteGame::setBeat(int i) {
    forced_ = i < 0 ? -1 : std::min(i, beatCount() - 1);
    if (forced_ >= 0) step_ = forced_;
    std::lock_guard<std::mutex> l(m_);
    key_ = 0;
}

Found RouteGame::search(const Snapshot& s, const Spot& from, const std::vector<Spot>& goals) const {
    struct Node { Spot at; int cost; Spot first; std::string hint; bool start; Spot out; };
    Found best;
    best.cost = 1 << 28;
    std::vector<Node> nodes;
    std::set<std::tuple<int, int, int>> seen;
    using Q = std::pair<int, int>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
    nodes.push_back({from, 0, Spot(), "", true, Spot()});
    const int home = region(from.map);
    q.push({0, 0});
    int popped = 0;
    while (!q.empty() && popped < 900) {
        int c = q.top().first, id = q.top().second;
        q.pop();
        if (c >= best.cost) break;
        popped++;
        Node n = nodes[id];
        Field walk = field(n.at, s);
        for (auto& g : goals) if (g.map == n.at.map) {
            int k = c + (g.known ? std::min(3000, walk(g.x, g.y)) : 1500) + g.extra;
            if (k >= best.cost) continue;
            best.found = true; best.cost = k; best.goalMap = g.map; best.exact = g.known;
            best.here = n.start; best.mark = n.start ? g : n.first; best.hint = n.hint;
            best.goal = g; best.out = n.out;
        }
        for (auto& w : ways(n.at, s)) {
            if (w.to.map < 0) continue;
            int k = c + w.cost + 6 + (w.at.known ? std::min(3000, walk(w.at.x, w.at.y)) : 60);
            if (k >= best.cost || nodes.size() > 6000) continue;
            if (!seen.insert({w.to.map, int(w.to.x) / 32, int(w.to.y) / 32}).second) {
                // reached before; only worth another look when it is cheaper, which the queue settles
                bool cheaper = true;
                for (auto& o : nodes) if (o.at.map == w.to.map && int(o.at.x) / 32 == int(w.to.x) / 32 && int(o.at.y) / 32 == int(w.to.y) / 32 && o.cost <= k) { cheaper = false; break; }
                if (!cheaper) continue;
            }
            Node m{w.to, k, n.start ? w.at : n.first, n.start ? w.hint : n.hint, false, n.out};
            if (m.out.map < 0 && region(w.to.map) != home) m.out = w.at;
            nodes.push_back(m);
            q.push({k, int(nodes.size()) - 1});
        }
    }
    return best;
}

void RouteGame::frame(uint8_t* r) {
    frames_++;
    cheats(r);
    view_ = view(r);
    storyOn_ = sideOn_ = false;
    chests_.clear();
    if (view_.map < 0) { std::lock_guard<std::mutex> l(m_); status_.clear(); return; }
    if (frames_ % 10 == 0) step_ = pickStep(r);

    if (view_.show && frames_ % 20 == 0 && !busy_) {
        uint32_t h = storyHash(r);
        auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
        mix(uint32_t(view_.map)); mix(uint32_t(step_)); mix(settings.story * 2u + settings.side);
        for (auto& p : pins_) { mix(uint32_t(p.step)); mix(uint32_t(p.at.map)); mix(uint32_t(p.at.x)); mix(uint32_t(p.at.y)); }
        mix(frames_ / 900);
        if (!h) h = 1;
        bool go;
        { std::lock_guard<std::mutex> l(m_); go = h != key_;
          // Small changes can wait a moment, so that the searches never run without a pause.
          if (go && view_.map == askedMap_ && step_ == askedStep_ && key_ && frames_ - asked_ < 240) go = false;
          if (go) { key_ = h; asked_ = frames_; askedMap_ = view_.map; askedStep_ = step_; } }
        if (go) {
            auto s = std::make_shared<Snapshot>();
            s->ram.assign(r, r + 0x20000);
            s->number = frames_;
            Spot at; at.map = view_.map; at.x = view_.x; at.y = view_.y;
            bool story = settings.story, side = settings.side, pinned = false;
            Spot pin;
            for (auto& p : pins_) if (p.step == step_) { pinned = true; pin = p.at; }
            int step = step_;
            if (worker_.joinable()) worker_.join();
            busy_ = true;
            uint32_t t = ++ticket_;
            worker_ = std::thread([=] {
                setpriority(PRIO_PROCESS, 0, 10);              // this thread only: the game comes first
                begin();
                Result res;
                res.map = at.map;
                if (story) res.story = search(*s, at, pinned ? std::vector<Spot>{pin} : goals(step, *s));
                if (side) for (auto& g : sideGoals(*s)) {
                    if (t != ticket_) break;
                    Found f = search(*s, at, g.second);
                    if (f.found && (!res.side.found || f.cost < res.side.cost)) { res.side = f; res.sideTitle = g.first; }
                }
                std::lock_guard<std::mutex> l(m_);
                if (t == ticket_) result_ = res;
                busy_ = false;
            });
        }
    }

    Result res;
    { std::lock_guard<std::mutex> l(m_); res = result_; }
    auto place = [&](const Found& f, float& x, float& y) {
        if (!view_.show || res.map != view_.map || !f.found || !f.mark.known || (f.here && !f.exact)) return false;
        x = f.mark.x; y = f.mark.y;
        if (f.mark.id >= 0) follow(r, f.mark.id, x, y);
        return true;
    };
    storyOn_ = settings.story && place(res.story, storyX_, storyY_);
    sideOn_ = settings.side && place(res.side, sideX_, sideY_);
    if (settings.side && view_.show) chests_ = chests(r, view_.map);
    dots_.clear();
    if (view_.chart && res.map == view_.map) for (int i = 0; i < 2; i++) {
        const Found& f = i ? res.story : res.side;
        if (!f.found || !(i ? settings.story : settings.side)) continue;
        const Spot& at = region(f.goal.map) == region(view_.map) ? f.goal : f.out;
        Spot dot;
        dot.id = i;                                              // 1: story
        if (at.map >= 0 && chart(r, at, dot.x, dot.y) && dot.x > 8 && dot.x < 248 && dot.y > 24 && dot.y < 200) dots_.push_back(dot);
    }

    if (frames_ % 15 == 0) {
        std::string t;
        if (settings.story) {
            t = beatTitle(step_);
            if (step_ < beatCount() && res.map == view_.map && !busy_) {
                if (!res.story.found) t += " (no route known from here)";
                else if (!res.story.hint.empty()) t += " (" + res.story.hint + ")";
                else if (res.story.here && !res.story.exact) t += " (somewhere on this map)";
                else if (res.story.here && res.story.mark.id >= 0) t += " (speak to the one in the yellow circle)";
            }
        }
        if (settings.side && res.side.found) t += (t.empty() ? "Side: " : "\nSide: ") + res.sideTitle;
        std::lock_guard<std::mutex> l(m_);
        status_ = t;
    }
}

void RouteGame::draw(uint16_t* fb, int w, int h, int pitch) {
    if (fb && view_.chart) {
        for (auto& c : dots_) drawMark(fb, w, h, pitch, c.x, c.y, c.id ? MARK_YELLOW : MARK_BLUE, frames_, 1.f, view_.bottom, true);
        return;
    }
    if (!fb || !view_.show) return;
    for (auto& c : chests_) {
        float x = c.x - view_.camX, y = c.y - view_.camY;
        if (x > 10 && x < 246 && y > view_.top && y < view_.bottom) drawMark(fb, w, h, pitch, x, y, MARK_BLUE, frames_, 0.9f, view_.bottom, false, view_.top);
    }
    if (sideOn_) drawMark(fb, w, h, pitch, sideX_ - view_.camX, sideY_ - view_.camY, MARK_BLUE, frames_, 0.95f, view_.bottom, false, view_.top);
    if (storyOn_) drawMark(fb, w, h, pitch, storyX_ - view_.camX, storyY_ - view_.camY, MARK_YELLOW, frames_, 1.f, view_.bottom, false, view_.top);
}

std::vector<StageMark> RouteGame::marks() const {
    std::vector<StageMark> v;
    if (!view_.show || view_.chart) return v;
    auto put = [&](float x, float y, uint32_t rgb, float scale, bool edge) {
        const float sx = x - view_.camX, sy = y - view_.camY, L = 14, R = 242, T = view_.top + 4, B = view_.bottom - 4;
        StageMark k{x, y, 0, rgb, scale, 0, false};
        if (sx < L || sx > R || sy < T || sy > B) {
            if (!edge) return;
            float dx = sx - 128, dy = sy - (T + B) / 2, t = 1;       // slide along the line from the middle to the edge
            if (dx > 0) t = std::min(t, (R - 128) / dx); else if (dx < 0) t = std::min(t, (L - 128) / dx);
            if (dy > 0) t = std::min(t, (B - T) / 2 / dy); else if (dy < 0) t = std::min(t, (T - B) / 2 / dy);
            k.x = view_.camX + 128 + dx * t; k.y = view_.camY + (T + B) / 2 + dy * t;
            k.angle = std::atan2(dy, dx); k.away = true;
        }
        v.push_back(k);
    };
    for (auto& c : chests_) put(c.x, c.y, MARK_BLUE, 0.9f, false);
    if (sideOn_) put(sideX_, sideY_, MARK_BLUE, 0.95f, true);
    if (storyOn_) put(storyX_, storyY_, MARK_YELLOW, 1.f, true);
    return v;
}

std::string RouteGame::status() { std::lock_guard<std::mutex> l(m_); return status_; }

bool RouteGame::pinHere(const uint8_t* r) {
    View v = view(r);
    if (v.map < 0) return false;
    clearPin();
    Spot s; s.map = v.map; s.x = v.x; s.y = v.y;
    pins_.push_back({step_, s});
    return true;
}
void RouteGame::clearPin() {
    pins_.erase(std::remove_if(pins_.begin(), pins_.end(), [&](const Pin& p) { return p.step == step_; }), pins_.end());
}
std::string RouteGame::pins() {
    std::string s; char b[80];
    for (auto& p : pins_) { std::snprintf(b, sizeof b, "%d %d %d %d 0\n", p.step, p.at.map, int(p.at.x), int(p.at.y)); s += b; }
    return s;
}
void RouteGame::loadPins(const std::string& t) {
    pins_.clear();
    const char* c = t.c_str(); int n = 0, a, b, x, y, z;
    while (std::sscanf(c, "%d %d %d %d %d%n", &a, &b, &x, &y, &z, &n) == 5) {
        Pin p; p.step = a; p.at.map = b; p.at.x = float(x); p.at.y = float(y);
        pins_.push_back(p); c += n;
    }
}

std::string RouteGame::debugInfo(const uint8_t* r) {
    Result res; { std::lock_guard<std::mutex> l(m_); res = result_; }
    View v = view(r);
    char b[400];
    const Found& f = res.story;
    std::snprintf(b, sizeof b, "%s\nstep %d map %X at %d,%d cam %d,%d show %d\nroute map %X found %d here %d exact %d cost %d to %X mark %d,%d id %d\n",
        name(), step_, v.map, int(v.x), int(v.y), int(v.camX), int(v.camY), v.show, res.map, f.found, f.here, f.exact,
        f.found ? f.cost : -1, f.goalMap, int(f.mark.x), int(f.mark.y), f.mark.id);
    return b + debugExtra(r);
}
