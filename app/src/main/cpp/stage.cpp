// Where the map lives in memory follows the public notes of BelthasarProject (MIT), CTViewer (MIT)
// and Triggered Chrono; the code and the way heights are worked out are this project's own.
#include "stage.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr size_t GRID = 0x3000, CHIPS = 0xB000, CHIPS_SIZE = 0x1000, PROPS = 0x7000;
constexpr size_t GRID_ALL = 0xB000 - GRID;       // two grids of 64 rows, 256 bytes each: pictures and walls, then levels
constexpr int PX = 16;
int w16(const uint8_t* r, size_t a) { return r[a] | r[a + 1] << 8; }

struct Cell {
    uint16_t a[4], b[4];
    bool in = false, walk = false, ramp = false, wall = false;
    int plane = 0;
    bool object = false, over = false, holes = false, ground = false;
    float level = 0;
    bool fixed = false;
};
}  // namespace

Stage& Stage::get() { static Stage s; return s; }

void Stage::reset() {
    known_ = camKnown_ = false;
    place_ = -1; good_ = 0;
    map_.reset();
    std::lock_guard<std::mutex> l(m_);
    next_.on = false;
    next_.number = ++number_;
}

// grid: memory from $7E:3000, chips: 512 x 4 tile words, size: layer sizes in cells,
// fill: how many of the 64 pixels of each of the 1024 tiles are set. wet: 8 x 1024, for each palette and tile.
std::shared_ptr<StageMap> Stage::build(const uint8_t* grid, const uint8_t* chips, const int size[4], const uint8_t* fill, const uint8_t* wet) {
    auto out = std::make_shared<StageMap>();
    const int W = std::max(1, std::min(64, std::max(size[0], size[2]))), H = std::max(1, std::min(64, std::max(size[1], size[3])));
    out->w = W; out->h = H;
    out->words.assign(128 * 128 * 2, 0);
    out->part.assign(128 * 128, 0);
    out->level.assign(size_t(W * H), 0);
    std::vector<Cell> cells(size_t(W * H));
    auto at = [&](int x, int y) -> Cell& { return cells[size_t(y * W + x)]; };
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H; };
    std::vector<int> chipA(size_t(W * H), -1), chipB(size_t(W * H), -1);
    // How often is a piece of the picture used where one can walk? Such a piece is ground.
    std::vector<int> walked[2], used[2];
    for (int l = 0; l < 2; l++) { walked[l].assign(512, 0); used[l].assign(512, 0); }
    int walkable = 0, covered = 0;
    auto filled = [&](uint16_t w) { return int(fill[w & 0x3FF]); };
    auto isWet = [&](uint16_t w) { return wet[w & 0x1FFF] != 0; };        // tile and palette bits lie side by side
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const size_t i = size_t(y * 256 + x);
        Cell& c = at(x, y);
        const int p0 = grid[i + 0xC0], pB = grid[PROPS - GRID + 0x40 + i];
        const int shape = p0 >> 2 & 0x1F;
        c.plane = pB & 3;
        c.wall = shape == 1 || c.plane == 0;
        c.ramp = !c.wall && (c.plane == 3 || shape == 0x16 || shape == 0x17 || shape == 0x1E);
        c.walk = !c.wall;
        std::memset(c.a, 0, sizeof c.a); std::memset(c.b, 0, sizeof c.b);
        const size_t n = size_t(y * W + x);
        if (x < size[0] && y < size[1]) chipA[n] = grid[i] | (p0 & 1) << 8;
        if (x < size[2] && y < size[3]) chipB[n] = grid[i + 0x40] | (p0 & 2) << 7;
        bool any = false;
        for (int q = 0; q < 4; q++) {
            if (chipA[n] >= 0) c.a[q] = uint16_t(w16(chips, size_t(chipA[n] * 8 + q * 2)));
            if (chipB[n] >= 0) c.b[q] = uint16_t(w16(chips, size_t(chipB[n] * 8 + q * 2)));
            any |= filled(c.a[q]) || filled(c.b[q]);
        }
        c.in = any;
        if (chipA[n] >= 0) { used[0][size_t(chipA[n])]++; walked[0][size_t(chipA[n])] += c.walk; }
        if (chipB[n] >= 0) { used[1][size_t(chipB[n])]++; walked[1][size_t(chipB[n])] += c.walk; }
        if (any && c.walk) {
            walkable++;
            int full = 0;
            for (int q = 0; q < 4; q++) full += ((c.a[q] & 0x2000) && filled(c.a[q]) > 60) || ((c.b[q] & 0x2000) && filled(c.b[q]) > 60);
            covered += full == 4;
        }
    }
    // Some places keep everything in front of the sprites; there the bit says nothing.
    const bool overCounts = covered * 100 < walkable * 45;

    // A single blue tile is a window; water comes in larger pieces.
    std::vector<uint8_t> pool(size_t(W * H), 0), wetCell(size_t(W * H), 0);
    for (int i = 0; i < W * H; i++) {
        const Cell& c = cells[size_t(i)];
        int n = 0;
        for (int q = 0; q < 4; q++) n += filled(c.a[q]) > 32 ? isWet(c.a[q]) : filled(c.b[q]) && isWet(c.b[q]);
        wetCell[size_t(i)] = n == 4;
    }
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int n = 0;
        for (int d = 0; d < 4; d++) { const int i = x + (d == 0) - (d == 1), j = y + (d == 2) - (d == 3); n += in(i, j) && wetCell[size_t(j * W + i)]; }
        pool[size_t(y * W + x)] = n >= (wetCell[size_t(y * W + x)] ? 2 : 1);
    }

    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        Cell& c = at(x, y);
        const size_t n = size_t(y * W + x);
        const bool lake = pool[n] != 0;
        auto floorArt = [&](int l, int chip) { return chip >= 0 && walked[l][size_t(chip)] * 2 >= used[l][size_t(chip)] && walked[l][size_t(chip)] > 0; };
        const bool groundA = floorArt(0, chipA[n]), groundB = floorArt(1, chipB[n]);
        int solidPixels = 0, quarters = 0;
        for (int q = 0; q < 4; q++) {
            const bool a = filled(c.a[q]) > 0, b = filled(c.b[q]) > 0;
            const bool pa = overCounts && (c.a[q] & 0x2000), pb = overCounts && (c.b[q] & 0x2000);
            bool oa = a && (pa || (c.wall && !groundA && !(lake && isWet(c.a[q])))), ob = b && (pb || (c.wall && !groundB && !(lake && isWet(c.b[q]))));
            // A cut-out on the first layer in front of a full second layer: only the front part stands.
            if (oa && ob && !pb && filled(c.a[q]) < 62 && filled(c.b[q]) > 60 && walked[1][size_t(std::max(0, chipB[n]))] > 0) ob = false;
            const size_t t = size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1));
            out->words[t * 2] = c.a[q]; out->words[t * 2 + 1] = c.b[q];
            out->part[t] = uint8_t(oa | ob << 1);
            if (oa || ob) { quarters++; solidPixels += std::max(oa ? filled(c.a[q]) : 0, ob ? filled(c.b[q]) : 0); c.over |= (oa && pa) || (ob && pb); }
            if ((a && !oa) || (b && !ob)) c.ground = true;
        }
        c.object = quarters > 0;
        c.holes = c.object && solidPixels < 250;
    }

    // ---- how high the ground is: plane 2 lies as high as the wall below it is tall ----
    std::vector<int> group(size_t(W * H), -1);
    bool anyLow = false;
    for (auto& c : cells) anyLow |= c.in && c.walk && !c.ramp && c.plane == 1;
    for (int i = 0; i < W * H; i++) {
        Cell& s = cells[size_t(i)];
        if (group[size_t(i)] >= 0 || !s.walk || s.ramp || (s.plane != 1 && s.plane != 2)) continue;
        std::vector<int> todo{i}, all;
        group[size_t(i)] = i;
        while (!todo.empty()) {
            int k = todo.back(); todo.pop_back(); all.push_back(k);
            static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
            for (int d = 0; d < 4; d++) {
                int x = k % W + dx[d], y = k / W + dy[d];
                if (!in(x, y)) continue;
                int j = y * W + x;
                const Cell& c = cells[size_t(j)];
                if (group[size_t(j)] >= 0 || !c.walk || c.ramp || c.plane != s.plane) continue;
                group[size_t(j)] = i; todo.push_back(j);
            }
        }
        float level = 0;
        if (s.plane == 2 && anyLow) {
            std::vector<int> tall;
            for (int k : all) {
                int x = k % W, y = k / W + 1, n = 0;
                while (in(x, y) && at(x, y).wall && n < 8) { y++; n++; }
                if (n > 0 && n < 8 && in(x, y) && at(x, y).walk && at(x, y).plane != 2) tall.push_back(n);
            }
            if (!tall.empty()) { std::nth_element(tall.begin(), tall.begin() + long(tall.size() / 2), tall.end()); level = float(std::min(6, tall[tall.size() / 2]) * PX); }
        }
        for (int k : all) { cells[size_t(k)].level = level; cells[size_t(k)].fixed = true; }
    }
    // Stairs and slopes lie between what they connect.
    for (int pass = 0; pass < 96; pass++) {
        bool moved = false;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            Cell& c = at(x, y);
            if (!c.walk || c.fixed) continue;
            float sum = 0; int n = 0;
            for (int d = 0; d < 4; d++) {
                int i = x + (d == 0) - (d == 1), j = y + (d == 2) - (d == 3);
                if (in(i, j) && at(i, j).walk) { sum += at(i, j).level; n++; }
            }
            float v = n ? sum / float(n) : 0;
            moved |= std::fabs(v - c.level) > 0.05f;
            c.level = v;
        }
        if (!moved) break;
    }
    // Under a wall the ground is as high as in front of it.
    for (int x = 0; x < W; x++) {
        float last = 0;
        for (int y = H - 1; y >= 0; y--) { Cell& c = at(x, y); if (c.walk) last = c.level; else c.level = last; }
    }
    out->ramp.assign(size_t(W * H), 0);
    for (int i = 0; i < W * H; i++) { out->level[size_t(i)] = cells[size_t(i)].level; out->ramp[size_t(i)] = cells[size_t(i)].walk && !cells[size_t(i)].fixed; }
    auto corner = [&](int cx, int cy, const Cell& own) {
        if (own.fixed || own.wall) return own.level;
        float fixed = 0, sum = 0; int nf = 0, n = 0;
        for (int j = -1; j <= 0; j++) for (int i = -1; i <= 0; i++) if (in(cx + i, cy + j)) {
            const Cell& c = at(cx + i, cy + j);
            if (!c.walk) continue;
            if (c.fixed) { fixed += c.level; nf++; } else { sum += c.level; n++; }
        }
        return nf ? fixed / float(nf) : n ? sum / float(n) : own.level;
    };

    // ---- geometry ----
    auto& v = out->verts;
    // Corners in order around the quad; a place in the picture for each.
    auto quad = [&](const StageVertex& a, const StageVertex& b, const StageVertex& c, const StageVertex& d) {
        v.push_back(a); v.push_back(b); v.push_back(c); v.push_back(a); v.push_back(c); v.push_back(d);
    };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const Cell& c = at(x, y);
        if (!c.in) continue;
        const float X = float(x * PX), Y = float(y * PX);
        const float z00 = corner(x, y, c), z10 = corner(x + 1, y, c), z01 = corner(x, y + 1, c), z11 = corner(x + 1, y + 1, c);
        if (c.ground)
            quad({X, Y + z00, z00, X, Y, 1, STAGE_GROUND}, {X + PX, Y + z10, z10, X + PX, Y, 1, STAGE_GROUND},
                 {X + PX, Y + PX + z11, z11, X + PX, Y + PX, 1, STAGE_GROUND}, {X, Y + PX + z01, z01, X, Y + PX, 1, STAGE_GROUND});
        if (c.object && (!c.ground || c.wall)) {            // what a standing thing hides: more of the ground in front of it
            int s = y + 1;
            while (s < H && s < y + 12 && !(at(x, s).ground && at(x, s).walk)) s++;
            if (s < H && s < y + 12) {
                const float V = float(s * PX), z = c.level - 0.6f;
                quad({X, Y + z, z, X, V, 0.62f, STAGE_FILL}, {X + PX, Y + z, z, X + PX, V, 0.62f, STAGE_FILL},
                     {X + PX, Y + PX + z, z, X + PX, V + PX, 0.62f, STAGE_FILL}, {X, Y + PX + z, z, X, V + PX, 0.62f, STAGE_FILL});
            }
        }
        if (c.walk && c.level > 1) {                        // the open sides of raised ground
            for (int side = -1; side <= 1; side += 2) {
                const int nx = x + side;
                const float below = in(nx, y) ? (at(nx, y).walk ? at(nx, y).level : at(nx, y).object ? c.level : at(nx, y).level) : 0;
                if (below > c.level - 4) continue;
                const float E = side < 0 ? X : X + PX, U = side < 0 ? X + 1 : X + PX - 1, z = c.level;
                quad({E, Y + z, z, U, Y, 0.5f, STAGE_GROUND}, {E, Y + PX + z, z, U, Y + PX, 0.5f, STAGE_GROUND},
                     {E, Y + PX + z, below, U, Y + PX, 0.35f, STAGE_GROUND}, {E, Y + z, below, U, Y, 0.35f, STAGE_GROUND});
            }
            if (in(x, y + 1) && at(x, y + 1).walk && at(x, y + 1).fixed && c.fixed && at(x, y + 1).level < c.level - 4) {
                const float z = c.level, b = at(x, y + 1).level, E = Y + PX + z;
                quad({X, E, z, X, Y + PX - 1, 0.6f, STAGE_GROUND}, {X + PX, E, z, X + PX, Y + PX - 1, 0.6f, STAGE_GROUND},
                     {X + PX, E, b, X + PX, Y + 8, 0.4f, STAGE_GROUND}, {X, E, b, X, Y + 8, 0.4f, STAGE_GROUND});
            }
        }
    }
    out->standing = v.size();

    // Things with ragged edges, like trees and fences, stand as a whole; full ones, like houses, get a roof.
    std::vector<uint8_t> ragged(size_t(W * H), 0);
    {
        std::vector<uint8_t> seen(size_t(W * H), 0);
        for (int i = 0; i < W * H; i++) if (!seen[size_t(i)] && cells[size_t(i)].object) {
            std::vector<int> todo{i}, all;
            seen[size_t(i)] = 1;
            int holes = 0;
            while (!todo.empty()) {
                const int k = todo.back(); todo.pop_back(); all.push_back(k);
                holes += cells[size_t(k)].holes;
                for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (in(x, y) && !seen[size_t(y * W + x)] && at(x, y).object) { seen[size_t(y * W + x)] = 1; todo.push_back(y * W + x); }
                }
            }
            if (holes * 5 >= int(all.size()) * 2) for (int k : all) ragged[size_t(k)] = 1;
        }
    }

    struct Run { int top, bottom, tall; float z; bool thin; int foot; };       // foot: the row it stands on, if it hangs over
    std::vector<std::vector<Run>> runs(static_cast<size_t>(W));
    for (int x = 0; x < W; x++) for (int y = H - 1; y >= 0; y--) {
        if (!at(x, y).object) continue;
        Run r{y, y, 0, at(x, y).level, true, y};
        // The next thing begins where a solid row comes after an open one that only hangs over.
        while (r.top > 0 && at(x, r.top - 1).object && !(at(x, r.top - 1).wall && at(x, r.top).walk && at(x, r.top).over)) r.top--;
        const int n = r.bottom - r.top + 1;
        const Cell* north = r.top > 0 ? &at(x, r.top - 1) : nullptr;
        const int step = north && north->walk ? int(std::lround((north->level - r.z) / PX)) : 0;
        if (step > 0) r.tall = std::min(n, step);
        else if (ragged[size_t(r.bottom * W + x)]) r.tall = std::min(n, 8);
        else while (r.tall < n && r.tall < 8) {
            const Cell& c = at(x, r.bottom - r.tall);
            if (!c.holes && r.tall >= 1 && c.over) break;     // a full tile in front of the sprites, above a wall: roof
            if (!c.holes && r.tall >= 4) break;
            r.tall++;
        }
        r.thin = r.tall == n;
        runs[size_t(x)].push_back(r);
        y = r.top;
    }
    // Neighbours on the same line get the same height, so that a front does not fall apart.
    for (int x = 1; x < W; x++) for (auto& r : runs[size_t(x)]) for (auto& l : runs[size_t(x - 1)])
        if (l.bottom == r.bottom && std::abs(l.tall - r.tall) == 1 && !l.thin && !r.thin) r.tall = std::min(r.bottom - r.top + 1, l.tall);

    // The sides of a tree top stand where its trunk does.
    for (int pass = 0; pass < 3; pass++) for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        if (!r.thin || r.foot != r.bottom || !at(x, r.bottom).walk || !at(x, r.bottom).over) continue;
        for (int side = -1; side <= 1; side += 2) if (x + side >= 0 && x + side < W) for (auto& o : runs[size_t(x + side)])
            if (o.thin && o.top <= r.bottom && o.bottom >= r.top && o.foot > r.bottom && o.foot - r.bottom <= 4 && (o.foot == o.bottom ? at(x + side, o.bottom).wall : true)) r.foot = std::max(r.foot, o.foot);
    }

    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        const float lift = float((r.foot - r.bottom) * PX);
        r.z += lift;
        const float X = float(x * PX), base = float((r.bottom + 1) * PX), yb = base + r.z, zt = r.z + float(r.tall * PX), vt = base - float(r.tall * PX);
        const int layers = r.thin ? 5 : 1;
        for (int i = layers - 1; i >= 0; i--) {
            const float d = float(i) * 1.5f, s = i ? 0.72f - 0.06f * float(i) : 1.f;
            quad({X, yb - d, zt, X, vt, s, STAGE_OBJECT}, {X + PX, yb - d, zt, X + PX, vt, s, STAGE_OBJECT},
                 {X + PX, yb - d, r.z, X + PX, base, s, STAGE_OBJECT}, {X, yb - d, r.z, X, base, s, STAGE_OBJECT});
        }
        float y = yb, z = zt, V = vt;
        const int roof = r.bottom - r.top + 1 - r.tall;
        for (int i = 0; i < roof; i++) {
            const float rise = i < 4 && at(x, r.bottom - r.tall - i).over ? 6.f : 0.f, y2 = y - (PX - rise), z2 = z + rise;
            const float s = rise > 0 ? 1.04f : 1.f;
            quad({X, y2, z2, X, V - PX, s, STAGE_OBJECT}, {X + PX, y2, z2, X + PX, V - PX, s, STAGE_OBJECT},
                 {X + PX, y, z, X + PX, V, s, STAGE_OBJECT}, {X, y, z, X, V, s, STAGE_OBJECT});
            y = y2; z = z2; V -= PX;
        }
        if (roof > 0) for (int side = -1; side <= 1; side += 2) {       // the walls to the left and right
            bool hidden = false;
            const int nx = x + side;
            if (nx >= 0 && nx < W) for (auto& o : runs[size_t(nx)])
                hidden |= !o.thin && o.bottom >= r.bottom && o.top <= r.top + 1 && o.tall + (o.bottom - r.bottom) >= r.tall;
            if (hidden) continue;
            const float E = side < 0 ? X : X + PX, U = side < 0 ? X + 0.5f : X + PX - 0.5f, U2 = side < 0 ? X + PX - 1 : X + 1;
            quad({E, yb, zt, U, vt, 0.66f, STAGE_OBJECT}, {E, y, z, U2, vt, 0.58f, STAGE_OBJECT},
                 {E, y, r.z, U2, base, 0.5f, STAGE_OBJECT}, {E, yb, r.z, U, base, 0.6f, STAGE_OBJECT});
        }
    }
    return out;
}

// ---- each frame ----------------------------------------------------------------------------------

namespace {
void decode(const uint8_t* video, uint32_t base, uint32_t second, int count, int across, std::vector<uint8_t>& out) {
    out.resize(size_t(count) * 64);
    const int width = across * 8;
    for (int t = 0; t < count; t++) {
        const uint32_t a = base + uint32_t(t) * 32 + (t & 0x100 ? second : 0);
        uint8_t* o = &out[size_t((t / across) * 8 * width + (t % across) * 8)];
        for (uint32_t y = 0; y < 8; y++, o += width) {
            const int p0 = video[(a + y * 2) & 0xFFFF], p1 = video[(a + y * 2 + 1) & 0xFFFF], p2 = video[(a + y * 2 + 16) & 0xFFFF], p3 = video[(a + y * 2 + 17) & 0xFFFF];
            for (int x = 0; x < 8; x++) { const int s = 7 - x; o[x] = uint8_t((p0 >> s & 1) | (p1 >> s & 1) << 1 | (p2 >> s & 1) << 2 | (p3 >> s & 1) << 3); }
        }
    }
}
int wrap(int d, int size) { d &= size - 1; return d >= size / 2 ? d - size : d; }
}  // namespace

void Stage::frame(const uint8_t* r, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks) {
    const bool ok = wanted && r && v && v->version == WAYMARK_VIEW && compose(r, v, picture, w, h, marks);
    if (!wanted) why_ = "off";
    good_ = ok ? std::min(good_ + 1, 10) : 0;
    std::lock_guard<std::mutex> l(m_);
    work_.on = good_ >= 2;
    work_.number = ++number_;
    if (work_.on) std::swap(next_, work_); else { next_.on = false; next_.number = number_; }
}

bool Stage::take(StageFrame& out, uint32_t& seen) {
    std::lock_guard<std::mutex> l(m_);
    if (seen == next_.number) return false;
    seen = next_.number;
    out = next_;
    return true;
}

bool Stage::compose(const uint8_t* r, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks) {
    const int place = w16(r, 0x100) & 0x1FF;
    const bool field = r[0x503] == 0xC0 && place < 0x1F0, fight = r[0x503] == 0xD1 && place == place_ && known_;
    if (!field && !fight) { why_ = "not in a place on foot"; return false; }
    if (w != 256 || h < 224 || !picture) { why_ = "picture size"; return false; }

    // Lines of the world; the others are panels and text boxes, which use a map of their own.
    int first = -1, lines = 0;
    for (int y = 0; y < 224; y++) if (v->mode[y] == 1 && v->map1[y] != 0x7800) { if (first < 0) first = y; lines++; }
    if (first < 0 || lines < 60) { why_ = "no world in the picture"; return false; }

    if (field) {
        if (place != place_) { place_ = place; moving_.assign(1024, 0); known_ = false; camKnown_ = false; map_.reset(); grid_.clear(); }
        const int size[4] = {r[0xBCB], r[0xBCD], r[0xBCF], r[0xBD1]};
        for (int s : size) if (s < 16 || s > 64 || s % 16) { why_ = "map size"; known_ = false; return false; }
        if (v->bright[first] == 0) { why_ = "dark"; return false; }
        const bool same = grid_.size() == GRID_ALL && !std::memcmp(size, size_, sizeof size)
            && !std::memcmp(grid_.data(), r + GRID, GRID_ALL) && !std::memcmp(chips_.data(), r + CHIPS, CHIPS_SIZE);
        if (!same) {
            grid_.assign(r + GRID, r + GRID + GRID_ALL);
            chips_.assign(r + CHIPS, r + CHIPS + CHIPS_SIZE);
            std::memcpy(size_, size, sizeof size);
            sinceChange_ = 0;
        }
        known_ = true;
    }
    if (!known_) { why_ = "map not read yet"; return false; }

    // The second layer must lie on the first; a sky that moves by itself has no place in the scene yet.
    if (field && (wrap(v->h1[first] - v->h2[first], 512) || wrap(v->v1[first] - v->v2[first], 256))) { why_ = "layers move apart here"; return false; }

    // The camera: memory may already be one frame ahead of the picture, the scroll registers are not.
    const int hs = v->h1[first], vs = v->v1[first];
    if (field) {
        const int cx = w16(r, 0x1D0A) * 8 + (r[0x1D87] & 7), cy = w16(r, 0x1D0E) * 8 + (r[0x1D89] & 7);
        camX_ = float(cx + wrap((hs & 7) - (cx & 7), 8)); camY_ = float(cy + wrap((vs & 7) - (cy & 7), 8));
        camKnown_ = true;
    } else if (camKnown_) { camX_ += float(wrap(hs - lastH_, 512)); camY_ += float(wrap(vs - lastV_, 256)); }
    lastH_ = hs; lastV_ = vs;
    if (!camKnown_ || camX_ < -64 || camY_ < -64 || camX_ > 1024 || camY_ > 1024) { why_ = "camera"; return false; }

    StageFrame& f = work_;
    // Tiles, only when they changed.
    const uint8_t* vid = v->video;
    if (rawTiles_.size() != 0x8000) rawTiles_.assign(0x8000, 0xAA);
    bool tilesNew = false;
    if (v->tiles1 + 0x8000 <= 0x10000 && std::memcmp(rawTiles_.data(), vid + v->tiles1, 0x8000)) { 
        if (moving_.size() != 1024) moving_.assign(1024, 0);
        if (field && sinceChange_ > 20) for (size_t t = 0; t < 1024; t++) if (std::memcmp(&rawTiles_[t * 32], vid + v->tiles1 + t * 32, 32)) moving_[t] = 1;
        std::memcpy(rawTiles_.data(), vid + v->tiles1, 0x8000);
        tilesNew = true;
    }
    if (tilesNew || tiles_.empty()) { decode(rawTiles_.data(), 0, 0, 1024, 32, tiles_); tilesStamp_++; }
    std::vector<uint8_t> raw(0x4000);
    for (uint32_t i = 0; i < 0x4000; i++) raw[i] = vid[(v->objTiles + i + (i & 0x2000 ? v->objSecond : 0)) & 0xFFFF];
    if (raw != rawObjects_ || objects_.empty()) { rawObjects_.swap(raw); decode(rawObjects_.data(), 0, 0, 512, 16, objects_); objectsStamp_++; }
    if (f.tilesStamp != tilesStamp_) { f.tiles = tiles_; f.tilesStamp = tilesStamp_; }
    if (f.objectsStamp != objectsStamp_) { f.objects = objects_; f.objectsStamp = objectsStamp_; }

    // The scene itself. Tiles may arrive after the map, so it is worked out again a little later.
    if (!map_ || (field && (sinceChange_ == 0 || sinceChange_ == 12 || sinceChange_ == 60 || sinceChange_ == 150))) {
        uint8_t fill[1024];
        for (int t = 0; t < 1024; t++) {
            int n = 0;
            const uint8_t* p = &tiles_[size_t((t / 32) * 8 * 256 + (t % 32) * 8)];
            for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) n += p[y * 256 + x] != 0;
            fill[t] = uint8_t(n);
        }
        // Water is as solid as a wall for the game, but it lies flat: it moves by itself, or is plainly blue.
        std::vector<uint8_t> wet(8192, 0);
        for (int t = 0; t < 1024; t++) if (fill[t] == 64) {
            const uint8_t* p = &tiles_[size_t((t / 32) * 8 * 256 + (t % 32) * 8)];
            for (int pal = 0; pal < 8; pal++) {
                int sum[3] = {};
                for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { const int c = v->colors[pal * 16 + p[y * 256 + x]]; for (int k = 0; k < 3; k++) sum[k] += c >> (k * 5) & 31; }
                wet[size_t(pal * 1024 + t)] = (moving_.size() == 1024 && moving_[size_t(t)]) || (sum[2] > 14 * 64 && sum[2] > sum[0] * 2 && sum[2] > sum[1] * 5 / 4);
            }
        }
        map_ = build(grid_.data(), chips_.data(), size_, fill, wet.data());
    }
    if (sinceChange_ < 1000) sinceChange_++;
    f.map = map_;
    const StageMap& m = *map_;
    auto level = [&](float x, float y) {
        const int cx = std::max(0, std::min(m.w - 1, int(std::floor(x / PX)))), cy = std::max(0, std::min(m.h - 1, int(std::floor(y / PX))));
        return m.level[size_t(cy * m.w + cx)];
    };

    auto ramp = [&](float x, float y) {
        const int cx = std::max(0, std::min(m.w - 1, int(std::floor(x / PX)))), cy = std::max(0, std::min(m.h - 1, int(std::floor(y / PX))));
        return m.ramp[size_t(cy * m.w + cx)] != 0;
    };

    // Light and colour.
    std::memcpy(f.colors, v->colors, sizeof f.colors);
    f.bright = v->bright[first] / 15.f;
    auto tint = [&](int bit, float add[3], float& half) {
        half = 1;
        for (int i = 0; i < 3; i++) add[i] = 0;
        if (!(v->math[first] & bit) || (v->how[first] & 0x30) == 0x30) return;
        const float s = v->math[first] & 0x80 ? -1.f : 1.f;
        for (int i = 0; i < 3; i++) add[i] = s * v->fixed[first][i] / 31.f;
        if ((v->math[first] & 0x40) && !(v->how[first] & 2)) half = 0.5f;
    };
    tint(1, f.addBg, f.halfBg);
    tint(0x10, f.addObj, f.halfObj);

    // ---- sprites ----
    f.pieces.clear();
    struct Part { int x, y, size, tile, palette, flip, owner; };
    static const int SIZES[8][2] = {{8, 16}, {8, 32}, {8, 64}, {16, 32}, {16, 64}, {32, 64}, {16, 32}, {16, 32}};
    std::vector<Part> parts;
    auto flatLine = [&](int y) { return y >= 0 && y < 224 && (v->mode[y] != 1 || v->map1[y] == 0x7800); };
    for (int i = 0; i < 128; i++) {
        const uint8_t* o = v->sprites + i * 4;
        const int hi = v->sprites[512 + i / 4] >> (i % 4 * 2);
        Part p;
        p.x = o[0] - (hi & 1 ? 256 : 0); p.y = o[1]; p.size = SIZES[v->objSize & 7][hi >> 1 & 1];
        if (p.y >= 240) p.y -= 256;
        if (p.x <= -p.size || p.y >= 224 || p.y + p.size <= 0) continue;
        if (flatLine(std::max(0, p.y)) && flatLine(std::min(223, p.y + p.size - 1))) continue;
        p.tile = o[2] | (o[3] & 1) << 8; p.palette = o[3] >> 1 & 7; p.flip = o[3] >> 6; p.owner = -1;
        parts.push_back(p);
    }
    std::vector<float> foot;                       // the line each group stands on, in the picture
    std::vector<float> middle;
    if (field) {                                   // people know which tiles are theirs
        struct Actor { int tile, x, y, bottom; };
        std::vector<Actor> actors;
        for (size_t s = 0; s < 0x80; s += 2) if (!(r[0x1100 + s] & 0x80) && (r[0xF00 + s] & 0x80))
            actors.push_back({w16(r, 0xD00 + s) & 0x1F8, wrap(w16(r, 0xA00 + s), 512), wrap(w16(r, 0xA80 + s), 512), -1000});
        for (auto& p : parts) {
            int best = 1000;
            for (size_t i = 0; i < actors.size(); i++) {
                const Actor& a = actors[i];
                const int d = (p.tile - a.tile) & 0x1FF, dx = std::abs(p.x + p.size / 2 - a.x), dy = p.y - a.y;
                if (d >= 16 || dx >= 48 || dy <= -90 || dy >= 4) continue;
                const int score = dx * 2 + std::abs(dy + 20) + (d >= 8 ? 40 : 0);
                if (score < best) { best = score; p.owner = int(i); }
            }
            if (p.owner >= 0) { int& b = actors[size_t(p.owner)].bottom; b = std::max(b, p.y + p.size); }
        }
        for (auto& a : actors) { foot.push_back(float(a.bottom - a.y >= 0 && a.bottom - a.y < 14 ? a.bottom : a.y)); middle.push_back(float(a.x)); }
    }
    // Everything else: pieces that touch belong together and stand on their lowest line.
    for (size_t i = 0; i < parts.size(); i++) if (parts[i].owner < 0) {
        const int id = int(foot.size());
        std::vector<size_t> todo{i};
        parts[i].owner = id;
        int bottom = -1000, left = 1000, right = -1000;
        while (!todo.empty()) {
            const Part p = parts[todo.back()]; todo.pop_back();
            bottom = std::max(bottom, p.y + p.size); left = std::min(left, p.x); right = std::max(right, p.x + p.size);
            for (size_t j = 0; j < parts.size(); j++) {
                Part& q = parts[j];
                if (q.owner < 0 && q.palette == p.palette && q.x <= p.x + p.size && p.x <= q.x + q.size && q.y <= p.y + p.size && p.y <= q.y + q.size) { q.owner = id; todo.push_back(j); }
            }
        }
        foot.push_back(float(bottom)); middle.push_back((left + right) / 2.f);
    }
    // Sprites sit one line lower against the map than their number says.
    for (size_t i = parts.size(); i-- > 0; ) {     // the first ones are in front
        const Part& p = parts[i];
        const float fx = camX_ + middle[size_t(p.owner)], fy = camY_ + foot[size_t(p.owner)] + 1;
        // On stairs a step forward and up: the same place in the picture, but clear of the steps.
        const float z = level(fx, fy - 3) + (ramp(fx, fy - 3) ? 12.f : 0.f), y = fy + z;
        const int n = p.size / 8;
        for (int ty = 0; ty < n; ty++) for (int tx = 0; tx < n; tx++) {
            const int cx = p.flip & 1 ? n - 1 - tx : tx, cy = p.flip & 2 ? n - 1 - ty : ty;
            StagePiece s;
            s.x = camX_ + float(p.x + tx * 8);
            s.y = y + 0.02f * float(parts.size() - i);
            s.z = z + (foot[size_t(p.owner)] - float(p.y + ty * 8));
            s.floor = z;
            s.w = 8; s.h = 8;
            s.tile = uint16_t((p.tile & 0x100) | (((p.tile >> 4 & 15) + cy) & 15) << 4 | (((p.tile & 15) + cx) & 15));
            s.palette = uint8_t(p.palette); s.flip = uint8_t(p.flip);
            f.pieces.push_back(s);
        }
    }

    f.camX = camX_; f.camY = camY_;
    f.focusX = camX_ + 128; f.focusY = camY_ + 116;
    f.focusZ = level(f.focusX, f.focusY);

    f.marks = marks;
    for (auto& k : f.marks) { k.z = level(k.x, k.y); k.y += k.z; }

    // ---- text and panels ----
    f.flat.assign(256 * 224, 0);
    f.anyFlat = false;
    const bool haze = field && (r[0xBCA] & 1);     // the third layer is mist or light here, not text
    for (int y = 0; y < 224; y++) {
        const bool all = flatLine(y);
        for (int x = 0; x < 256; x++) {
            const int d = v->depth[y * 512 + x];
            if (!all && (haze || (d != 49 && d != 35))) continue;
            const int c = picture[y * w + x];
            f.flat[size_t(y * 256 + x)] = 0xFF000000u | uint32_t((c & 31) * 255 / 31) << 16 | uint32_t((c >> 5 & 63) * 255 / 63) << 8 | uint32_t((c >> 11) * 255 / 31);
            f.anyFlat = true;
        }
    }
    why_ = "3D";
    return true;
}
