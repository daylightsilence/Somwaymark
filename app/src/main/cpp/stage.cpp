// Where the map lives in memory follows the public notes of BelthasarProject (MIT), CTViewer (MIT)
// and Triggered Chrono; the code and the way heights are worked out are this project's own.
#include "stage.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>

namespace {
constexpr int PX = 16;

struct Cell {
    uint16_t a[4], b[4];
    bool in = false, walk = false, ramp = false, wall = false;
    int plane = 0;
    bool object = false, over = false, holes = false, ground = false;
    float level = 0;
    bool fixed = false;
    bool door = false;
    int hollow = 0;                                // see StageCell
    bool low = false, inner = false;               // the bottom of a pit or pool; its wall, which goes down
    float rim = 0;                                 // height of the floor around it
    int edge = 0;                                  // inner: the row where the wall begins
    int color = -1;                                // the palette most of its standing part uses
};
}  // namespace

Stage& Stage::get() { static Stage s; return s; }

void Stage::reset() {
    known_ = camKnown_ = false;
    place_ = -1; good_ = 0;
    people_.clear(); apart_.clear(); poses_[0].clear(); poses_[1].clear(); roster_.clear();
    map_.reset();
    std::lock_guard<std::mutex> l(m_);
    next_.on = false;
    next_.number = ++number_;
}

// tiles: their pixels, 256 x 256. wet, tone: 8 x 1024, for each palette and tile: is it water; its average colour.
std::shared_ptr<StageMap> Stage::build(const StageInput& input, const uint8_t* tiles, const uint8_t* wet, const uint32_t* tone, const uint16_t* colors) {
    uint8_t fill[1024];                            // how many of the 64 pixels of each tile are set
    for (int t = 0; t < 1024; t++) {
        int n = 0;
        const uint8_t* p = tiles + (t / 32) * 8 * 256 + (t % 32) * 8;
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) n += p[y * 256 + x] != 0;
        fill[t] = uint8_t(n);
    }
    // Where a layer ends there is nothing, but picture number 0 is often a real one.
    uint16_t none = 0;
    for (int t = 1023; t >= 0; t--) if (!fill[t]) { none = uint16_t(t); break; }
    auto out = std::make_shared<StageMap>();
    const int W = std::max(1, std::min(64, input.w)), H = std::max(1, std::min(64, input.h));
    out->w = W; out->h = H;
    out->words.assign(128 * 128 * 2, none);
    out->part.assign(128 * 128, 0);
    out->level.assign(size_t(W * H), 0);
    std::vector<Cell> cells(size_t(W * H));
    auto at = [&](int x, int y) -> Cell& { return cells[size_t(y * W + x)]; };
    auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H; };
    std::vector<int> chipA(size_t(W * H), -1), chipB(size_t(W * H), -1);
    // How often is a piece of the picture used where one can walk? Such a piece is ground.
    std::vector<int> walked[2], used[2];
    for (int l = 0; l < 2; l++) { walked[l].assign(1024, 0); used[l].assign(1024, 0); }
    int walkable = 0, covered = 0;
    auto filled = [&](uint16_t w) { return int(fill[w & 0x3FF]); };
    // Tile and palette bits lie side by side. 1: water; 2: bluish, which only counts where the map says so too.
    auto isWet = [&](uint16_t w, int hollow) { const int k = wet[w & 0x1FFF]; return (k & 1) || (hollow && (k & 2)); };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const size_t n = size_t(y * W + x);
        const StageCell& from = input.cells[size_t(y * input.w + x)];
        Cell& c = at(x, y);
        c.plane = from.plane;
        c.wall = from.wall; c.walk = !c.wall;
        c.ramp = from.ramp && c.walk;
        c.hollow = c.wall ? from.hollow : 0;
        chipA[n] = from.a; chipB[n] = from.b;
        bool any = false;
        for (int q = 0; q < 4; q++) { c.a[q] = from.a < 0 ? none : from.wa[q]; c.b[q] = from.b < 0 ? none : from.wb[q]; any |= filled(c.a[q]) || filled(c.b[q]); }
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
        for (int q = 0; q < 4; q++) n += filled(c.a[q]) > 32 ? isWet(c.a[q], c.hollow) : filled(c.b[q]) && isWet(c.b[q], c.hollow);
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
            bool oa = a && (pa || (c.wall && !groundA && c.hollow < 2 && !(lake && isWet(c.a[q], c.hollow)))), ob = b && (pb || (c.wall && !groundB && c.hollow < 2 && !(lake && isWet(c.b[q], c.hollow))));
            // A cut-out on the first layer in front of a full second layer: only the front part stands.
            if (oa && ob && !pb && filled(c.a[q]) < 62 && filled(c.b[q]) > 60 && walked[1][size_t(std::max(0, chipB[n]))] > 0) ob = false;
            const size_t t = size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1));
            out->words[t * 2] = c.a[q]; out->words[t * 2 + 1] = c.b[q];
            out->part[t] = uint8_t(oa | ob << 1);
            if (oa || ob) { quarters++; solidPixels += std::max(oa ? filled(c.a[q]) : 0, ob ? filled(c.b[q]) : 0); c.over |= (oa && pa) || (ob && pb); }
            if ((a && !oa) || (b && !ob)) c.ground = true;
        }
        c.object = quarters > 0;
        // The bottom of a pit: water, or the dark in a hole.
        int bright = 0;
        for (int q = 0; q < 4; q++) { const uint32_t k = tone[(filled(c.a[q]) > 32 ? c.a[q] : c.b[q]) & 0x1FFF]; bright += int(k >> 16 & 255) + int(k >> 8 & 255) + int(k & 255); }
        c.low = c.wall && c.in && !c.object && ((wetCell[n] && lake) || (c.hollow == 2 && bright < 4 * 60));
        if (c.object) {
            int votes[8] = {};
            for (int q = 0; q < 4; q++) {
                const int p = out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))];
                if (p & 1) votes[c.a[q] >> 10 & 7] += filled(c.a[q]);
                if (p & 2) votes[c.b[q] >> 10 & 7] += filled(c.b[q]);
            }
            c.color = int(std::max_element(votes, votes + 8) - votes);
        }
        c.holes = c.object && solidPixels < 250;
    }

    std::vector<uint8_t> soil(1024 * 1024, 0);
    uint8_t same[128];                              // equal colours get one number
    for (int i = 0; i < 128; i++) { same[i] = uint8_t(i); for (int j = 0; j < i; j++) if (colors[j] == colors[i] && j % 16) { same[i] = uint8_t(j); break; } }
    auto color = [&](int px, int py, int l) {       // number of the colour, or -1 where the layer is open
        const size_t t = size_t((py >> 3) * 128 + (px >> 3));
        const int word = out->words[t * 2 + size_t(l)], n = word & 0x3FF;
        const int i = word & 0x4000 ? 7 - (px & 7) : px & 7, j = word & 0x8000 ? 7 - (py & 7) : py & 7;
        const int c = tiles[((n >> 5) * 8 + j) * 256 + (n & 31) * 8 + i];
        return c ? int(same[(word >> 10 & 7) * 16 + c]) : -1;
    };
    auto look = [&](int px, int py) {               // the pixel one sees, of either layer
        const size_t t = size_t((py >> 3) * 128 + (px >> 3));
        const int a = color(px, py, 0), b = color(px, py, 1);
        const bool over = (out->words[t * 2 + 1] & 0x2000) && !(out->words[t * 2] & 0x2000);
        return over ? (b >= 0 ? b : a) : (a >= 0 ? a : b);
    };
    // While the screen is still dark every colour looks alike, and nothing can be said about them.
    int bright = 0;
    for (int i = 0; i < 128; i++) bright += i % 16 && (colors[i] & 31) + (colors[i] >> 5 & 31) + (colors[i] >> 10 & 31) >= 42;
    const bool lit = bright >= 5;
    out->dim = input.mixed && !lit;
    bool indoors = false, natural = false, wild = false;          // rooms in the dark; or a landscape, most of which one cannot enter
    std::vector<uint8_t> night(size_t(W * H), 0);   // black all over: the dark around rooms, drawn like a wall
    struct Sheet { std::vector<int> cells; float high; };
    std::vector<Sheet> sheets;
    std::vector<int> sheetOf(size_t(W * H), -1);
    auto flat = [&](int x, int y) {
        Cell& c = at(x, y);
        for (int q = 0; q < 4; q++) out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))] = 0;
        c.object = c.over = c.holes = c.low = false; c.ground = c.in;
    };
    if (input.flat) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) flat(x, y);
    if (input.mixed && lit && !input.flat) {
        std::vector<int> black(size_t(W * H), 0);
        // The dark around rooms is not always black: also the one deep colour that fills most blocks evenly.
        int deep = -1;
        if (input.dusk) {
            int many[128] = {};
            for (int i = 0; i < W * H; i++) if (cells[size_t(i)].in) {
                const int k = look(i % W * PX + 3, i / W * PX + 3);
                bool even = k >= 0;
                for (int e = 0; e < 256 && even; e += 5) even = look(i % W * PX + e % 16, i / W * PX + e / 16) == k;
                if (even && (colors[k] & 31) + (colors[k] >> 5 & 31) + (colors[k] >> 10 & 31) <= 15) many[k]++;
            }
            const int k = int(std::max_element(many, many + 128) - many);
            if (many[k] * 100 > W * H * 4) deep = k;
        }
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (at(x, y).in) for (int e = 0; e < 256; e++) {
            const int k = look(x * PX + e % 16, y * PX + e / 16);
            const int c = k < 0 ? 0 : colors[k];
            black[size_t(y * W + x)] += k == deep || (c & 31) + (c >> 5 & 31) + (c >> 10 & 31) <= 5;
        }
        std::vector<uint8_t> been(size_t(W * H), 0);
        auto spread = [&](int from, const std::function<bool(int)>& same) {
            std::vector<int> todo{from}, all;
            been[size_t(from)] = 1;
            while (!todo.empty()) {
                const int k = todo.back(); todo.pop_back(); all.push_back(k);
                for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (in(x, y) && !been[size_t(y * W + x)] && same(y * W + x)) { been[size_t(y * W + x)] = 1; todo.push_back(y * W + x); }
                }
            }
            return all;
        };
        for (int i = 0; i < W * H; i++) if (!been[size_t(i)] && black[size_t(i)] >= 240) {
            const auto all = spread(i, [&](int k) { return black[size_t(k)] >= 240; });
            if (all.size() >= 5) for (int k : all) night[size_t(k)] = 1;
        }
        {
            int dim = 0, there = 0, shut = 0;
            for (int i = 0; i < W * H; i++) { dim += night[size_t(i)]; there += cells[size_t(i)].in; shut += cells[size_t(i)].in && input.cells[size_t(i / W * input.w + i % W)].closed; }
            indoors = dim * 100 > there * 6; natural = (!indoors || input.rocky) && shut * 100 > there * 12;
            // Green wherever one walks: a landscape as well, even where its rocks are marked like the walls of a house.
            int green = 0, open = 0;
            for (int i = 0; i < W * H; i++) if (cells[size_t(i)].walk && cells[size_t(i)].in && !cells[size_t(i)].object) {
                int r = 0, g = 0, b = 0;
                for (int e = 0; e < 256; e += 7) { const int k = look(i % W * PX + e % 16, i / W * PX + e / 16), c = k < 0 ? 0 : colors[k]; r += c & 31; g += c >> 5 & 31; b += c >> 10 & 31; }
                open++; green += (g * 100 > r * 96 && g * 10 > b * 13) || std::min(r, std::min(g, b)) > 37 * 20;      // or snow
            }
            wild = !indoors && open > 20 && green * 100 > open * (natural ? 20 : there > 512 ? 32 : 55);       // a small garden is none
            // Its terraces are drawn in one picture with their cliffs; pulled apart they only leave gaps.
            int paint[8] = {}, all = 0;             // palettes of the ground, which the edges of cliffs share
            if (wild && !natural) for (auto& c : cells) if (c.walk) for (int q = 0; q < 4; q++) if (filled(c.b[q]) == 64) { paint[c.b[q] >> 10 & 7]++; all++; }
            if (wild) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                Cell& c = at(x, y);
                c.plane = 1; c.ramp = false;
                // Cliffs are part of the second layer, foliage and rocks lie before it on the first.
                bool still = false, front = false, over = false;
                for (int q = 0; q < 4; q++) {
                    uint8_t& p = out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))];
                    if ((p & 2) && (c.b[q] & 0x2000) && filled(c.b[q]) == 64) { p = uint8_t(p & ~2); c.ground = true; }
                    if ((p & 1) && (c.a[q] & 0x2000) && filled(c.b[q]) == 64 && paint[c.a[q] >> 10 & 7] * 100 > all * 8 && all > 0) { p = uint8_t(p & ~1); c.ground = true; }
                    still |= p != 0; front |= (p & 1) != 0; over |= ((p & 1) && (c.a[q] & 0x2000)) || ((p & 2) && (c.b[q] & 0x2000));
                }
                if (!still) flat(x, y); else if (front) c.over = over;
            }
            natural |= wild;
        }
        // A glow from below, evenly bright and never walked on, is a pit: it lies flat, and so do its edges.
        {
            std::array<int, 128> glow{};
            std::vector<int> pit;
            for (int i = 0; i < W * H; i++) if (cells[size_t(i)].in && cells[size_t(i)].wall) {
                int low = 99, sum = 0, part[128] = {};
                for (int e = 0; e < 256; e += 3) { const int k = look(i % W * PX + e % 16, i / W * PX + e / 16), c = k < 0 ? 0 : colors[k], v = (c & 31) + (c >> 5 & 31) + (c >> 10 & 31); low = std::min(low, v); sum += v; if (k >= 0) part[k]++; }
                if (low < 74) continue;
                pit.push_back(i);
                for (int k = 0; k < 128; k++) glow[size_t(k)] += part[k];
            }
            if (pit.size() >= 6) {
                for (int k : pit) flat(k % W, k / W);
                for (int pass = 0; pass < 2; pass++) {
                    std::vector<int> more;
                    for (int i = 0; i < W * H; i++) if (cells[size_t(i)].object && cells[size_t(i)].wall) {
                        int lit = 0;
                        for (int e = 0; e < 256; e++) { const int k = look(i % W * PX + e % 16, i / W * PX + e / 16); lit += k >= 0 && glow[size_t(k)] > 0; }
                        bool beside = false;
                        for (int d = 0; d < 9; d++) { const int x = i % W + d % 3 - 1, y = i / W + d / 3 - 1; beside |= in(x, y) && at(x, y).wall && at(x, y).in && !at(x, y).object && !night[size_t(y * W + x)]; }
                        if (beside && lit > 26) more.push_back(i);
                    }
                    for (int k : more) flat(k % W, k / W);
                }
            }
        }
        // The floor goes on below a cut-out, even where nobody can stand.
        if (indoors) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            Cell& c = at(x, y);
            if (!c.object || !c.wall) continue;
            auto toneAt = [&](const Cell& o) { std::array<int, 3> t{0, 0, 0}; for (int q = 0; q < 4; q++) { const uint32_t k = tone[o.b[q] & 0x1FFF]; t[0] += int(k >> 16 & 255); t[1] += int(k >> 8 & 255); t[2] += int(k & 255); } return t; };
            bool floor = false;
            for (int d = 0; d < 3 && !floor; d++) {
                const int i = x + (d == 0) - (d == 1), j = y + (d == 2);
                if (!in(i, j) || !at(i, j).walk || !at(i, j).in || at(i, j).b[0] >> 10 != c.b[0] >> 10) continue;
                const auto a = toneAt(at(i, j)), b = toneAt(c);
                floor = std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) < 160;
            }
            if (floor) for (int q = 0; q < 4; q++) {
                uint8_t& p = out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))];
                int cover = 0;
                for (int k = 0; k < 4; k++) cover += filled(c.a[k]);
                if (cover > 0 && cover < 250 && (p & 2) && filled(c.b[q]) == 64 && !(c.b[q] & 0x2000)) { p = uint8_t(p & ~2); if (filled(c.a[q])) p |= 1; c.ground = true; c.holes = true; }
            }
        }
        auto dark = [&](int x, int y) { return !in(x, y) || night[size_t(y * W + x)] || black[size_t(y * W + x)] >= 235 || !at(x, y).in; };
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (indoors && night[size_t(y * W + x)]) flat(x, y);
        // The edge of a room against it: above a wall it is the top of that wall, anywhere else a line on the ground.
        std::vector<int> above(size_t(W * H), 0);       // rows above the wall itself
        for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) {
            const Cell& c = at(x, y);
            const int n = black[size_t(y * W + x)];
            if (!indoors || !c.object || n < 20) continue;
            bool beside = false;
            for (int d = 0; d < 9; d++) beside |= d != 4 && dark(x + d % 3 - 1, y + d / 3 - 1);
            const bool top = in(x, y + 1) && at(x, y + 1).object && at(x, y + 1).wall && c.wall && above[size_t((y + 1) * W + x)] < 2;
            if (n >= 90 && top) above[size_t(y * W + x)] = above[size_t((y + 1) * W + x)] + 1;
            bool arch = c.walk;                      // over a way through a wall
            for (int side = -1; side <= 1 && arch; side += 2) {
                bool wall = false;
                for (int i = 1; i <= 3 && !wall; i++) wall = in(x + side * i, y) && at(x + side * i, y).object && at(x + side * i, y).wall && black[size_t(y * W + x + side * i)] < 160;
                arch = wall;
            }
            if (beside && !top && !arch && (c.walk || n >= 90)) flat(x, y);
        }

        // The long wall at the side of a room runs away from the eye, so it is not as tall as it is drawn.
        if (indoors) {
            std::vector<int> foot(size_t(W * H), 0);        // rows of wall that end here
            for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) if (at(x, y).object && at(x, y).wall && (y + 1 >= H || !at(x, y + 1).object || !at(x, y + 1).wall)) {
                int n = 0;
                while (y - n >= 0 && at(x, y - n).object && at(x, y - n).wall) n++;
                foot[size_t(y * W + x)] = n;
            }
            for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (foot[size_t(y * W + x)] >= 7) {
                int wide = 1;
                for (int d = -1; d <= 1; d += 2) for (int i = x + d, j = y; i >= 0 && i < W; i += d) {
                    int next = -1;                  // a crate or a pillar before it moves the foot by a row
                    for (int k : {j, j - 1, j + 1}) if (next < 0 && in(i, k) && foot[size_t(k * W + i)] >= 4) next = k;
                    if (next < 0) break;
                    j = next; wide++;
                }
                if (wide < 3) for (int k = 0; k < foot[size_t(y * W + x)]; k++) flat(x, y - k);
            }
        }

        // Rock and water outside: closed ground, drawn on the same layer as the floor, with open floor behind it. The
        // trunks of a wood are closed in the same way, but behind them there is only their own foliage.
        std::fill(been.begin(), been.end(), 0);
        auto rock = [&](int k) {
            const Cell& c = cells[size_t(k)];
            if (!c.wall || c.over || !c.in) return false;
            for (int q = 0; q < 4; q++) if (std::max(filled(c.a[q]), filled(c.b[q])) < 64) return false;
            return true;
        };
        for (int i = 0; i < W * H; i++) if (!been[size_t(i)] && rock(i) && (!indoors || input.rocky) && (wild || input.cells[size_t(i / W * input.w + i % W)].closed)) {
            const auto all = spread(i, rock);
            int shut = 0, tops = 0, leaves = 0, steps = 0;
            for (int k : all) {
                shut += input.cells[size_t(k / W * input.w + k % W)].closed;
                if (k < W) { tops++; continue; }
                if (rock(k - W)) continue;
                tops++;
                const Cell& n = cells[size_t(k - W)];
                bool front = false;                 // foliage of its own, not of a tree that stands before it
                for (int q = 0; q < 4; q++) front |= (n.a[q] & 0x2000) && filled(n.a[q]);
                leaves += n.over && front;
                // Between a higher and a lower floor it is the wall that holds the higher one up.
                int y = k / W;
                while (y < H && at(k % W, y).wall) y++;
                steps += n.walk && !n.ramp && y < H && at(k % W, y).walk && (at(k % W, y).ramp || at(k % W, y).plane < n.plane);
            }
            if (int(all.size()) >= (natural ? 5 : 8) && (wild || shut * 2 > int(all.size())) && leaves * 2 < tops && steps * 4 < tops) for (int k : all) flat(k % W, k / W);
        }

        // Single blocks at its edge belong to it.
        auto edges = [&](bool late) {
        if (natural) for (int pass = 0; pass < 4; pass++) {
            std::vector<int> more;
            for (int k = 0; k < W * H; k++) if (cells[size_t(k)].object && rock(k) && !(late && input.cells[size_t(k / W * input.w + k % W)].closed)) for (int d = 0; d < 4; d++) {
                const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                if (in(x, y) && at(x, y).in && at(x, y).wall && !at(x, y).object && !(pool[size_t(y * W + x)]) && sheetOf[size_t(y * W + x)] < 0) { more.push_back(k); break; }
            }
            for (int k : more) flat(k % W, k / W);
        }
        };
        edges(false);

        // A large roof of leaves lies above the ground as one sheet, as high as the trunks below it are tall.
        std::fill(been.begin(), been.end(), 0);
        auto leaf = [&](int k) { const Cell& c = cells[size_t(k)]; return c.object && c.over; };
        // Narrow strips along rock are part of its picture, such as ladders and the corner of a cliff.
        auto stony = [&](int x, int y) { return in(x, y) && at(x, y).in && at(x, y).wall && !at(x, y).object; };
        auto strips = [&](int wide, int tall, bool both, auto&& mine) {
            std::vector<uint8_t> strip(size_t(W * H), 0);
            for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (mine(x, y)) {
                int e = x;
                while (mine(e, y)) e++;
                const bool l = stony(x - 1, y), r = stony(e, y);
                if (e - x <= wide && (both ? l && r : l || r)) for (int k = x; k < e; k++) strip[size_t(y * W + k)] = 1;
                x = e;
            }
            for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) if (strip[size_t(y * W + x)]) {
                int e = y;
                while (e < H && strip[size_t(e * W + x)]) e++;
                if (e - y >= tall) for (int k = y; k < e; k++) flat(x, k);
                y = e;
            }
        };
        if (wild) strips(2, 3, true, [&](int x, int y) { return in(x, y) && leaf(y * W + x); });
        for (int i = 0; i < W * H; i++) if (!been[size_t(i)] && leaf(i)) {
            const auto all = spread(i, leaf);
            int x0 = W, x1 = 0, y0 = H, y1 = 0, shut = 0;
            for (int k : all) { x0 = std::min(x0, k % W); x1 = std::max(x1, k % W); y0 = std::min(y0, k / W); y1 = std::max(y1, k / W); shut += input.cells[size_t(k / W * input.w + k % W)].closed; }
            std::vector<int> tall;
            for (int k : all) {
                int n = 0;
                for (int y = k / W + 1; in(k % W, y) && at(k % W, y).object && !at(k % W, y).over && n < 6; y++) n++;
                if (n) tall.push_back(n);
            }
            // Cliffs can cover people too. Foliage has ragged edges with something else below them, a cliff has not.
            if (wild) {
                int torn = 0;
                for (int k : all) {
                    const Cell& c = cells[size_t(k)];
                    bool open = false;
                    for (int q = 0; q < 4; q++) open |= (c.a[q] & 0x2000 && filled(c.a[q]) % 64) || (c.b[q] & 0x2000 && filled(c.b[q]) % 64);
                    torn += open;
                }
                if (torn * 100 < int(all.size()) * 14) { for (int k : all) flat(k % W, k / W); continue; }
            }
            if (wild && x1 - x0 <= 2 && y1 - y0 >= (x1 - x0 + 1) * 2 + 1) { for (int k : all) flat(k % W, k / W); continue; }       // a ladder
            // Edges of rock have ragged pieces too, but rock on all sides.
            if (wild && all.size() < 60) {
                int rim = 0, stone = 0;
                for (int k : all) for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (!in(x, y) || !at(x, y).in || leaf(y * W + x)) continue;
                    rim++; stone += at(x, y).wall && !at(x, y).object;
                }
                if (stone * 100 >= rim * (shut * 3 < int(all.size()) ? 38 : 60)) { for (int k : all) flat(k % W, k / W); continue; }
            }
            // A single tree stands on its trunk; without one, or in a wood, it is seen from above.
            const bool alone = all.size() < 30 || (x1 - x0 < 6 && y1 - y0 < 6);
            int house = 0;                              // cells that go on into something upright, like the eaves of a roof
            for (int k : all) for (int side = -1; side <= 1; side += 2) {
                const int x = k % W + side;
                if (in(x, k / W) && at(x, k / W).object && !at(x, k / W).over) { house++; break; }
            }
            // Edges of rock and the straight planks of a bridge also cover people at times. They stay where they are drawn.
            if (natural && house * 3 < int(all.size()) && ((tall.empty() && (all.size() < 10 || x1 - x0 <= 1)) || (y1 - y0 <= 4 && x1 - x0 >= 3 && int(all.size()) * 100 >= (x1 - x0 + 1) * (y1 - y0 + 1) * 70 && tall.size() * 4 < all.size()))) { for (int k : all) flat(k % W, k / W); continue; }
            if (all.size() < 6 || (shut * 3 < int(all.size()) && !wild) || (alone && (!natural || tall.size() >= 2 || house * 3 >= int(all.size())))) continue;
            Sheet s;
            s.cells = all; s.high = 32;
            if (tall.size() >= 4) { std::nth_element(tall.begin(), tall.begin() + long(tall.size() / 2), tall.end()); s.high = float(std::max(2, std::min(4, tall[tall.size() / 2])) * PX); }
            for (int k : all) sheetOf[size_t(k)] = int(sheets.size());
            sheets.push_back(s);
        }
        edges(true);
        // Scraps in the middle of rock or water are part of that picture, not things of their own.
        if (wild) {
            strips(4, 2, false, [&](int x, int y) { return in(x, y) && at(x, y).object && sheetOf[size_t(y * W + x)] < 0; });
            std::fill(been.begin(), been.end(), 0);
            auto loose = [&](int k) { return cells[size_t(k)].object && sheetOf[size_t(k)] < 0; };
            for (int i = 0; i < W * H; i++) if (!been[size_t(i)] && loose(i)) {
                const auto all = spread(i, loose);
                if (all.size() > 60) continue;
                int rim = 0, stone = 0, y0 = H, y1 = 0, shut = 0;
                for (int k : all) { y0 = std::min(y0, k / W); y1 = std::max(y1, k / W); shut += input.cells[size_t(k / W * input.w + k % W)].closed; }
                for (int k : all) for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (!in(x, y) || !at(x, y).in || loose(y * W + x)) continue;
                    rim++; stone += (at(x, y).wall && !at(x, y).object) || sheetOf[size_t(y * W + x)] >= 0;
                }
                if (stone * 100 >= rim * (y1 - y0 >= 5 ? 30 : 45) || (y1 - y0 >= 5 && shut * 3 > int(all.size()) * 2)) for (int k : all) flat(k % W, k / W);
            }
        }
        for (auto& s : sheets) for (int k : s.cells) {
            Cell& c = cells[size_t(k)];
            // Only the layer in front is foliage; what is under it stays below.
            c.object = c.over = c.holes = false; c.ground = true;
            for (int q = 0; q < 4; q++) {
                const size_t t = size_t((k / W * 2 + q / 2) * 128 + k % W * 2 + (q & 1));
                uint8_t p = 0;
                if (c.a[q] & 0x2000) p |= 1;
                if ((c.b[q] & 0x2000) && !(p && filled(c.b[q]) == 64 && filled(c.a[q]) % 64)) p |= 2;      // open leaves before the full ground
                out->part[t] = uint8_t(out->part[t] & p);
            }
        }
    }

    // In such rooms the gates can be opened, so their bars count as floor. A narrow piece between two walls that is no
    // floor anywhere else is part of the wall, and so is a gap in the stones above.
    if (indoors && input.dusk) for (int y = 1; y < H; y++) for (int x = 1; x + 1 < W; x++) {
        const Cell& c = at(x, y);
        if (c.object || !c.walk || !c.in || !at(x - 1, y).object) continue;
        int to = x;
        while (to < W && to - x < 6 && !at(to, y).object && at(to, y).walk) to++;
        if (to >= W || to - x > 5 || !at(to, y).object) continue;
        bool rare = true;
        for (int i = x; i < to; i++) { const size_t n = size_t(y * W + i); rare &= chipA[n] >= 0 && walked[0][size_t(chipA[n])] <= 4 && !night[n]; }
        rare |= to - x == 1 && in(x, y + 1) && at(x, y + 1).object;       // a single dark stone in the row on top
        if (rare) for (int i = x; i < to; i++) {
            Cell& o = at(i, y);
            for (int q = 0; q < 4; q++) out->part[size_t((y * 2 + q / 2) * 128 + i * 2 + (q & 1))] |= uint8_t((filled(o.a[q]) ? 1 : 0) | (filled(o.b[q]) ? 2 : 0));
            o.object = true; o.door = true; o.over = false; o.color = at(x - 1, y).color;
        }
        x = to - 1;
    }

    // A doorway one can walk into belongs to its wall: the same colours, wall above and on both sides, and
    // a piece of the picture that is not used as floor elsewhere.
    for (int y = 1; y < H; y++) for (int x = 1; x + 1 < W; x++) {
        Cell& c = at(x, y);
        const size_t n = size_t(y * W + x);
        if (c.object || !c.walk || !at(x, y - 1).object) continue;
        const int color = at(x, y - 1).color;
        auto side = [&](int d) {
            for (int i = 1; i <= 3 && in(x + d * i, y); i++) { const Cell& o = at(x + d * i, y); if (o.object && !o.door) return o.wall && o.color == color; }
            return false;
        };
        if (!side(-1) || !side(1)) continue;
        bool mine = false;
        for (int l = 0; l < 2; l++) {
            const int chip = l ? chipB[n] : chipA[n];
            if (chip < 0 || used[l][size_t(chip)] > 4) continue;
            for (int q = 0; q < 4; q++) {
                const uint16_t w = l ? c.b[q] : c.a[q];
                if (!filled(w) || (w >> 10 & 7) != color) continue;
                out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))] |= uint8_t(1 << l);
                mine = true;
            }
        }
        if (mine) { c.object = c.door = true; c.color = color; c.over = false; }
    }

    // ---- how high the ground is: a higher floor lies as high as the wall below it is tall ----
    std::vector<int> group(size_t(W * H), -1);
    int lowest = 99, highest = 0;
    for (auto& c : cells) if (c.in && c.walk && !c.ramp) { lowest = std::min(lowest, c.plane); highest = std::max(highest, c.plane); }
    for (int plane = lowest; plane <= highest; plane++) {
        std::vector<float> heights;                 // of the groups that show a wall
        std::vector<int> unsure;
        for (int i = 0; i < W * H; i++) {
            Cell& s = cells[size_t(i)];
            if (group[size_t(i)] >= 0 || !s.walk || s.ramp || s.plane != plane) continue;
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
                    if (group[size_t(j)] >= 0 || !c.walk || c.ramp || c.plane != plane) continue;
                    group[size_t(j)] = i; todo.push_back(j);
                }
            }
            float level = 0;
            if (plane > lowest) {
                std::vector<float> tall;
                for (int k : all) {
                    int x = k % W, y = k / W + 1, n = 0;
                    while (in(x, y) && at(x, y).wall && n < 8) { y++; n++; }
                    if (n > 0 && n < 8 && in(x, y) && at(x, y).walk && (at(x, y).ramp || at(x, y).plane < plane)) tall.push_back(float(std::min(6, n) * PX) + at(x, y).level);
                }
                if (!tall.empty()) { std::nth_element(tall.begin(), tall.begin() + long(tall.size() / 2), tall.end()); level = tall[tall.size() / 2]; heights.push_back(level); }
                else unsure.insert(unsure.end(), all.begin(), all.end());
            }
            for (int k : all) { cells[size_t(k)].level = level; cells[size_t(k)].fixed = true; }
        }
        if (!heights.empty()) {                     // the same floor elsewhere is probably as high
            std::nth_element(heights.begin(), heights.begin() + long(heights.size() / 2), heights.end());
            for (int k : unsure) cells[size_t(k)].level = heights[heights.size() / 2];
        }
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
    // ---- blocks that hold both a thing and the ground around it ----
    // The game closes whole blocks of 16 x 16. Where the ground's own picture runs on into a closed block, those
    // pixels stay on the ground, and only the rest stands. soil: per pixel, bit 0/1: that layer's pixel is ground.
    auto standing = [&](int x, int y) {             // what is left of a block, after some of it turned out to be ground
        Cell& c = at(x, y);
        int pixels = 0, votes[8] = {};
        for (int q = 0; q < 4; q++) {
            const size_t t = size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1));
            int left = 0;
            bool layer[2] = {false, false};
            for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) {
                const int px = x * PX + (q & 1) * 8 + i, py = y * PX + q / 2 * 8 + j, gone = soil[size_t(py * 1024 + px)];
                bool on = false;
                for (int l = 0; l < 2; l++) if ((out->part[t] >> l & 1) && color(px, py, l) >= 0) {
                    if (gone >> l & 1) { c.ground = true; continue; }
                    on = layer[l] = true; votes[out->words[t * 2 + size_t(l)] >> 10 & 7]++;
                }
                left += on;
            }
            for (int l = 0; l < 2; l++) if (!layer[l] && (out->part[t] >> l & 1)) out->part[t] = uint8_t(out->part[t] & ~(1 << l));
            pixels += left;
        }
        c.object = pixels > 0;
        c.holes = c.object && pixels < 250;
        if (c.object) c.color = int(std::max_element(votes, votes + 8) - votes); else { c.over = c.door = false; }
    };
    if (input.mixed) {
        // While the screen is still dark every colour looks alike, and nothing can be said.
        // A block below higher ground is its wall; the ground at its upper edge belongs up there.
        std::vector<uint8_t> may(size_t(W * H), 0);
        for (int x = 0; x < W; x++) {
            float above = -1000;
            for (int y = 0; y < H; y++) {
                Cell& c = at(x, y);
                if (c.walk) above = c.level;
                // What has an outline of its own already, drawn over the ground as a cut-out, needs no other.
                bool full = c.object;
                for (int q = 0; q < 4 && full; q++) {
                    const int p = out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))];
                    full = ((p & 1) && filled(c.a[q]) == 64) || ((p & 2) && filled(c.b[q]) == 64);
                }
                may[size_t(y * W + x)] = lit && !indoors && full && c.wall && !c.door && above <= c.level + 4;
            }
        }
        std::vector<int8_t> image(size_t(W * PX) * size_t(H * PX));
        for (int py = 0; py < H * PX; py++) for (int px = 0; px < W * PX; px++) image[size_t(py * W * PX + px)] = int8_t(look(px, py));
        auto shown = [&](int px, int py) { return int(image[size_t(py * W * PX + px)]); };
        // Which colours is the open floor made of, near each block?
        std::vector<std::vector<std::pair<int, float>>> made(size_t(W * H));
        std::vector<std::array<uint64_t, 2>> has(size_t(W * H), std::array<uint64_t, 2>{0, 0});       // those that are no rare speck
        auto holds = [](const std::array<uint64_t, 2>& m, int k) { return k >= 0 && (m[size_t(k >> 6)] >> (k & 63) & 1); };
        auto openFloor = [&](int x, int y) { const Cell& c = at(x, y); return c.walk && c.in && !c.object; };
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (openFloor(x, y)) {
            const size_t n = size_t(y * W + x);
            int count[128] = {};
            for (int j = 0; j < PX; j++) for (int i = 0; i < PX; i++) { const int k = shown(x * PX + i, y * PX + j); if (k >= 0) count[k]++; }
            for (int k = 0; k < 128; k++) if (count[k]) { made[n].push_back({k, float(count[k]) / 256.f}); if (count[k] > 3) has[n][size_t(k >> 6)] |= uint64_t(1) << (k & 63); }
        }
        // Floors that are used often are plain ones; a block with half a root on it must not teach us its colours.
        auto plain = [&](int x, int y) {
            const size_t n = size_t(y * W + x);
            return openFloor(x, y) && ((chipA[n] >= 0 && filled(at(x, y).a[0]) == 64 && walked[0][size_t(chipA[n])] >= 4) || (chipB[n] >= 0 && walked[1][size_t(chipB[n])] >= 4));
        };
        std::vector<uint8_t> earth(1024 * 1024, 0);  // 1: a floor colour among floor colours
        std::vector<std::vector<int>> near(size_t(W * H));
        std::vector<std::array<uint64_t, 2>> around(size_t(W * H), std::array<uint64_t, 2>{0, 0});
        std::vector<int> work;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (may[size_t(y * W + x)]) work.push_back(y * W + x);
        for (int k : work) {
            const int x = k % W, y = k / W;
            for (int reach = 2; reach <= 6 && near[size_t(k)].empty(); reach += 2)
                for (int j = std::max(0, y - reach); j <= std::min(H - 1, y + reach); j++) for (int i = std::max(0, x - reach); i <= std::min(W - 1, x + reach); i++)
                    if (plain(i, j)) near[size_t(k)].push_back(j * W + i);
            if (near[size_t(k)].empty()) continue;
            std::array<uint64_t, 2>& known = around[size_t(k)];
            for (int f : near[size_t(k)]) for (size_t h = 0; h < 2; h++) known[h] |= has[size_t(f)][h];
            uint8_t yes[24][24] = {};
            for (int j = -4; j < 20; j++) for (int i = -4; i < 20; i++) {
                const int px = x * PX + i, py = y * PX + j;
                if (px < 0 || py < 0 || px >= W * PX || py >= H * PX) { yes[j + 4][i + 4] = 2; continue; }
                yes[j + 4][i + 4] = holds(known, shown(px, py));
            }
            uint8_t some[24][24] = {}, of[24][24] = {};     // counts along five pixels of a row
            for (int j = 2; j < 22; j++) for (int i = 4; i < 20; i++) for (int a = -2; a <= 2; a++) { const int t = yes[j][i + a]; some[j][i] = uint8_t(some[j][i] + (t == 1)); of[j][i] = uint8_t(of[j][i] + (t < 2)); }
            for (int j = 4; j < 20; j++) for (int i = 4; i < 20; i++) if (yes[j][i] == 1) {
                int n = 0, m = 0;                   // a single such pixel inside a thing is still the thing
                for (int b = -2; b <= 2; b++) { n += some[j + b][i]; m += of[j + b][i]; }
                if (n * 100 >= m * 64) earth[size_t((y * PX + j - 4) * 1024 + x * PX + i - 4)] = 1;
            }
        }
        // From the open floor inwards; each stretch has to look like some floor nearby, not only share its colours.
        std::vector<uint8_t> been(1024 * 1024, 0);
        std::vector<int> touched;
        for (int k : work) {
            const int x = k % W, y = k / W;
            for (int e = 0; e < 64; e++) {
                const int s = e % 16, side = e / 16;
                const int px = x * PX + (side == 0 ? 0 : side == 1 ? 15 : s), py = y * PX + (side == 2 ? 0 : side == 3 ? 15 : s);
                const int nx = x - (side == 0) + (side == 1), ny = y - (side == 2) + (side == 3);
                if (!in(nx, ny) || !openFloor(nx, ny) || std::fabs(at(nx, ny).level - at(x, y).level) > 4) continue;
                const size_t p0 = size_t(py * 1024 + px);
                if (!earth[p0] || been[p0]) continue;
                std::vector<int> todo{int(p0)}, all;
                been[p0] = 1;
                while (!todo.empty()) {
                    const int p = todo.back(); todo.pop_back(); all.push_back(p);
                    for (int d = 0; d < 4; d++) {
                        const int i = p % 1024 + (d == 0) - (d == 1), j = p / 1024 + (d == 2) - (d == 3);
                        if (i < 0 || j < 0 || i >= W * PX || j >= H * PX) continue;
                        const size_t n = size_t(j * 1024 + i);
                        if (earth[n] && !been[n] && may[size_t((j / PX) * W + i / PX)]) { been[n] = 1; todo.push_back(int(n)); }
                    }
                }
                int tones[128] = {};
                for (int p : all) { const int t = shown(p % 1024, p / 1024); if (t >= 0) tones[t]++; }
                float best = 0;
                for (int f : near[size_t(k)]) {
                    float like = 0;
                    for (auto& m : made[size_t(f)]) like += std::min(m.second, float(tones[m.first]) / float(all.size()));
                    best = std::max(best, like);
                }
                if (all.size() >= 24 && best < 0.62f) continue;
                for (int p : all) {
                    const int i = p % 1024, j = p / 1024;
                    const size_t t = size_t((j >> 3) * 128 + (i >> 3));
                    soil[size_t(p)] = out->part[t];
                    touched.push_back((j / PX) * W + i / PX);
                }
            }
        }
        // Right at the outline the ground thins out: up to three more pixels of its colours.
        for (int pass = 0; pass < 3; pass++) {
            std::vector<int> more;
            std::sort(touched.begin(), touched.end());
            touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
            for (int k : touched) for (int e = 0; e < 256; e++) {
                const int px = k % W * PX + e % 16, py = k / W * PX + e / 16;
                if (soil[size_t(py * 1024 + px)]) continue;
                bool beside = false;
                for (int d = 0; d < 4; d++) {
                    const int i = px + (d == 0) - (d == 1), j = py + (d == 2) - (d == 3);
                    beside |= i >= 0 && j >= 0 && i < W * PX && j < H * PX && soil[size_t(j * 1024 + i)];
                }
                if (!beside) continue;
                const bool ground = holds(around[size_t(k)], shown(px, py));
                if (ground) more.push_back(py * 1024 + px);
            }
            for (int p : more) soil[size_t(p)] = out->part[size_t((p / 1024 >> 3) * 128 + (p % 1024 >> 3))];
        }
        // Leftover specks of a few pixels lie on the ground as well.
        std::sort(touched.begin(), touched.end());
        touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
        std::fill(been.begin(), been.end(), 0);
        auto stands = [&](int px, int py) {
            const size_t t = size_t((py >> 3) * 128 + (px >> 3)), p = size_t(py * 1024 + px);
            for (int l = 0; l < 2; l++) if ((out->part[t] >> l & 1) && !(soil[p] >> l & 1) && color(px, py, l) >= 0) return true;
            return false;
        };
        for (int k : touched) for (int e = 0; e < 256; e++) {
            const int px = k % W * PX + e % 16, py = k / W * PX + e / 16;
            if (been[size_t(py * 1024 + px)] || !stands(px, py)) continue;
            std::vector<int> todo{py * 1024 + px}, all;
            been[size_t(py * 1024 + px)] = 1;
            while (!todo.empty()) {
                const int p = todo.back(); todo.pop_back(); all.push_back(p);
                for (int d = 0; d < 4; d++) {
                    const int i = p % 1024 + (d == 0) - (d == 1), j = p / 1024 + (d == 2) - (d == 3);
                    if (i < 0 || j < 0 || i >= W * PX || j >= H * PX || been[size_t(j * 1024 + i)] || !stands(i, j)) continue;
                    been[size_t(j * 1024 + i)] = 1; todo.push_back(j * 1024 + i);
                }
            }
            if (all.size() < 40) for (int p : all) {
                const int n = (p / 1024 / PX) * W + p % 1024 / PX;
                if (may[size_t(n)]) soil[size_t(p)] = out->part[size_t((p / 1024 >> 3) * 128 + (p % 1024 >> 3))];
            }
        }
        for (int k : touched) standing(k % W, k / W);

        // A closed block whose picture runs on into blocks one can walk over is part of something that lies on the
        // ground, such as a root or a crack: it lies there too.
        std::vector<uint8_t> seen(size_t(W * H), 0);
        for (int k0 : work) if (!seen[size_t(k0)] && cells[size_t(k0)].object) {
            std::vector<int> todo{k0}, all;
            seen[size_t(k0)] = 1;
            bool only = true;
            int rim = 0, on = 0, over = 0;
            while (!todo.empty()) {
                const int k = todo.back(); todo.pop_back(); all.push_back(k);
                const int x = k % W, y = k / W;
                only &= may[size_t(k)] != 0;
                over += at(x, y).over;
                for (int d = 0; d < 4; d++) {
                    const int dx = (d == 0) - (d == 1), dy = (d == 2) - (d == 3), i = x + dx, j = y + dy;
                    if (!in(i, j)) continue;
                    if (at(i, j).object) { if (!seen[size_t(j * W + i)]) { seen[size_t(j * W + i)] = 1; todo.push_back(j * W + i); } continue; }
                    if (!openFloor(i, j) && !(natural && at(i, j).in)) continue;
                    for (int e = 0; e < PX; e++) {
                        const int px = x * PX + (dx > 0 ? 15 : dx < 0 ? 0 : e), py = y * PX + (dy > 0 ? 15 : dy < 0 ? 0 : e);
                        if (!stands(px, py)) continue;
                        rim++;
                        const int mine = shown(px, py), next = shown(px + dx, py + dy);
                        if (next < 0 || mine < 0) continue;
                        const bool ground = holds(around[size_t(k)], next);      // the floor's colour, not the thing's
                        const int one = colors[mine], two = colors[next];
                        const int far = std::abs((one & 31) - (two & 31)) + std::abs((one >> 5 & 31) - (two >> 5 & 31)) + std::abs((one >> 10 & 31) - (two >> 10 & 31));
                        on += !ground && far <= 14;
                    }
                }
            }
            if (!only || over * 3 > int(all.size()) || all.size() > 40 || rim < 6 || on * 100 < rim * 30) continue;
            for (int k : all) {
                Cell& c = cells[size_t(k)];
                for (int q = 0; q < 4; q++) out->part[size_t((k / W * 2 + q / 2) * 128 + k % W * 2 + (q & 1))] = 0;
                c.object = c.holes = c.over = false; c.ground = true;
            }
        }
    }
    // ---- pools and pits: a wall between a floor and water, with the same floor again on the other side, goes down ----
    struct Pit { std::vector<int> cells; int rows = 0; float rim = 0; int art = -1; };
    std::vector<Pit> pits;
    {
        std::vector<uint8_t> visited(size_t(W * H), 0);
        for (int i = 0; i < W * H; i++) if (cells[size_t(i)].low && !visited[size_t(i)]) {
            Pit pit;
            std::vector<int> todo{i};
            visited[size_t(i)] = 1;
            while (!todo.empty()) {
                const int k = todo.back(); todo.pop_back(); pit.cells.push_back(k);
                for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (in(x, y) && at(x, y).low && !visited[size_t(y * W + x)]) { visited[size_t(y * W + x)] = 1; todo.push_back(y * W + x); }
                }
            }
            struct Side { int x, y, rows; };
            std::vector<Side> down;
            std::vector<float> rims;
            int up = 0;
            for (int k : pit.cells) {
                const int x = k % W, y = k / W;
                if (y == 0 || at(x, y - 1).low) continue;
                int n = 0;
                while (y - 1 - n >= 0 && n < 9 && at(x, y - 1 - n).wall && at(x, y - 1 - n).in && !at(x, y - 1 - n).low && !at(x, y - 1 - n).over && !at(x, y - 1 - n).holes) n++;
                if (n == 0 || n == 9 || y - 1 - n < 0 || !at(x, y - 1 - n).walk) { up += n > 0; continue; }
                const float north = at(x, y - 1 - n).level;
                int s = y;
                while (s < H && at(x, s).low) s++;
                const float south = s < H && at(x, s).walk ? at(x, s).level : north;
                if (north > south + 4) { up++; continue; }       // the floor behind is higher: a wall that stands in the water
                down.push_back({x, y, n}); rims.push_back(north);
            }
            if (down.empty() || int(down.size()) < up) continue;
            std::vector<int> rows;
            for (auto& d : down) rows.push_back(d.rows);
            std::nth_element(rows.begin(), rows.begin() + long(rows.size() / 2), rows.end());
            std::nth_element(rims.begin(), rims.begin() + long(rims.size() / 2), rims.end());
            pit.rows = rows[rows.size() / 2]; pit.rim = rims[rims.size() / 2];
            for (int k : pit.cells) { Cell& c = cells[size_t(k)]; c.level = pit.rim - float(pit.rows * PX); c.rim = pit.rim; }
            for (auto& d : down) for (int k = 1; k <= d.rows; k++) {
                Cell& c = at(d.x, d.y - k);
                c.inner = true; c.object = false; c.ground = true; c.rim = pit.rim; c.level = pit.rim; c.edge = d.y - d.rows;
                for (int q = 0; q < 4; q++) out->part[size_t(((d.y - k) * 2 + q / 2) * 128 + d.x * 2 + (q & 1))] = 0;
                if (k == d.rows && pit.art < 0) pit.art = (d.y - d.rows) * W + d.x;
            }
            pits.push_back(pit);
        }
    }
    // ---- beds ----
    // Seen from above, not from the front: posts above and below, straight sides, and a full middle. It becomes a
    // low body: the foot end stands, what is behind it lies on top, and the head end stands at the back.
    struct Bed { int l, left, right, top, head, foot, bottom; float z; bool table = false, solid = false; };     // a table has no head end, and legs
    std::vector<Bed> beds;
    std::vector<uint8_t> bedCell(size_t(W * H), 0);
    {
        std::vector<uint8_t> been(1024 * 1024, 0);
        // Of some beds the middle is on the second layer, between the two sides on the first.
        std::vector<uint8_t> filling(size_t(W * H), 0);
        auto blankA = [&](const Cell& c) { for (int q = 0; q < 4; q++) if (filled(c.a[q])) return false; return true; };
        if (input.mixed) for (int y = 0; y < H; y++) for (int x = 1; x + 1 < W; x++) {
            const Cell& c = at(x, y);
            filling[size_t(y * W + x)] = c.object && c.wall && blankA(c) && !blankA(at(x - 1, y)) && !blankA(at(x + 1, y));
        }
        // For each pixel once: is there something on the first layer, on the second, does something stand?
        std::vector<uint8_t> solidAt(1024 * 1024, 0);
        std::vector<uint8_t> beside(size_t(W * H), 0);      // only near things that stand
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (at(x, y).object) for (int d = 0; d < 9; d++) if (in(x + d % 3 - 1, y + d / 3 - 1)) beside[size_t((y + d / 3 - 1) * W + x + d % 3 - 1)] = 1;
        for (int ty = 0; ty < H * 2 && !wild; ty++) for (int tx = 0; tx < W * 2; tx++) {
            const size_t t = size_t(ty * 128 + tx), n = size_t(ty / 2 * W + tx / 2);
            if (!beside[n]) continue;
            for (int l = 0; l < 2; l++) {
                const int word = out->words[t * 2 + size_t(l)], k = word & 0x3FF;
                if (!fill[k]) continue;
                const uint8_t* from = tiles + (k >> 5) * 8 * 256 + (k & 31) * 8;
                const uint8_t bits = uint8_t((l ? 2 | (filling[n] ? 1 : 0) : 1) | ((out->part[t] >> l & 1) ? 4 : 0));
                for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) if (from[(word & 0x8000 ? 7 - j : j) * 256 + (word & 0x4000 ? 7 - i : i)]) {
                    const size_t p = size_t((ty * 8 + j) * 1024 + tx * 8 + i);
                    solidAt[p] |= uint8_t((soil[p] >> l & 1) ? bits & 3 : bits);
                }
            }
        }
        auto stands = [&](int px, int py, int l) { return (solidAt[size_t(py * 1024 + px)] >> l & 1) && !(l == 2 && bedCell[size_t(py / PX * W + px / PX)]); };
        auto hue = [&](int px, int py, int l) { return l == 0 && filling[size_t(py / PX * W + px / PX)] ? color(px, py, 1) : l < 2 ? color(px, py, l) : look(px, py); };
        std::vector<int> stack, piece;
        for (int l = 0; l < (input.mixed ? 3 : 2); l++) for (int cy = 0; cy < H; cy++) for (int cx = 0; cx < W; cx++) {
            if (wild || !at(cx, cy).object) continue;
            for (int e = 0; e < 256; e += 5) {
                const int sx = cx * PX + e % 16, sy = cy * PX + e / 16;
                if ((been[size_t(sy * 1024 + sx)] >> l & 1) || !stands(sx, sy, l)) continue;
                std::vector<int>&todo = stack, &all = piece;
                todo.assign(1, sy * 1024 + sx); all.clear();
                int x0 = sx, x1 = sx, y0 = sy, y1 = sy;
                auto open = [&](int px, int py) { return !(been[size_t(py * 1024 + px)] >> l & 1) && stands(px, py, l); };
                while (!todo.empty()) {             // whole stretches of a row at a time
                    const int p = todo.back(), py = p / 1024; todo.pop_back();
                    int a = p % 1024, b = a;
                    if (!open(a, py)) continue;
                    while (a > 0 && open(a - 1, py)) a--;
                    while (b + 1 < W * PX && open(b + 1, py)) b++;
                    for (int px = a; px <= b; px++) { been[size_t(py * 1024 + px)] |= uint8_t(1 << l); all.push_back(py * 1024 + px); }
                    x0 = std::min(x0, a); x1 = std::max(x1, b); y0 = std::min(y0, py); y1 = std::max(y1, py);
                    for (int step = -1; step <= 1; step += 2) {
                        const int to = py + step;
                        if (to < 0 || to >= H * PX) continue;
                        const bool seam = l == 2 && to / PX != py / PX;
                        for (int px = a, last = 0; px <= b; px++) {
                            // What one can walk behind does not hang on the wall.
                            const bool on = open(px, to) && !(seam && at(px / PX, std::min(to, py) / PX).wall && at(px / PX, std::max(to, py) / PX).walk);
                            if (on && !last) todo.push_back(to * 1024 + px);
                            last = on;
                        }
                    }
                }
                if (x1 - x0 < 19 || y1 - y0 < 27 || all.size() < 400 || all.size() > 24000) continue;      // too small, or the walls of whole rooms
                bool cut = false;
                for (int trial = 0; trial < (input.mixed ? 2 : 1); trial++) {     // as it is; then without what touches it
                if (trial) {
                    // A chair may touch it: the body lies between the edges that most rows share.
                    std::vector<std::vector<std::pair<int, int>>> rows(size_t(y1 - y0 + 1));     // stretches of each row
                    std::sort(all.begin(), all.end());
                    for (int p : all) { auto& r = rows[size_t(p / 1024 - y0)]; if (!r.empty() && r.back().second == p % 1024 - 1) r.back().second++; else r.push_back({p % 1024, p % 1024}); }
                    std::vector<int> left(1025, 0), right(1025, 0);
                    for (auto& r : rows) for (auto& t : r) if (t.second - t.first >= 19) { left[size_t(t.first)]++; right[size_t(t.second)]++; }
                    const int l0 = int(std::max_element(left.begin(), left.end()) - left.begin()), r0 = int(std::max_element(right.begin(), right.end()) - right.begin());
                    if (r0 - l0 < 19) continue;
                    auto count = [&](int j) { int n = 0; for (auto& t : rows[size_t(j)]) n += std::max(0, std::min(t.second, r0) - std::max(t.first, l0) + 1); return n; };
                    int from = -1, to = -1;
                    for (int j = 0, s0 = 0; j <= int(rows.size()); j++) {
                        if (j < int(rows.size()) && count(j) * 100 >= (r0 - l0 + 1) * 93) continue;
                        if (j - s0 > to - from + 1 || from < 0) { from = s0; to = j - 1; }
                        s0 = j + 1;
                    }
                    if (to - from < 15) continue;
                    auto both = [&](int j) {        // its posts, its legs, or a rounded corner
                        bool a = false, b = false;
                        for (auto& t : rows[size_t(j)]) { a |= t.first <= l0 + 8 && t.second >= l0; b |= t.second >= r0 - 8 && t.first <= r0; }
                        return (a && b) || count(j) * 2 > r0 - l0;
                    };
                    for (int k = 0; k < 24 && from > 0 && both(from - 1); k++) from--;
                    for (int k = 0; k < 24 && to + 1 < int(rows.size()) && both(to + 1); k++) to++;
                    cut = x0 != l0 || x1 != r0 || from > 0 || to + 1 < int(rows.size());
                    x0 = l0; x1 = r0; y1 = y0 + to; y0 += from;
                    if (cut) all.erase(std::remove_if(all.begin(), all.end(), [&](int p) { return p % 1024 < x0 || p % 1024 > x1 || p / 1024 < y0 || p / 1024 > y1; }), all.end());
                }
                const int w = x1 - x0 + 1, h = y1 - y0 + 1;
                if (w < 20 || w > 130 || h < 28 || h > 100) continue;
                std::vector<int> n(size_t(h), 0), a(size_t(h), 9999), b(size_t(h), -1);
                for (int p : all) { const size_t j = size_t(p / 1024 - y0); n[j]++; a[j] = std::min(a[j], p % 1024); b[j] = std::max(b[j], p % 1024); }
                int straight = 0, of = 0;
                for (int j = h * 35 / 100; j < h * 70 / 100; j++, of++) straight += a[size_t(j)] <= x0 + 2 && b[size_t(j)] >= x1 - 2 && n[size_t(j)] * 100 >= w * 94;
                int upper = 0, lower = 0;
                for (int j = 0; j < 3; j++) { upper += n[size_t(j)]; lower += n[size_t(h - 1 - j)]; }
                auto post = [&](int px, int from, int step) { for (int j = 0; j < 4; j++) if (stands(px, from + j * step, l)) return true; return false; };
                if (straight * 10 < of * 9) continue;
                // White sheets between straight sides: a bed, even when its foot end is one solid board.
                int white = 0, seen = 0;
                for (int j = h * 35 / 100; j < h * 65 / 100; j++) for (int px = x0 + w / 4; px < x1 - w / 4; px++) {
                    const int k = hue(px, y0 + j, l), c = k < 0 ? 0 : colors[k];
                    seen++; white += (c & 31) >= 20 && (c >> 5 & 31) >= 18 && (c >> 10 & 31) >= 14;
                }
                const bool sheets = input.mixed && l < 2 && w <= 48 && h >= 44 && h <= 80 && white * 10 >= seen * 9;
                int last = h - 1;                   // of the rows as wide as the whole thing
                while (last > 0 && n[size_t(last)] * 100 < w * 92) last--;
                // A top seen from above, and below it nothing but legs.
                int full = 0;
                for (int j = h / 5; j <= last; j++) full += n[size_t(j)] * 100 >= w * 92;
                int behind = 0, across = 0;             // a cupboard has the wall behind it
                for (int i = x0 / PX; i <= x1 / PX; i++) { int j = y0 / PX - 1; if (y0 % PX > 9) j++; across++; behind += in(i, j) && at(i, j).walk && !night[size_t(j * W + i)]; }
                int sides = 0, beside = 0;
                for (int j = y0 / PX; j <= y1 / PX; j++) for (int d = 0; d < 2; d++) { const int i = d ? (x1 + 1) / PX + ((x1 + 1) % PX > 8) : (x0 + PX - 1) / PX - 1 - ((x0 % PX) && x0 % PX < 8); beside++; sides += in(i, j) && at(i, j).walk && !night[size_t(j * W + i)]; }
                int solid = 0;
                for (int j = 4; j < h; j++) solid += n[size_t(j)] * 100 >= w * 95;
                // Anything solid that stands free in a room is low furniture: one sees its top.
                const bool block = input.mixed && indoors && l == 2 && w >= 40 && h >= 40 && behind == across && sides * 3 >= beside * 2 && solid >= h - 5;
                const int feet = n[size_t(h - 2)];
                const bool table = block || (input.mixed && lower * 4 <= w * 9 && (behind * 2 > across || (l == 2 && feet * 100 <= w * 22)) && w >= 28 && last >= 20 && h - 1 - last >= 4 && h - 1 - last <= 20 && full * 10 >= (last - h / 5 + 1) * 9 && n[size_t(h - 2)] * 100 < w * 45 && b[size_t(h - 2)] - a[size_t(h - 2)] > w * 7 / 10);
                if (!table && !sheets && (w > 72 || h < 40 || h > 92 || h * 10 < w * 11 || upper * 4 > w * 9 || lower * 4 > w * 9)) continue;
                if (!table && !sheets && (!post(x0 + 3, y0, 1) || !post(x1 - 3, y0, 1) || !post(x0 + 3, y1, -1) || !post(x1 - 3, y1, -1))) continue;       // four posts
                // The two ends stop where the picture changes most from one row to the next.
                auto change = [&](int py) {
                    int sum = 0;
                    for (int px = x0 + 3; px <= x1 - 3; px++) {
                        const int p = hue(px, py - 1, l), q = hue(px, py, l);
                        if (p < 0 || q < 0) continue;
                        const int c = colors[p], k = colors[q];
                        sum += std::abs((c & 31) - (k & 31)) + std::abs((c >> 5 & 31) - (k >> 5 & 31)) + std::abs((c >> 10 & 31) - (k >> 10 & 31));
                    }
                    return sum;
                };
                Bed bed{l, x0, x1 + 1, y0, y0 + h / 4, y1 + 1 - h / 4, y1 + 1, at(cx, y1 / PX).level};
                int best = -1;
                for (int j = y1 - 9; j >= y1 - std::min(18, h / 3); j--) if (change(j) > best) { best = change(j); bed.foot = j; }
                best = -1;
                for (int j = y0 + 9; j <= y0 + std::min(18, h / 3); j++) if (change(j) > best) { best = change(j); bed.head = j; }
                if (table) { bed.table = true; bed.head = bed.top; bed.foot = block ? y1 + 1 - 14 : std::max(y0 + 12, y0 + last - 4); bed.solid = block; }
                bool hybrid = false;
                for (int j = y0 / PX; j <= y1 / PX; j++) for (int i = x0 / PX; i <= x1 / PX; i++) hybrid |= l == 0 && filling[size_t(j * W + i)];
                if (hybrid) bed.l = 2;
                beds.push_back(bed);
                for (int j = y0 / PX; j <= y1 / PX; j++) for (int i = x0 / PX; i <= x1 / PX; i++) {
                    Cell& c = at(i, j);
                    if (l == 2 || (l == 0 && filling[size_t(j * W + i)])) {
                        if (!c.object) continue;
                        // What else is in the same block lies on the floor.
                        if (cut) for (int e = 0; e < 256; e++) { const int px = i * PX + e % 16, py = j * PX + e / 16; if (px < x0 || px > x1 || py < y0 || py > y1) soil[size_t(py * 1024 + px)] = out->part[size_t((py >> 3) * 128 + (px >> 3))]; }
                        bedCell[size_t(j * W + i)] = 1; c.object = c.over = c.holes = false; c.ground = true;
                        continue;
                    }
                    if (input.mixed && !table && j * PX >= bed.head - 4) for (int q = 0; q < 4; q++) if (filled(l ? c.b[q] : c.a[q])) out->part[size_t((j * 2 + q / 2) * 128 + i * 2 + (q & 1))] &= uint8_t(1 << l);
                    bool mine = false, other = false;
                    for (int q = 0; q < 4; q++) {
                        const int p = out->part[size_t((j * 2 + q / 2) * 128 + i * 2 + (q & 1))];
                        mine |= p >> l & 1; other |= (p >> (1 - l) & 1) && filled(l ? c.a[q] : c.b[q]);
                    }
                    if (!mine) {
                        bool any = false;
                        for (int q = 0; q < 4; q++) if (filled(l ? c.b[q] : c.a[q])) { out->part[size_t((j * 2 + q / 2) * 128 + i * 2 + (q & 1))] |= uint8_t(1 << l); any = true; }
                        if (!any) continue;
                    }
                    bedCell[size_t(j * W + i)] = 1;
                    if (!other) { c.object = c.over = c.holes = false; c.ground = true; }
                }
                break;
                }
            }
        }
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
        if (c.inner) {                                      // down from the edge of the floor
            const float y0 = float(c.edge * PX) + c.rim, zt = c.rim - float((y - c.edge) * PX);
            quad({X, y0, zt, X, Y, 0.92f, STAGE_GROUND}, {X + PX, y0, zt, X + PX, Y, 0.92f, STAGE_GROUND},
                 {X + PX, y0, zt - PX, X + PX, Y + PX, 0.84f, STAGE_GROUND}, {X, y0, zt - PX, X, Y + PX, 0.84f, STAGE_GROUND});
            continue;
        }
        if (c.ground)
            quad({X, Y + z00, z00, X, Y, 1, STAGE_GROUND}, {X + PX, Y + z10, z10, X + PX, Y, 1, STAGE_GROUND},
                 {X + PX, Y + PX + z11, z11, X + PX, Y + PX, 1, STAGE_GROUND}, {X, Y + PX + z01, z01, X, Y + PX, 1, STAGE_GROUND});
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
    // The sides of a pit, and its bottom where the floor in front hides it from the game's own view.
    for (auto& pit : pits) for (int k : pit.cells) {
        const int x = k % W, y = k / W;
        const Cell& c = cells[size_t(k)];
        const bool last = y + 1 >= H || !at(x, y + 1).low;
        const float X = float(x * PX), bottom = c.level;
        for (int row = 0; row <= (last ? pit.rows : 0); row++) {
            const float y0 = float((y + row) * PX) + bottom, y1 = y0 + PX;
            if (row) quad({X, y0, bottom, X, float(y * PX), 0.85f, STAGE_GROUND}, {X + PX, y0, bottom, X + PX, float(y * PX), 0.85f, STAGE_GROUND},
                          {X + PX, y1, bottom, X + PX, float((y + 1) * PX), 0.85f, STAGE_GROUND}, {X, y1, bottom, X, float((y + 1) * PX), 0.85f, STAGE_GROUND});
            for (int side = -1; side <= 1; side += 2) {
                if (in(x + side, y) && (at(x + side, y).low || at(x + side, y).inner)) continue;
                const float E = side < 0 ? X : X + PX;
                for (int j = 0; j < pit.rows; j++) {
                    // The same stones as at the far side.
                    const int from = pit.art + std::min(j, pit.rows - 1) * W;
                    const float U = float(from % W * PX), V = float(from / W * PX), t = pit.rim - float(j * PX);
                    quad({E, y0, t, U, V, 0.62f, STAGE_GROUND}, {E, y1, t, U + PX, V, 0.62f, STAGE_GROUND}, {E, y1, t - PX, U + PX, V + PX, 0.5f, STAGE_GROUND}, {E, y0, t - PX, U, V + PX, 0.5f, STAGE_GROUND});
                }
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
                    if (in(x, y) && !seen[size_t(y * W + x)] && at(x, y).object && at(x, y).color == cells[size_t(k)].color) { seen[size_t(y * W + x)] = 1; todo.push_back(y * W + x); }
                }
            }
            if (holes * 5 >= int(all.size()) * 2) for (int k : all) ragged[size_t(k)] = 1;
        }
    }

    // A column of standing picture. foot: the row it stands on, which is lower than bottom when it hangs over;
    // tall: rows that go straight up from there, the rest is roof.
    struct Run { int top, bottom, tall, foot, color; float z; bool thin, hangs, flush; int unit = -1; };       // unit: part of one whole thing; flush: raised ground goes on behind its top
    std::vector<std::vector<Run>> runs(static_cast<size_t>(W));
    for (int x = 0; x < W; x++) for (int y = H - 1; y >= 0; y--) {
        if (!at(x, y).object) continue;
        Run r{y, y, 0, y, at(x, y).color, at(x, y).level, true, at(x, y).walk && at(x, y).over, false, -1};
        // The next thing begins where a solid row comes after an open one that only hangs over.
        while (r.top > 0 && at(x, r.top - 1).object && !(at(x, r.top - 1).wall && at(x, r.top).walk && at(x, r.top).over)) r.top--;
        const int n = r.bottom - r.top + 1;
        const Cell* north = r.top > 0 ? &at(x, r.top - 1) : nullptr;
        const int step = north && north->walk ? int(std::lround((north->level - r.z) / PX)) : 0;
        r.flush = step > 0;
        if (step > 0) r.tall = std::min(n, step);
        else if ((north && night[size_t((r.top - 1) * W + x)]) || (indoors && n >= 4 && n <= 10 && at(x, y).wall)) r.tall = n;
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
    auto pixel = [&](int px, int py) {
        const size_t t = size_t((py >> 3) * 128 + (px >> 3));
        for (int l = 0; l < 2; l++) if ((out->part[t] >> l & 1) && !(soil[size_t(py * 1024 + px)] >> l & 1)) {
            const int word = out->words[t * 2 + size_t(l)], n = word & 0x3FF;
            const int i = word & 0x4000 ? 7 - (px & 7) : px & 7, j = word & 0x8000 ? 7 - (py & 7) : py & 7;
            if (tiles[((n >> 5) * 8 + j) * 256 + (n & 31) * 8 + i]) return true;
        }
        return false;
    };

    // Pieces whose pictures run into each other across a seam are one thing, whatever their colours: a tent with
    // its sign, its way in and its counter. The whole thing then stands on one line, so that nothing comes apart.
    // Where that would join too much, such as a hedge along a street, the colours have to agree as well.
    {
        std::vector<Run*> list;
        std::vector<int> column;
        for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) { list.push_back(&r); column.push_back(x); }
        std::vector<int> firstOf(size_t(W) + 1, 0);
        for (int c : column) firstOf[size_t(c) + 1]++;
        for (int x = 0; x < W; x++) firstOf[size_t(x) + 1] += firstOf[size_t(x)];
        std::vector<int> parent(list.size());
        std::function<int(int)> root = [&](int i) { while (parent[size_t(i)] != i) i = parent[size_t(i)] = parent[size_t(parent[size_t(i)])]; return i; };
        for (int strict = 0; strict < 2; strict++) {
            for (size_t i = 0; i < parent.size(); i++) parent[i] = int(i);
            for (size_t i = 0; i < list.size(); i++) if (list[i]->unit < 0 && column[i] + 1 < W)
                for (int j = firstOf[size_t(column[i]) + 1]; j < firstOf[size_t(column[i]) + 2]; j++) {
                    Run &l = *list[i], &o = *list[size_t(j)];
                    if (o.unit >= 0 || (strict && o.color != l.color)) continue;
                    const int seam = (column[i] + 1) * PX;
                    int touch = 0;
                    for (int py = std::max(l.top, o.top) * PX; py < (std::min(l.bottom, o.bottom) + 1) * PX; py++) touch += pixel(seam - 1, py) && pixel(seam, py);
                    if (touch >= 5) parent[size_t(root(int(i)))] = root(j);
                }
            struct Unit { int left = 99, right = -1, top = 99, low = -1, high = 99, columns = 0, ragged = 0, cells = 0; bool flush = false; std::vector<int> tall; };
            std::vector<Unit> units(list.size());
            for (size_t i = 0; i < list.size(); i++) if (list[i]->unit < 0) {
                const Run& r = *list[i];
                Unit& u = units[size_t(root(int(i)))];
                u.left = std::min(u.left, column[i]); u.right = std::max(u.right, column[i]);
                u.top = std::min(u.top, r.top); u.columns++; u.flush |= r.flush;
                for (int y = r.top; y <= r.bottom; y++) { u.cells++; u.ragged += ragged[size_t(y * W + column[i])]; }
                if (!r.hangs) u.low = std::max(u.low, r.bottom);
            }
            // How far do the feet lie apart? What ends higher between two legs is an arch and does not count.
            std::vector<std::vector<int>> members(list.size());
            for (size_t i = 0; i < list.size(); i++) if (list[i]->unit < 0) members[size_t(root(int(i)))].push_back(int(i));
            auto between = [&](const std::vector<int>& all, int x, int y) {      // does the thing reach row y on both sides of x?
                bool l = false, o = false;
                for (int k : all) if (list[size_t(k)]->bottom >= y) { l |= column[size_t(k)] < x; o |= column[size_t(k)] > x; }
                return l && o;
            };
            for (size_t u = 0; u < units.size(); u++) if (members[u].size() > 1 && units[u].right - units[u].left < 12) for (int k : members[u]) {
                const Run& r = *list[size_t(k)];
                if (!r.hangs && !between(members[u], column[size_t(k)], r.bottom + 1)) units[u].high = std::min(units[u].high, r.bottom);
            }
            auto fits = [](const Unit& u) { return u.columns > 1 && !u.flush && u.low >= 0 && u.right - u.left < 12 && u.low - u.top < 12 && u.low - u.high <= 3; };
            for (size_t i = 0; i < list.size(); i++) if (list[i]->unit < 0) {
                Unit& u = units[size_t(root(int(i)))];
                if (fits(u) && !list[i]->hangs && list[i]->bottom >= u.low - 1) u.tall.push_back(list[i]->tall + u.low - list[i]->bottom);
            }
            for (size_t i = 0; i < list.size(); i++) if (list[i]->unit < 0) {
                Unit& u = units[size_t(root(int(i)))];
                if (!fits(u) || u.tall.empty()) continue;
                Run& r = *list[i];
                std::nth_element(u.tall.begin(), u.tall.begin() + long(u.tall.size() / 2), u.tall.end());
                const bool whole = u.ragged * 2 > u.cells;
                r.unit = strict * 100000 + root(int(i));
                r.foot = u.low; r.thin = whole || u.tall[u.tall.size() / 2] >= u.low - u.top + 1;
                r.tall = r.thin ? u.low - u.top + 1 : u.tall[u.tall.size() / 2];
                float z = 0;
                for (int x = u.left; x <= u.right; x++) z = std::max(z, at(x, u.low).level);
                r.z = z;
            }
        }
    }
    // A piece between two others of its colour that reach further down is their recess, such as a doorway.
    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        if (r.hangs || r.unit >= 0) continue;
        int found[2] = {-1, -1};
        for (int side = 0; side < 2; side++) for (int i = 1; i <= 4 && found[side] < 0; i++) {
            const int nx = side ? x + i : x - i;
            if (nx < 0 || nx >= W) break;
            for (auto& o : runs[size_t(nx)]) if (o.color == r.color && !o.hangs && o.bottom > r.bottom && o.bottom <= r.bottom + 3 && o.top <= r.bottom) found[side] = o.bottom;
        }
        if (found[0] >= 0 && found[0] == found[1]) r.hangs = true;
    }
    // The inside of a tent or stall: what is seen below its arch, if that picture is not used as floor anywhere else.
    {
        struct Gap { int x, y; const Run* over; };
        std::vector<Gap> gaps;
        std::vector<uint8_t> inside(size_t(W * H), 0);
        for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) if (r.unit >= 0 && r.thin) {
            for (int y = r.bottom + 1; y <= r.foot && y < H && !at(x, y).object; y++) {
                bool side[2] = {false, false};
                for (int i = 1; i < 12; i++) for (int d = 0; d < 2; d++) {
                    const int nx = d ? x + i : x - i;
                    if (nx >= 0 && nx < W) for (auto& o : runs[size_t(nx)]) side[d] |= o.unit == r.unit && o.top <= y && o.bottom >= y;
                }
                if (!side[0] || !side[1]) break;
                inside[size_t(y * W + x)] = 1;
                gaps.push_back({x, y, &r});
            }
        }
        std::vector<int> seen[2];
        for (int l = 0; l < 2; l++) seen[l].assign(1024, 0);
        for (int i = 0; i < W * H; i++) if (inside[size_t(i)]) {
            if (chipA[size_t(i)] >= 0) seen[0][size_t(chipA[size_t(i)])]++;
            if (chipB[size_t(i)] >= 0) seen[1][size_t(chipB[size_t(i)])]++;
        }
        std::vector<std::pair<int, Run>> more;
        for (auto& g : gaps) {
            Cell& c = at(g.x, g.y);
            const size_t n = size_t(g.y * W + g.x);
            bool mine = false;
            for (int l = 0; l < 2; l++) {
                const int chip = l ? chipB[n] : chipA[n];
                if (chip < 0 || seen[l][size_t(chip)] < used[l][size_t(chip)]) continue;       // also lies somewhere else
                for (int q = 0; q < 4; q++) if (filled(l ? c.b[q] : c.a[q])) { out->part[size_t((g.y * 2 + q / 2) * 128 + g.x * 2 + (q & 1))] |= uint8_t(1 << l); mine = true; }
            }
            if (!mine) continue;
            c.object = true; c.over = false; c.color = g.over->color;
            Run add = *g.over;
            add.top = add.bottom = g.y; add.hangs = true;
            more.push_back({g.x, add});
        }
        for (auto& a : more) runs[size_t(a.first)].push_back(a.second);
    }
    // Neighbours of the same colour are one thing. On the same line they get the same height and depth...
    auto beside = [&](int x, const Run& r) -> Run* {
        if (x < 0 || x >= W) return nullptr;
        for (auto& o : runs[size_t(x)]) if (o.color == r.color && o.bottom == r.bottom && !o.hangs && o.unit < 0) return &o;
        return nullptr;
    };
    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        if (r.hangs || r.unit >= 0 || beside(x - 1, r)) continue;
        std::vector<Run*> strip{&r};
        for (int i = x + 1; Run* o = beside(i, r); i++) strip.push_back(o);
        if (strip.size() < 2) continue;
        std::vector<int> tall;
        size_t thin = 0;
        for (auto* o : strip) { tall.push_back(o->tall); thin += o->thin; }
        std::nth_element(tall.begin(), tall.begin() + long(tall.size() / 2), tall.end());
        const int t = tall[tall.size() / 2];
        for (auto* o : strip) {
            const int n = o->bottom - o->top + 1;
            if (thin * 2 > strip.size() || (indoors && strip.size() >= 4)) { if (n <= 10) o->tall = n; } else o->tall = std::min(n, t);
            o->thin = o->tall == n && (thin * 2 > strip.size() || (indoors && strip.size() >= 4));
        }
    }
    // ...and what hangs over, like the sides of a tree top or the eaves of a roof, stands where the rest does.
    for (int pass = 0; pass < 6; pass++) for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        if (!r.hangs || r.unit >= 0 || r.foot != r.bottom) continue;
        for (int side = -1; side <= 1; side += 2) if (x + side >= 0 && x + side < W) for (auto& o : runs[size_t(x + side)])
            if (o.color == r.color && o.top <= r.bottom && o.bottom >= r.top && o.foot > r.foot && o.foot - r.bottom <= 6 && (!o.hangs || o.foot != o.bottom)) {
                r.foot = o.foot; r.tall = o.tall; r.z = o.z; r.thin = o.thin;
            }
    }

    // Pixels of what stands, and the upright plane each cell is part of.
    out->front.assign(size_t(W * H), 0);
    out->hides.assign(size_t(W * H), 0);
    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) for (int y = r.top; y <= r.bottom; y++) {
        out->front[size_t(y * W + x)] = float((r.foot + 1) * PX) + r.z;
        out->hides[size_t(y * W + x)] = at(x, y).over;
    }
    std::vector<int> plane(size_t(W * H), 0);
    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) if (r.thin)
        for (int y = r.top; y <= r.bottom; y++) plane[size_t(y * W + x)] = (r.foot + 1) * 1000 + int(r.z);
    auto joined = [&](int px, int py, int id) { return px >= 0 && py >= 0 && px < W * PX && py < H * PX && plane[size_t((py / PX) * W + px / PX)] == id && pixel(px, py); };
    constexpr float DEEP = 5;                       // of trees, fences and thin walls

    for (int x = 0; x < W; x++) for (auto& r : runs[size_t(x)]) {
        const float X = float(x * PX), base = float((r.foot + 1) * PX), yb = base + r.z;
        // Upright rows: one front.
        const int up = std::min(r.bottom, r.foot), last = std::max(r.top, r.foot - r.tall + 1);
        if (up >= last) {
            const float v0 = float(last * PX), v1 = float((up + 1) * PX), z0 = yb - v0, z1 = yb - v1;
            quad({X, yb, z0, X, v0, 1, STAGE_OBJECT}, {X + PX, yb, z0, X + PX, v0, 1, STAGE_OBJECT},
                 {X + PX, yb, z1, X + PX, v1, 1, STAGE_OBJECT}, {X, yb, z1, X, v1, 1, STAGE_OBJECT});
            // Its thickness follows the outline of the picture: every stretch of the edge becomes one clean face.
            if (r.thin && !r.flush) {
                const int id = (r.foot + 1) * 1000 + int(r.z);
                for (int py = last * PX; py < (up + 1) * PX; py++) for (int px = x * PX, from = -1; px <= (x + 1) * PX; px++) {
                    const bool edge = px < (x + 1) * PX && pixel(px, py) && !joined(px, py - 1, id);
                    if (edge && from < 0) from = px;
                    if (!edge && from >= 0) {
                        const float a = float(from), b = float(px), z = yb - float(py), V = float(py) + 0.5f;
                        quad({a, yb - DEEP, z, a, V, 0.58f, STAGE_OBJECT}, {b, yb - DEEP, z, b, V, 0.58f, STAGE_OBJECT}, {b, yb, z, b, V, 0.68f, STAGE_OBJECT}, {a, yb, z, a, V, 0.68f, STAGE_OBJECT});
                        from = -1;
                    }
                }
                for (int side = -1; side <= 1; side += 2) for (int px = x * PX; px < (x + 1) * PX; px++) for (int py = last * PX, from = -1; py <= (up + 1) * PX; py++) {
                    const bool edge = py < (up + 1) * PX && pixel(px, py) && !joined(px + side, py, id);
                    if (edge && from < 0) from = py;
                    if (!edge && from >= 0) {
                        const float E = float(side < 0 ? px : px + 1), U = float(px) + 0.5f, a = float(from), b = float(py);
                        quad({E, yb - DEEP, yb - a, U, a, 0.52f, STAGE_OBJECT}, {E, yb, yb - a, U, a, 0.62f, STAGE_OBJECT}, {E, yb, yb - b, U, b, 0.62f, STAGE_OBJECT}, {E, yb - DEEP, yb - b, U, b, 0.52f, STAGE_OBJECT});
                        from = -1;
                    }
                }
            }
        }
        // The roof goes on from the top of the front.
        const int roof = r.foot - r.tall - r.top + 1;
        float y = yb, z = r.z + float(r.tall * PX);
        const float front = z;
        for (int i = 0; i < roof; i++) {
            const int row = r.foot - r.tall - i;
            const float rise = i < 4 && at(x, row).over ? 6.f : 0.f, y2 = y - (PX - rise), z2 = z + rise, V = float((row + 1) * PX);
            if (row <= r.bottom)
                quad({X, y2, z2, X, V - PX, 1, STAGE_OBJECT}, {X + PX, y2, z2, X + PX, V - PX, 1, STAGE_OBJECT},
                     {X + PX, y, z, X + PX, V, 1, STAGE_OBJECT}, {X, y, z, X, V, 1, STAGE_OBJECT});
            y = y2; z = z2;
        }
        if (roof > 0 && !r.hangs) for (int side = -1; side <= 1; side += 2) {       // the walls to the left and right
            bool hidden = false;
            const int nx = x + side;
            if (nx >= 0 && nx < W) for (auto& o : runs[size_t(nx)])
                hidden |= (o.unit >= 0 && o.unit == r.unit && !o.hangs && o.bottom >= r.bottom && o.top <= r.top) || (!o.thin && !o.hangs && o.bottom >= r.bottom && o.top <= r.top + 1 && o.tall + (o.bottom - r.bottom) >= r.tall);
            if (hidden) continue;
            // The colours of the corner run back evenly, instead of a second, squeezed front.
            const float E = side < 0 ? X : X + PX, U = side < 0 ? X + 1.5f : X + PX - 1.5f, vt = base - float(r.tall * PX);
            if (natural || roof > 5 || !indoors) {              // a long one shows what is on it, row by row
                float ya = yb;
                for (int i = 0; i < roof * 4; i++) {
                    // The picture of the front goes round the corner and back again, in its own size.
                    auto turn = [&](float d) { d = std::fmod(d, 30.f); d = d > 15 ? 30 - d : d; return side < 0 ? X + 0.5f + d : X + PX - 0.5f - d; };
                    const float yc = yb + (y - yb) * float(i + 1) / float(roof * 4), za = front + (z - front) * float(i) / float(roof * 4), zc = front + (z - front) * float(i + 1) / float(roof * 4);
                    const float ua = turn(yb - ya), uc = std::fabs(turn(yb - yc) - ua) < 0.01f ? ua + 0.01f : turn(yb - yc);
                    quad({E, ya, za, ua, base - (za - r.z), 0.66f, STAGE_SIDE}, {E, yc, zc, uc, base - (zc - r.z), 0.66f, STAGE_SIDE}, {E, yc, r.z, uc, base, 0.36f, STAGE_SIDE}, {E, ya, r.z, ua, base, 0.36f, STAGE_SIDE});
                    ya = yc;
                }
                continue;
            }
            quad({E, yb, front, U, vt, 0.70f, STAGE_OBJECT}, {E, y, z, U, vt, 0.54f, STAGE_OBJECT},
                 {E, y, r.z, U, base, 0.46f, STAGE_OBJECT}, {E, yb, r.z, U, base, 0.60f, STAGE_OBJECT});
        }
    }
    auto bedPixel = [&](const Bed& b, int px, int py) { return px >= b.left && px < b.right && py >= b.top && py < b.bottom && (b.l < 2 ? color(px, py, b.l) >= 0 && (out->part[size_t((py >> 3) * 128 + (px >> 3))] >> b.l & 1) : pixel(px, py)); };
    for (auto& b : beds) {
        const float L = float(b.left), R = float(b.right), high = float(b.bottom - b.foot), yb = float(b.bottom) + b.z, top = b.z + high, yh = float(b.head) + top;
        for (int y = b.top / PX; y <= (b.bottom - 1) / PX; y++) for (int x = b.left / PX; x <= (b.right - 1) / PX; x++) if (bedCell[size_t(y * W + x)]) {
            out->front[size_t(y * W + x)] = std::max(yh, std::min(yb, float((y + 1) * PX) + top));
            out->hides[size_t(y * W + x)] = 0;
        }
        const float F = float(b.foot), T = float(b.top), D = float(b.head), O = float(b.bottom);
        quad({L, yb, top, L, F, 1, STAGE_OBJECT}, {R, yb, top, R, F, 1, STAGE_OBJECT}, {R, yb, b.z, R, O, 0.94f, STAGE_OBJECT}, {L, yb, b.z, L, O, 0.94f, STAGE_OBJECT});
        quad({L, yh, top, L, D, 1, STAGE_OBJECT}, {R, yh, top, R, D, 1, STAGE_OBJECT}, {R, yb - 4, top, R, F - 4, 1, STAGE_OBJECT}, {L, yb - 4, top, L, F - 4, 1, STAGE_OBJECT});
        quad({L, yh, top + D - T, L, T, 1, STAGE_OBJECT}, {R, yh, top + D - T, R, T, 1, STAGE_OBJECT}, {R, yh, top, R, D, 1, STAGE_OBJECT}, {L, yh, top, L, D, 1, STAGE_OBJECT});
        for (int side = 0; side < 2; side++) {
            const float E = side ? R : L, U = side ? R - 1.5f : L + 1.5f, low = b.table && !b.solid ? top - 5 : b.z + std::min(4.f, high / 3);
            quad({E, yh, top, U, D, 0.72f, STAGE_OBJECT}, {E, yb - 3, top, U, F, 0.72f, STAGE_OBJECT}, {E, yb - 3, low, U, F, 0.5f, STAGE_OBJECT}, {E, yh, low, U, D, 0.5f, STAGE_OBJECT});
        }
        // Both ends are boards with some thickness, which follows their outline.
        for (int end = 0; end < 2; end++) {
            const int from = end ? b.foot : b.top, to = end ? b.bottom : b.head;
            const float plane = end ? yb : yh, base = end ? float(b.bottom) + b.z : D + top, deep = 4;
            auto on = [&](int px, int py) { return py >= from && py < to && bedPixel(b, px, py); };
            for (int py = from; py < to; py++) for (int px = b.left; px < b.right; px++) {
                if (!on(px, py)) continue;
                const float x = float(px), u = x + 0.5f, w = float(py) + 0.5f, z = base - float(py);
                if (!on(px, py - 1)) quad({x, plane - deep, z, u, w, 0.72f, STAGE_OBJECT}, {x + 1, plane - deep, z, u, w, 0.72f, STAGE_OBJECT}, {x + 1, plane, z, u, w, 0.82f, STAGE_OBJECT}, {x, plane, z, u, w, 0.82f, STAGE_OBJECT});
                for (int s = 0; s < 2; s++) if (!on(px + (s ? 1 : -1), py)) {
                    const float E = x + float(s);
                    quad({E, plane - deep, z, u, w, 0.52f, STAGE_OBJECT}, {E, plane, z, u, w, 0.62f, STAGE_OBJECT}, {E, plane, z - 1, u, w, 0.62f, STAGE_OBJECT}, {E, plane - deep, z - 1, u, w, 0.52f, STAGE_OBJECT});
                }
            }
        }
    }
    // Sheets of leaves, with a rim that follows their outline.
    for (size_t n = 0; n < sheets.size(); n++) {
        const float z = sheets[n].high, THICK = 18;
        auto leafy = [&](int px, int py) {
            if (px < 0 || py < 0 || px >= W * PX || py >= H * PX) return true;
            return sheetOf[size_t((py / PX) * W + px / PX)] == int(n) && pixel(px, py);
        };
        // It is round: lower towards its outline. drop: for each corner of the 8 x 8 tiles.
        const int TW = W * 2, TH = H * 2;
        std::vector<uint8_t> away(size_t(TW * TH), 9);
        std::vector<int> edge_;
        for (int ty = 0; ty < TH; ty++) for (int tx = 0; tx < TW; tx++) {
            bool full = sheetOf[size_t(ty / 2 * W + tx / 2)] == int(n);
            for (int e = 0; e < 4 && full; e++) full = pixel(tx * 8 + 1 + e % 2 * 5, ty * 8 + 1 + e / 2 * 5) || pixel(tx * 8 + 3, ty * 8 + 4);
            if (!full) { away[size_t(ty * TW + tx)] = 0; edge_.push_back(ty * TW + tx); }
        }
        for (size_t i = 0; i < edge_.size(); i++) {
            const int k = edge_[i], d = away[size_t(k)];
            if (d >= 5) break;
            for (int e = 0; e < 9; e++) {
                const int tx = k % TW + e % 3 - 1, ty = k / TW + e / 3 - 1;
                if (tx < 0 || ty < 0 || tx >= TW || ty >= TH || away[size_t(ty * TW + tx)] <= d + 1) continue;
                away[size_t(ty * TW + tx)] = uint8_t(d + 1); edge_.push_back(ty * TW + tx);
            }
        }
        auto drop = [&](int cx, int cy) {
            int d = 9;
            for (int e = 0; e < 4; e++) { const int tx = cx - e % 2, ty = cy - e / 2; if (tx >= 0 && ty >= 0 && tx < TW && ty < TH) d = std::min(d, int(away[size_t(ty * TW + tx)])); }
            static const float by[6] = {13, 7.5f, 3.5f, 1.2f, 0.3f, 0};
            return std::min(by[std::min(d, 5)], z * 0.45f);
        };
        auto dropAt = [&](float px, float py) {
            const int cx = std::min(TW - 1, int(px) / 8), cy = std::min(TH - 1, int(py) / 8);
            const float f = px / 8 - float(cx), g = py / 8 - float(cy);
            return (drop(cx, cy) * (1 - f) + drop(cx + 1, cy) * f) * (1 - g) + (drop(cx, cy + 1) * (1 - f) + drop(cx + 1, cy + 1) * f) * g;
        };
        for (int k : sheets[n].cells) {
            const int x = k % W, y = k / W;
            const float X = float(x * PX), Y = float(y * PX), l = at(x, y).level + z;
            out->front[size_t(k)] = Y + PX + l; out->hides[size_t(k)] = 1;
            for (int q = 0; q < 4; q++) {
                const int cx = x * 2 + q % 2, cy = y * 2 + q / 2;
                auto corner = [&](int i, int j) { const float d = drop(cx + i, cy + j), px = float((cx + i) * 8), py = float((cy + j) * 8); return StageVertex{px, py + l - d, l - d, px, py, 1 - d * 0.017f, STAGE_OBJECT}; };
                quad(corner(0, 0), corner(1, 0), corner(1, 1), corner(0, 1));
            }
            for (int side = 0; side < 4; side++) for (int row = 0; row < PX; row++) for (int i = 0, from = -1; i <= PX; i++) {
                const bool across = side < 2;                // 0 south, 1 north, 2 east, 3 west
                const int px = x * PX + (across ? i : row), py = y * PX + (across ? row : i);
                const bool edge = i < PX && pixel(px, py) && !leafy(px + (side == 2) - (side == 3), py + (side == 0) - (side == 1));
                if (edge && from < 0) from = i;
                if (edge || from < 0) continue;
                const float a = float(from), b = float(i), r = float(row);
                from = -1;
                // The leaves of the top go on down the side, as in a mirror.
                if (across) {
                    const float yy = Y + r + (side ? 0.f : 1.f), V = Y + r + 0.5f, W2 = V + (side ? THICK : -THICK), s = side ? 0.5f : 0.74f;
                    const float za = l - dropAt(X + a, yy), zb = l - dropAt(X + b, yy);
                    quad({X + a, yy + za, za, X + a, V, s, STAGE_SIDE}, {X + b, yy + zb, zb, X + b, V, s, STAGE_SIDE}, {X + b, yy + zb, zb - THICK, X + b, W2, s * 0.42f, STAGE_SIDE}, {X + a, yy + za, za - THICK, X + a, W2, s * 0.42f, STAGE_SIDE});
                } else {
                    const float xx = X + r + (side == 2 ? 1.f : 0.f), U = X + r + 0.5f, U2 = U + (side == 2 ? -THICK : THICK);
                    const float za = l - dropAt(xx, Y + a), zb = l - dropAt(xx, Y + b);
                    quad({xx, Y + a + za, za, U, Y + a, 0.64f, STAGE_SIDE}, {xx, Y + b + zb, zb, U, Y + b, 0.64f, STAGE_SIDE}, {xx, Y + b + zb, zb - THICK, U2, Y + b, 0.27f, STAGE_SIDE}, {xx, Y + a + za, za - THICK, U2, Y + a, 0.27f, STAGE_SIDE});
                }
            }
        }
    }
    // ---- floor that is missing: under things that stand, and holes in the picture ----
    // Copied from the nearest real floor. An even distance keeps patterns of two tiles, like bricks, in step.
    {
        std::vector<uint8_t> floor(size_t(W * H), 0), hole(size_t(W * H), 0);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            const Cell& c = at(x, y);
            const size_t n = size_t(y * W + x);
            int full = 0, some = 0;
            for (int q = 0; q < 4; q++) {
                const int p = out->part[size_t((y * 2 + q / 2) * 128 + x * 2 + (q & 1))];
                const int k = std::max(p & 1 ? 0 : filled(c.a[q]), p & 2 ? 0 : filled(c.b[q]));
                full += k == 64; some += k > 0;
            }
            const bool common = (chipA[n] >= 0 && used[0][size_t(chipA[n])] > 2 && filled(c.a[0]) == 64) || (chipB[n] >= 0 && used[1][size_t(chipB[n])] > 2);
            floor[n] = full == 4 && c.walk && !c.object && !c.ramp && common && !bedCell[n];
            hole[n] = full < 4 && (c.object || bedCell[n] || sheetOf[n] >= 0 || some > 0 || !c.in);
        }
        std::vector<StageVertex> under;
        auto patch = [&](int x, float z, float top, int sx, int sy) {
            const float X = float(x * PX), U0 = float(sx * PX), V0 = float(sy * PX);
            // A hair larger than the hole, so that no crack stays open.
            const float o = 0.15f, l = X - o, e = X + PX + o, t = top - o, d = top + PX + o;
            const StageVertex p{l, t, z, U0, V0, 1, STAGE_FILL}, q{e, t, z, U0 + PX, V0, 1, STAGE_FILL}, m{e, d, z, U0 + PX, V0 + PX, 1, STAGE_FILL}, n{l, d, z, U0, V0 + PX, 1, STAGE_FILL};
            under.insert(under.end(), {p, q, m, p, m, n});
        };
        constexpr int FAR = 9;
        // The kind of floor: the average colour of a cell.
        struct Tone { int r, g, b; };
        auto toneOf = [&](int x, int y) {
            const Cell& c = at(x, y);
            Tone t{0, 0, 0};
            for (int q = 0; q < 4; q++) { const uint32_t k = tone[(filled(c.a[q]) == 64 ? c.a[q] : c.b[q]) & 0x1FFF]; t.r += int(k >> 16 & 255); t.g += int(k >> 8 & 255); t.b += int(k & 255); }
            return t;
        };
        auto alike = [](const Tone& a, const Tone& b) { return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) < 110; };   // of 1000 for each part
        std::vector<Tone> kind(size_t(W * H), Tone{0, 0, 0});
        std::vector<uint8_t> known(size_t(W * H), 0);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (floor[size_t(y * W + x)]) { kind[size_t(y * W + x)] = toneOf(x, y); known[size_t(y * W + x)] = 1; }
        // Cells with nothing drawn at all are a gap when there are few of them; the dark around a room is large or at the edge.
        std::vector<uint8_t> visited(size_t(W * H), 0);
        for (int i = 0; i < W * H; i++) if (!cells[size_t(i)].in && !visited[size_t(i)]) {
            std::vector<int> todo{i}, all;
            visited[size_t(i)] = 1;
            bool rim = false;
            while (!todo.empty()) {
                const int k = todo.back(); todo.pop_back(); all.push_back(k);
                for (int d = 0; d < 4; d++) {
                    const int x = k % W + (d == 0) - (d == 1), y = k / W + (d == 2) - (d == 3);
                    if (!in(x, y)) { rim = true; continue; }
                    if (!at(x, y).in && !visited[size_t(y * W + x)]) { visited[size_t(y * W + x)] = 1; todo.push_back(y * W + x); }
                }
            }
            if (rim || all.size() > 6) for (int k : all) {
                hole[size_t(k)] = 0;
                // The outline of a room against that dark: what the game leaves dark there stays dark.
                for (int d = 0; d < 9; d++) {
                    const int x = k % W + d % 3 - 1, y = k / W + d / 3 - 1;
                    if (!in(x, y) || !at(x, y).in || !hole[size_t(y * W + x)]) continue;
                    int dark = 0;
                    for (int e = 0; e < 256; e += 3) dark += look(x * PX + e % 16, y * PX + e / 16) < 0;
                    if (dark > 20) hole[size_t(y * W + x)] = 0;
                }
            }
        }
        // A path or street with the same floor at both ends of a hole goes on through it; the shorter way wins.
        std::vector<int> open;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            const size_t n = size_t(y * W + x);
            if (!hole[n]) continue;
            int best = 99;
            for (int axis = 0; axis < 2; axis++) {
                int reach[2] = {99, 99};
                Tone end[2] = {};
                for (int side = 0; side < 2; side++) for (int k = 1; k <= 7; k++) {
                    const int d = side ? k : -k, i = axis ? x : x + d, j = axis ? y + d : y;
                    if (!in(i, j) || !(floor[size_t(j * W + i)] || hole[size_t(j * W + i)])) break;
                    if (floor[size_t(j * W + i)]) { reach[side] = k; end[side] = toneOf(i, j); break; }
                }
                if (reach[0] + reach[1] < best && alike(end[0], end[1])) { best = reach[0] + reach[1]; kind[n] = end[0]; known[n] = 1; }
            }
            if (!known[n]) open.push_back(int(n));
        }
        // The rest takes what most of its neighbours have, from the outside in.
        for (int pass = 0; pass < 12 && !open.empty(); pass++) {
            std::vector<int> later;
            std::vector<std::pair<int, Tone>> now;
            for (int k : open) {
                int best = 0;
                Tone pick{};
                for (int d = 0; d < 9; d++) {
                    const int i = k % W + d % 3 - 1, j = k / W + d / 3 - 1;
                    if (d == 4 || !in(i, j) || !known[size_t(j * W + i)]) continue;
                    int votes = 0;
                    for (int e = 0; e < 9; e++) {
                        const int p = k % W + e % 3 - 1, q = k / W + e / 3 - 1;
                        if (e != 4 && in(p, q) && known[size_t(q * W + p)] && alike(kind[size_t(q * W + p)], kind[size_t(j * W + i)])) votes += e % 2 ? 3 : 1;
                    }
                    if (votes > best) { best = votes; pick = kind[size_t(j * W + i)]; }
                }
                if (best) now.push_back({k, pick}); else later.push_back(k);
            }
            for (auto& f : now) { kind[size_t(f.first)] = f.second; known[size_t(f.first)] = 1; }
            open.swap(later);
        }
        auto nearest = [&](int x, int y, int like, float level, int& sx, int& sy) {
            int best = 1 << 20;
            for (int j = std::max(0, y - FAR); j <= std::min(H - 1, y + FAR); j++) for (int i = std::max(0, x - FAR); i <= std::min(W - 1, x + FAR); i++) {
                if (!floor[size_t(j * W + i)]) continue;
                const int dx = std::abs(i - x), dy = std::abs(j - y);
                const int score = (dx + dy) * 4 + ((dx & 1) + (dy & 1)) * 12 + (std::fabs(at(i, j).level - level) > 4 ? 60 : 0)
                    + (known[size_t(like)] && !alike(kind[size_t(j * W + i)], kind[size_t(like)]) ? 400 : 0);
                if (score < best) { best = score; sx = i; sy = j; }
            }
            return best < 1 << 20;
        };
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            Cell& c = at(x, y);
            if (!hole[size_t(y * W + x)]) continue;
            int sx = 0, sy = 0;
            if (nearest(x, y, y * W + x, c.level, sx, sy)) patch(x, c.level - 0.12f, float(y * PX) + c.level - 0.12f, sx, sy);
        }
        // Behind raised ground, where the lower floor begins again.
        for (int y = 1; y < H; y++) for (int x = 0; x < W; x++) {
            const Cell &c = at(x, y), &n = at(x, y - 1);
            if (!c.in || !n.in || !c.walk || !n.walk || !c.fixed || !n.fixed || n.level > c.level - 4) continue;
            int sx = 0, sy = 0;
            if (!nearest(x, y - 1, (y - 1) * W + x, n.level, sx, sy)) continue;
            for (int k = 0; k < int(c.level - n.level) / PX; k++) patch(x, n.level - 0.12f, float((y + k) * PX) + n.level - 0.12f, sx, sy);
        }
        v.insert(v.begin() + long(out->standing), under.begin(), under.end());
        out->standing += under.size();
        // Nobody can see this ground in the game. Under leaves and inside a thicket it gets dark within a few steps,
        // so that it does not look like a clearing.
        std::vector<uint8_t> cover(size_t(W * H), 0), deep(size_t(W * H), 9);
        std::vector<int> todo;
        for (int i = 0; i < W * H; i++) {
            const Cell& c = cells[size_t(i)];
            cover[size_t(i)] = sheetOf[size_t(i)] >= 0 ? 2 : (natural || ragged[size_t(i)]) && c.object && !bedCell[size_t(i)] ? 1 : 0;
            if (!cover[size_t(i)]) { deep[size_t(i)] = 0; todo.push_back(i); }
        }
        for (size_t i = 0; i < todo.size(); i++) {
            const int k = todo[i], d = deep[size_t(k)];
            if (d >= 4) break;
            for (int e = 0; e < 4; e++) {
                const int x = k % W + (e == 0) - (e == 1), y = k / W + (e == 2) - (e == 3);
                if (in(x, y) && deep[size_t(y * W + x)] > d + 1) { deep[size_t(y * W + x)] = uint8_t(d + 1); todo.push_back(y * W + x); }
            }
        }
        auto shadeAt = [&](int cx, int cy) {            // at a corner of the cells
            float sum = 0; int n = 0;
            static const float leaves[5] = {1, 0.60f, 0.36f, 0.22f, 0.15f}, thing[5] = {1, 0.82f, 0.55f, 0.34f, 0.22f};
            for (int e = 0; e < 4; e++) {
                const int x = cx - e % 2, y = cy - e / 2;
                if (!in(x, y)) continue;
                const size_t k = size_t(y * W + x);
                const int d = deep[k] < 4 ? deep[k] : 4;
                sum += cover[k] == 2 ? leaves[d] : thing[d]; n++;
            }
            return n ? sum / float(n) : 1.f;
        };
        for (size_t i = 0; i + 2 < out->standing; i += 3) {
            const float mx = (v[i].x + v[i + 1].x + v[i + 2].x) / 3, my = (v[i].y - v[i].z + v[i + 1].y - v[i + 1].z + v[i + 2].y - v[i + 2].z) / 3;
            const int x = int(mx) / PX, y = int(my) / PX;
            if (!in(x, y) || !cover[size_t(y * W + x)]) continue;
            for (size_t e = i; e < i + 3; e++) v[e].shade *= shadeAt(int(std::lround(v[e].x / PX)), int(std::lround((v[e].y - v[e].z) / PX)));
        }
    }
    // Under the open sky? There is green to walk on, and no large dark around it.
    {
        int x0 = W, x1 = -1, y0 = H, y1 = -1, there = 0, open = 0, green = 0;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (at(x, y).in) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); there++; }
        int uses[128] = {}, all = 0;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            const Cell& c = at(x, y);
            if (!c.in || !c.walk || c.object) continue;
            int r = 0, g = 0, b = 0;
            for (int q = 0; q < 4; q++) { const uint32_t k = tone[(filled(c.a[q]) == 64 ? c.a[q] : c.b[q]) & 0x1FFF]; r += int(k >> 16 & 255); g += int(k >> 8 & 255); b += int(k & 255); }
            open++; green += g * 20 >= r * 19 && g * 10 > b * 13 && g > 60;
            for (int e = 0; e < 256; e += 17) { const int k = look(x * PX + e % 16, y * PX + e / 16); if (k >= 0) { uses[k]++; all++; } }
        }
        const int box = std::max(1, (x1 - x0 + 1) * (y1 - y0 + 1));
        out->outside = open > 20 && green * 100 >= open * 15 && (box - there) * 100 < box * 15;
        for (int i = 0; i < 128; i++) out->uses[i] = all ? float(uses[i]) / float(all) : 0;
    }
    // For the drawing: which layers stand, for every pixel.
    out->mask.resize(1024 * 1024);
    for (size_t y = 0; y < 1024; y++) for (size_t x = 0; x < 1024; x++) out->mask[y * 1024 + x] = uint8_t(out->part[(y >> 3) * 128 + (x >> 3)] & ~soil[y * 1024 + x]);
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
// Text boxes ($1C00) and battle panels ($7800) have tile maps of their own, and neither the second layer nor sprites.
// In rooms full of mist only the mist is on the main screen; the world comes through it from the other one.
bool misty(const WaymarkView* v, int y) { return (v->shown[y] & 0x16) == 0x04 && (v->math[y] & 0x04) && !(v->math[y] & 0x80) && (v->how[y] & 0x32) == 0x02; }
bool panel(const WaymarkView* v, int y) { return v->mode[y] != 1 || v->map1[y] == 0x1C00 || v->map1[y] == 0x7800 || !(v->shown[y] & 0x12 || misty(v, y)); }
int wrap(int d, int size) { d &= size - 1; return d >= size / 2 ? d - size : d; }
}  // namespace

void Stage::frame(StageGame& game, const uint8_t* r, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks) {
    const bool ok = wanted && r && v && v->version == WAYMARK_VIEW && compose(game, r, v, picture, w, h, marks);
    if (!wanted) { why_ = "off"; spot_ = -1; }
    // The game redraws its panels in a frame or two. That is no reason to leave the scene and come back.
    if (!ok && wanted && good_ > 0 && held_ < 3 && !std::strcmp(why_, "no world in the picture")) { held_++; return; }
    held_ = 0;
    good_ = ok ? std::min(good_ + 1, 10) : 0;
    std::lock_guard<std::mutex> l(m_);
    work_.on = good_ >= 1;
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

bool Stage::compose(StageGame& game, const uint8_t* r, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks) {
    StageNow now;
    game.stageNow(r, known_ ? place_ : -1, now);
    const bool field = now.field;
    if (field) third_ = now.third; else now.third = third_;      // weather goes on in a fight
    spot_ = -1;
    if (now.why) { why_ = now.why; return false; }
    if (w != 256 || h < 224 || !picture) { why_ = "picture size"; return false; }

    // Lines of the world; the others are panels and text boxes, which use a map of their own.
    int first = -1, lines = 0;
    for (int y = 0; y < 224; y++) if (!panel(v, y)) { if (first < 0) first = y; lines++; }
    const bool mist = first >= 0 && misty(v, first);
    if (mist) now.third = 1;
    if (first < 0 || lines < 60) { why_ = "no world in the picture"; return false; }
    if (field && v->bright[first] == 15) spot_ = int64_t(now.place) << 16 | (std::max(0, int(now.camX)) / 192 & 255) << 8 | (std::max(0, int(now.camY)) / 160 & 255);

    if (field) {
        if (now.place != place_) { place_ = now.place; moving_.assign(1024, 0); lively_.assign(128, 0); colors_.clear(); recheck_ = rechecks_ = 0; known_ = false; camKnown_ = false; map_.reset(); raw_.clear(); people_.clear(); roster_.clear(); }
        if (v->bright[first] == 0) { why_ = "dark"; return false; }
        if (now.raw != raw_ || now.originX != originX_ || now.originY != originY_) {
            raw_.swap(now.raw);
            originX_ = now.originX; originY_ = now.originY;
            sinceChange_ = 0;
        }
        known_ = true;
    }
    if (!known_ || (!field && !map_)) { why_ = "map not read yet"; return false; }

    // The second layer must lie on the first; a sky that moves by itself has no place in the scene yet.
    if (field && now.apart) apart_.insert(now.place);
    if (field && !now.under && (wrap(v->h1[first] - v->h2[first], 256) || wrap(v->v1[first] - v->v2[first], 256))) apart_.insert(now.place);
    // Once is enough: going back and forth between both ways of drawing in one place would only irritate.
    // In a fight as well: a large boss, such as the Guardian, is painted on one of the layers and moves with it.
    if (!field) {
        const bool off = !now.under && (wrap(v->h1[first] - v->h2[first], 256) || wrap(v->v1[first] - v->v2[first], 256));
        astray_ = off ? astray_ + 1 : 0;           // for a moment only, that is an effect
        if (astray_ > 12) apart_.insert(place_);
    } else astray_ = 0;
    if (apart_.count(place_)) { why_ = "layers move apart here"; return false; }

    // The camera: memory may already be one frame ahead of the picture, the scroll registers are not.
    const int hs = v->h1[first], vs = v->v1[first];
    if (field) {
        const int cx = int(now.camX), cy = int(now.camY);
        camX_ = float(cx + wrap((hs & 7) - (cx & 7), 8)); camY_ = float(cy + wrap((vs & 7) - (cy & 7), 8));
        camKnown_ = true;
    } else if (camKnown_) { camX_ += float(wrap(hs - lastH_, 512)); camY_ += float(wrap(vs - lastV_, 256)); }
    lastH_ = hs; lastV_ = vs;
    const float left = float(originX_ * PX), top = float(originY_ * PX), camX = camX_ - left, camY = camY_ - top;      // on the part that is built
    if (!camKnown_ || camX < -400 || camY < -400 || camX > 1200 || camY > 1200) { why_ = "camera"; return false; }

    StageFrame& f = work_;
    // Tiles, only when they changed.
    const uint8_t* vid = v->video;
    if (rawTiles_.size() != 0x8000) rawTiles_.assign(0x8000, 0xAA);
    bool tilesNew = false;
    if (v->tiles1 + 0x8000 <= 0x10000 && std::memcmp(rawTiles_.data(), vid + v->tiles1, 0x8000)) { 
        if (moving_.size() != 1024) moving_.assign(1024, 0);
        if (field && sinceChange_ > 20) for (size_t t = 0; t < 1024; t++) if (!moving_[t] && std::memcmp(&rawTiles_[t * 32], vid + v->tiles1 + t * 32, 32)) {
            moving_[t] = 1;
            if (!recheck_ && rechecks_ < 6) { recheck_ = 30; rechecks_++; }
        }
        std::memcpy(rawTiles_.data(), vid + v->tiles1, 0x8000);
        tilesNew = true;
    }
    if (tilesNew || tiles_.empty()) { decode(rawTiles_.data(), 0, 0, 1024, 32, tiles_); tilesStamp_++; }
    std::vector<uint8_t> raw(0x4000);
    for (uint32_t i = 0; i < 0x4000; i++) raw[i] = vid[(v->objTiles + i + (i & 0x2000 ? v->objSecond : 0)) & 0xFFFF];
    if (raw != rawObjects_ || objects_.empty()) { rawObjects_.swap(raw); decode(rawObjects_.data(), 0, 0, 512, 16, objects_); objectsStamp_++; }
    if (f.tilesStamp != tilesStamp_) { f.tiles = tiles_; f.tilesStamp = tilesStamp_; }
    if (f.objectsStamp != objectsStamp_) { f.objects = objects_; f.objectsStamp = objectsStamp_; }

    // A few colours that change by themselves are water as well; many at once are a change of light.
    if (lively_.size() != 128) lively_.assign(128, 0);
    if (field && colors_.size() == 128 && sinceChange_ > 20) {
        int changed = 0;
        for (size_t i = 0; i < 128; i++) changed += colors_[i] != v->colors[i];
        if (changed && changed <= 20) for (size_t i = 0; i < 128; i++) if (colors_[i] != v->colors[i] && !lively_[i]) {
            lively_[i] = 1;
            if (!recheck_ && rechecks_ < 6) { recheck_ = 30; rechecks_++; }
        }
    }
    colors_.assign(v->colors, v->colors + 128);
    const bool again = recheck_ > 0 && --recheck_ == 0;

    // The scene itself. Tiles may arrive after the map, so it is worked out again a little later.
    if (!map_ || (field && (sinceChange_ == 0 || sinceChange_ == 12 || sinceChange_ == 60 || sinceChange_ == 150 || again || (map_->dim && number_ % 60 == 0)))) {
        StageInput input;
        if (!game.stageMap(r, now, input) || input.w < 1 || input.h < 1 || input.w > 64 || input.h > 64 || input.cells.size() != size_t(input.w * input.h)) { why_ = "map size"; map_.reset(); return false; }
        // Water is as solid as a wall for the game, but it lies flat: it moves by itself, or is plainly blue.
        std::vector<uint8_t> wet(8192, 0);
        std::vector<uint32_t> tone(8192, 0);
        for (int t = 0; t < 1024; t++) {
            const uint8_t* p = &tiles_[size_t((t / 32) * 8 * 256 + (t % 32) * 8)];
            bool full = true;
            for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) full &= p[y * 256 + x] != 0;
            if (!full) continue;
            for (int pal = 0; pal < 8; pal++) {
                int sum[3] = {}, alive = 0;
                for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { const int e = pal * 16 + p[y * 256 + x], c = v->colors[e]; alive += lively_[size_t(e)]; for (int k = 0; k < 3; k++) sum[k] += c >> (k * 5) & 31; }
                tone[size_t(pal * 1024 + t)] = uint32_t(sum[0] / 8) << 16 | uint32_t(sum[1] / 8) << 8 | uint32_t(sum[2] / 8);
                const bool blue = sum[2] > 5 * 64 && sum[2] * 5 > sum[0] * 8 && sum[2] * 4 > sum[1] * 5;
                const bool deepBlue = (sum[2] > 14 * 64 && sum[2] > sum[0] * 2 && sum[2] * 4 > sum[1] * 5) || (sum[2] > 8 * 64 && sum[2] * 2 > sum[0] * 5 && sum[2] * 5 > sum[1] * 9);
                wet[size_t(pal * 1024 + t)] = uint8_t((moving_[size_t(t)] || deepBlue || (blue && alive >= 6)) | blue << 1);
            }
        }
        // Often nothing is new since the last time. What moves by itself does not count.
        uint64_t mark = 1469598103934665603ull;
        auto mix = [&](uint64_t k) { mark = (mark ^ k) * 1099511628211ull; };
        mix(uint64_t(input.w * 100 + input.h));
        for (auto& c : input.cells) {
            mix(uint64_t(uint32_t(c.a)) << 32 | uint32_t(c.b)); mix(uint64_t(c.wall) | uint64_t(c.ramp) << 1 | uint64_t(uint32_t(c.plane)) << 2 | uint64_t(uint32_t(c.hollow)) << 40);
            for (int q = 0; q < 4; q++) mix(uint64_t(c.wa[q]) << 16 | c.wb[q]);
        }
        for (size_t t = 0; t < 1024; t++) if (!moving_[t]) for (size_t i = 0; i < 32; i += 8) { uint64_t k; std::memcpy(&k, &rawTiles_[t * 32 + i], 8); mix(k); }
        for (size_t i = 0; i < 128; i++) if (!lively_[i]) mix(v->colors[i]);
        if (!map_ || again || sinceChange_ == 0 || mark != built_) map_ = build(input, tiles_.data(), wet.data(), tone.data(), v->colors);
        built_ = mark;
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
    {                                              // by day the sun shines, by night there are fireflies
        float light = 0;
        for (int i = 0; i < 128; i++) if (m.uses[i] > 0) { const int c = v->colors[i]; light += m.uses[i] * (float(c & 31) * 0.3f + float(c >> 5 & 31) * 0.55f + float(c >> 10 & 31) * 0.15f) / 31.f; }
        const float day = std::max(0.f, std::min(1.f, (light - 0.15f) / 0.10f));
        f.sun = m.outside ? day : 0; f.night = m.outside ? 1 - day : 0;
    }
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
    if (mist) {                                    // only the mist is tinted; the room is seen through it
        for (int i = 0; i < 3; i++) f.addBg[i] = f.addObj[i] = 0;
        f.halfBg = f.halfObj = 1;
        f.bright *= 0.92f; f.addBg[0] += 0.020f; f.addBg[1] += 0.024f; f.addBg[2] += 0.034f;
    }

    // ---- sprites ----
    struct Part { int x, y, size, tile, palette, flip, owner, level; };
    static const int SIZES[8][2] = {{8, 16}, {8, 32}, {8, 64}, {16, 32}, {16, 64}, {32, 64}, {16, 32}, {16, 32}};
    std::vector<Part> parts;
    auto flatLine = [&](int y) { return y >= 0 && y < 224 && (panel(v, y)); };
    for (int i = 0; i < 128; i++) {
        const uint8_t* o = v->sprites + i * 4;
        const int hi = v->sprites[512 + i / 4] >> (i % 4 * 2);
        Part p;
        p.x = o[0] - (hi & 1 ? 256 : 0); p.y = o[1]; p.size = SIZES[v->objSize & 7][hi >> 1 & 1];
        if (p.y >= 240) p.y -= 256;
        if (p.x <= -p.size || p.y >= 224 || p.y + p.size <= 0) continue;
        if (flatLine(std::max(0, p.y)) && flatLine(std::min(223, p.y + p.size - 1))) continue;
        p.tile = o[2] | (o[3] & 1) << 8; p.palette = o[3] >> 1 & 7; p.flip = o[3] >> 6; p.owner = -1; p.level = o[3] >> 4 & 3;
        parts.push_back(p);
    }
    // In a fight the game keeps its list of figures elsewhere, but each one still has the tiles it had before.
    const bool fight = !field && !roster_.empty();
    if (field) {
        std::vector<StageActor> all;
        for (auto& a : now.actors) if (a.x > -40 && a.x < 296 && a.y > -8 && a.y < 290 && std::none_of(all.begin(), all.end(), [&](const StageActor& o) { return o.tile == a.tile; })) all.push_back(a);
        for (auto& o : roster_) if (std::none_of(all.begin(), all.end(), [&](const StageActor& a) { return a.tile == o.tile; }) && std::any_of(now.actors.begin(), now.actors.end(), [&](const StageActor& a) { return a.tile == o.tile && a.id == o.id; })) all.push_back(o);
        roster_.swap(all);
    } else if (fight) {
        now.actors.clear();
        for (auto& a : roster_) {
            int bottom = -1000, left = 1000, right = -1000;
            for (auto& p : parts) if (p.owner < 0 && p.tile >= std::max(8, a.tile) && p.tile < a.tile + 16 && std::none_of(roster_.begin(), roster_.end(), [&](const StageActor& o) { return o.tile > a.tile && o.tile <= p.tile; })) {
                p.owner = int(now.actors.size());
                bottom = std::max(bottom, p.y + p.size); left = std::min(left, p.x); right = std::max(right, p.x + p.size);
            }
            if (bottom < -999) continue;
            StageActor b = a;
            b.x = (left + right) / 2; b.y = bottom;
            now.actors.push_back(b);
        }
    }
    std::vector<int8_t> role;                      // 0 a figure, 1 an effect on the nearest one, 2 hand, frame and numbers of a fight
    std::vector<float> foot;                       // the line each group stands on, in the picture
    std::vector<float> middle;
    {                                              // people know which tiles are theirs
        std::vector<int> bottom(now.actors.size(), -1000);
        for (auto& p : parts) {
            int best = 1000;
            if (!fight) for (size_t i = 0; i < now.actors.size(); i++) {
                const StageActor& a = now.actors[i];
                // The game may be a frame or two ahead of the picture, which then still shows the pose before.
                bool mine = false, half = false;
                auto fits = [&](int tile) { const int d = (p.tile - tile) & 0x1FF; if ((d & 15) < a.wide && (d >> 4) < a.tall) { mine = true; half = (d & 15) >= 8; } };
                fits(a.tile);
                for (auto& old : poses_) for (auto& k : old) if (!mine && k.id == a.id && std::abs(k.x - a.x) < 24 && std::abs(k.y - a.y) < 24) fits(k.tile);
                const int dx = std::abs(p.x + p.size / 2 - a.x), dy = p.y - a.y;
                if (!mine || dx >= 48 || dy <= -90 || dy >= 28) continue;
                const int score = dx * 2 + std::abs(dy + 20) + (half ? 40 : 0);
                if (score < best) { best = score; p.owner = int(i); }
            }
            if (p.owner >= 0) { int& b = bottom[size_t(p.owner)]; b = std::max(b, p.y + p.size); }
        }
        // Something large, such as a gate in time, is made of two or more at the very same spot.
        if (!fight) for (size_t k = 1; k < now.actors.size(); k++) for (size_t i = 0; i < k; i++) {
            const StageActor &a = now.actors[i], &o = now.actors[k];
            if (std::abs(a.x - o.x) > 1 || std::abs(a.y - o.y) > 1 || std::abs(a.tile - o.tile) > 48) continue;
            int one = -1, two = -2;
            for (auto& p : parts) { if (p.owner == int(i)) one = p.palette; if (p.owner == int(k)) two = p.palette; }
            if (one != two) continue;
            for (auto& p : parts) if (p.owner == int(k)) p.owner = int(i);
            bottom[i] = std::max(bottom[i], bottom[k]);
            break;
        }
        for (size_t i = 0; i < now.actors.size(); i++) {
            const StageActor& a = now.actors[i];
            // How far the picture reaches below that line may change from frame to frame; the line itself moves calmly.
            int below = bottom[i] - a.y >= 0 && bottom[i] - a.y < 60 ? bottom[i] - a.y : 0;
            for (auto& k : people_) if (k.id == a.id && std::fabs(k.x - camX - float(a.x)) < 28) { below = std::max(k.below - 1, std::min(k.below + 1, below)); break; }
            foot.push_back(float(a.y + below)); middle.push_back(float(a.x)); role.push_back(0);
        }
    }
    poses_[1].swap(poses_[0]); poses_[0] = now.actors;
    // Everything else: pieces that touch belong together and stand on their lowest line.
    for (size_t i = 0; i < parts.size(); i++) if (parts[i].owner < 0) {
        const int id = int(foot.size());
        std::vector<size_t> todo{i};
        parts[i].owner = id;
        int bottom = -1000, left = 1000, right = -1000, many = 0;
        const int block = parts[i].tile >> 4;
        bool same = true;
        auto kind = [&](const Part& p) { return !fight ? 0 : p.tile < 4 ? 1 : p.tile < 8 ? 2 : p.size == 8 && p.tile >= 0x100 ? 3 : 0; };
        const int which = kind(parts[i]);
        while (!todo.empty()) {
            const Part p = parts[todo.back()]; todo.pop_back();
            bottom = std::max(bottom, p.y + p.size); left = std::min(left, p.x); right = std::max(right, p.x + p.size);
            many++; same &= p.tile >> 4 == block;
            for (size_t j = 0; j < parts.size(); j++) {
                Part& q = parts[j];
                if (q.owner >= 0 || kind(q) != which) continue;
                if (which == 2 && std::abs(q.x - p.x) < 80 && std::abs(q.y - p.y) < 80) { q.owner = id; todo.push_back(j); continue; }      // the corners of one frame
                if (q.palette == p.palette && q.x <= p.x + p.size && p.x <= q.x + q.size && q.y <= p.y + p.size && p.y <= q.y + q.size) { q.owner = id; todo.push_back(j); }
            }
        }
        foot.push_back(float(bottom)); middle.push_back((left + right) / 2.f);
        role.push_back(which ? 2 : fight && !(same && block >= 4 && many >= 5) ? 1 : 0);
    }
    // Sprites sit one line lower against the map than their number says.
    f.sprites.clear();
    std::vector<StageSpriteVertex> edges, tops;
    struct Place { float x0, y0, x1, y1, depth; };
    std::vector<Place> placed;                      // the figures so far
    const bool round = solid;
    f.figs.clear(); f.figureRows = 0;
    int atX = 0, atY = 0, rowH = 0;                // where the next figure goes in their common picture
    auto face = [](std::vector<StageSpriteVertex>& to, const StageSpriteVertex& a, const StageSpriteVertex& b, const StageSpriteVertex& c, const StageSpriteVertex& d) { to.insert(to.end(), {a, b, c, a, c, d}); };
    std::vector<Known> people;
    std::vector<int> who(size_t(320 * 320));        // per group: which pixel of which tile is seen at a place; -1: none
    for (size_t g = 0; g < foot.size(); g++) {
        int x0 = 1000, y0 = 1000, x1 = -1000, y1 = -1000;
        for (auto& p : parts) if (p.owner == int(g)) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x + p.size); y1 = std::max(y1, p.y + p.size); }
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw <= 0 || gh <= 0 || gw > 318 || gh > 318) continue;
        std::fill(who.begin(), who.begin() + long((gw + 2) * (gh + 2)), -1);
        auto spot = [&](int x, int y) -> int& { return who[size_t((y - y0 + 1) * (gw + 2) + x - x0 + 1)]; };
        for (size_t i = parts.size(); i-- > 0; ) {  // the first ones are in front
            const Part& p = parts[i];
            if (p.owner != int(g)) continue;
            for (int y = 0; y < p.size; y++) for (int x = 0; x < p.size; x++) {
                const int sx = p.flip & 1 ? p.size - 1 - x : x, sy = p.flip & 2 ? p.size - 1 - y : y;
                const int tx = ((p.tile & 15) * 8 + sx) & 127, ty = (((p.tile >> 4 & 15) * 8 + sy) & 127) + (p.tile & 0x100 ? 128 : 0);
                if (objects_[size_t(ty * 128 + tx)]) spot(p.x + x, p.y + y) = p.palette << 16 | ty << 8 | tx;
            }
        }
        // Somebody whom the game itself does not show, because the floor or everything else is drawn over them, is not there yet.
        int drawn = 0, seen = 0, veiled = 0;
        for (auto& p : parts) if (p.owner == int(g)) for (int y = 0; y < p.size; y++) for (int x = 0; x < p.size; x++) {
            const int px = p.x + x, py = p.y + y;
            if (px < 0 || px > 255 || py < 0 || py > 223 || flatLine(py) || spot(px, py) < 0) continue;
            const int top = v->depth[py * 512 + px];
            if (now.third && (top == 49 || top == 35)) { veiled++; continue; }      // snow or mist in front says nothing
            drawn++;
            seen += top == 36 + 4 * p.level;
        }
        const float fx = camX + middle[g], fy = camY + foot[g] + 1;
        // That is decided when they appear. Later they only pass behind something, and must not blink.
        const int id = g < now.actors.size() ? now.actors[g].id : -1;
        Known me{id, fx, fy, 0, 0, g < now.actors.size() ? int(foot[g]) - now.actors[g].y : 0, seen > 0, false};
        me.shown |= veiled > 0 && drawn < 12;
        const Known* was = nullptr;
        for (auto& k : people_) if (k.id == id && std::fabs(k.x - fx) < 28 && std::fabs(k.y - fy) < 28 && (!was || std::fabs(k.x - fx) + std::fabs(k.y - fy) < std::fabs(was->x - fx) + std::fabs(was->y - fy))) was = &k;
        if (was) { me.shown |= was->shown; me.hidden = seen || drawn < 12 ? 0 : was->hidden + 1; }
        const bool lead = id >= 0 && now.lead && std::fabs(fx + left - now.leadX) < 10 && std::fabs(fy + top - now.leadY) < 14;
        const Place* host = nullptr;                // whom an effect, a number or the frame belongs to
        if (role[g]) {
            float best = 1e9f;
            const float mx = float(x0 + x1) / 2, my = float(y0 + y1) / 2;
            for (auto& p : placed) { const float dx = std::max({p.x0 - mx, mx - p.x1, 0.f}), dy = std::max({p.y0 - my, my - p.y1, 0.f}), far = (dx + dy) * 8 + std::fabs((p.x0 + p.x1) / 2 - mx) + std::fabs((p.y0 + p.y1) / 2 - my); if (far < best) { best = far; host = &p; } }
            if (host && role[g] == 1 && best > 500) host = nullptr;
            if (host) me.shown = true;
            if (role[g] == 2) me.shown = true;
        }
        if (!lead && !role[g] && me.hidden > 150) me.shown = false;      // gone for good, such as below the floor
        if (!me.shown && drawn < 12 && !drawn) me.shown = was && was->shown;
        if (!me.shown) { people.push_back(me); continue; }
        // On stairs a step forward and up: the same place in the picture, but clear of the steps.
        float ground = level(fx, fy - 3), z = ground + (ramp(fx, fy - 3) ? 12.f : 0.f);
        // The game says who is in front. Someone it draws over a thing, though they stand further back, like a
        // merchant in a tent, comes forward to that thing's front, along the line of sight.
        {
            int before = 0, behind = 0;
            float reach = 0;
            for (auto& p : parts) if (p.owner == int(g)) for (int sy = 4; sy < p.size; sy += 8) for (int sx = 4; sx < p.size; sx += 8) {
                if (spot(p.x + sx, p.y + sy) < 0) continue;
                const int cx = int(std::floor((camX + float(p.x + sx)) / PX)), cy = int(std::floor((camY + float(p.y + sy + 1)) / PX));
                if (cx < 0 || cy < 0 || cx >= m.w || cy >= m.h) continue;
                const size_t c = size_t(cy * m.w + cx);
                if (m.front[c] <= fy + z) continue;
                if (m.hides[c] && p.level < 3) behind++; else { before++; reach = std::max(reach, m.front[c]); }
            }
            const float step = reach + 0.5f - fy - z;
            if (before > behind && step > 0 && step < 112) { z += step; ground += step; }
        }
        // Forward at once, or they would be hidden for a moment; back only softly, as many go to and fro at an edge.
        if (was && was->placed) { const float to = z, before = was->y + was->z; if (fy + to < before - 3) { z = std::max(to, before - 2.f - fy); ground += z - to; } }
        if (host) { z = host->depth + (role[g] == 1 ? 1.f : 0.f) - fy; ground = level(fx, fy - 3); }
        me.z = z; me.placed = !host;
        people.push_back(me);
        const float y = fy + z, deep = 3;
        if (!role[g]) placed.push_back({float(x0), float(y0), float(x1), float(y1), y});
        auto X = [&](int x) { return camX + float(x); };
        auto Z = [&](int y) { return z + foot[g] - float(y); };
        auto next = [](int a, int b, int step) { return a >= 0 && b >= 0 && (b - a == step); };
        bool drawn_ = false;
        if (round && role[g] != 2) {
            // The cartoon style: the figure is put together, enlarged four times with smooth outlines, and gets a
            // relief for the light, as deep as it is far from its outline.
            constexpr int N = 4, RIM = 1;
            const int fw = gw + 2, tw = (gw + RIM * 2) * N, th = (gh + RIM * 2) * N;
            if (atX + tw > StageFrame::ATLAS) { atX = 0; atY += rowH; rowH = 0; }
            if (tw <= StageFrame::ATLAS && atY + th <= StageFrame::ATLAS) {
                drawn_ = true;
                std::vector<int> small(size_t(fw * (gh + 2)), -1);
                for (int j = 0; j < gh; j++) for (int i = 0; i < gw; i++) {
                    const int c = who[size_t((j + 1) * fw + i + 1)];
                    if (c >= 0) small[size_t((j + 1) * fw + i + 1)] = (c >> 16) * 16 + objects_[size_t((c >> 8 & 255) * 128 + (c & 255))];
                }
                // Most poses have been seen before.
                uint64_t key = 1469598103934665603ull;
                auto add = [&](uint64_t k) { key = (key ^ k) * 1099511628211ull; };
                add(uint64_t(gw) << 20 | uint64_t(gh) << 4 | uint64_t(role[g]));
                for (int c : small) add(c < 0 ? 0xFFFFFFull : uint64_t(c) << 16 | v->colors[128 + (c & 127)]);
                if (smooth_.size() > 160) smooth_.clear();
                Smooth& ready = smooth_[key];
                std::vector<float>& far = ready.high;
                const bool fresh = ready.picture.empty();
                std::vector<int> big;
                if (fresh) {
                ready.picture.assign(size_t(tw * th), 0);
                big = small;
                int bw = fw, bh = gh + 2;
                for (int pass = 0; pass < 2; pass++) {
                    std::vector<int> two(size_t(bw * bh * 4));
                    for (int j = 0; j < bh; j++) for (int i = 0; i < bw; i++) {
                        const int e = big[size_t(j * bw + i)];
                        const int u = j ? big[size_t((j - 1) * bw + i)] : e, d = j + 1 < bh ? big[size_t((j + 1) * bw + i)] : e, l = i ? big[size_t(j * bw + i - 1)] : e, r = i + 1 < bw ? big[size_t(j * bw + i + 1)] : e;
                        int* o = &two[size_t(j * 2 * bw * 2 + i * 2)];
                        const bool edge = u != d && l != r;
                        o[0] = edge && l == u ? l : e; o[1] = edge && u == r ? r : e;
                        o[bw * 2] = edge && l == d ? l : e; o[bw * 2 + 1] = edge && d == r ? r : e;
                    }
                    big.swap(two); bw *= 2; bh *= 2;
                }
                constexpr float THICK = 7;
                std::vector<float> soft(small.size(), 0);
                far.assign(small.size(), 0);
                for (size_t i = 0; i < far.size(); i++) far[i] = small[i] >= 0 ? 99.f : 0.f;
                for (int j = 1; j <= gh; j++) for (int i = 1; i <= gw; i++) { float& d = far[size_t(j * fw + i)]; if (d > 0) d = std::min({d, far[size_t(j * fw + i - 1)] + 1, far[size_t((j - 1) * fw + i)] + 1, far[size_t((j - 1) * fw + i - 1)] + 1.41f, far[size_t((j - 1) * fw + i + 1)] + 1.41f}); }
                for (int j = gh; j > 0; j--) for (int i = gw; i > 0; i--) { float& d = far[size_t(j * fw + i)]; if (d > 0) d = std::min({d, far[size_t(j * fw + i + 1)] + 1, far[size_t((j + 1) * fw + i)] + 1, far[size_t((j + 1) * fw + i + 1)] + 1.41f, far[size_t((j + 1) * fw + i - 1)] + 1.41f}); }
                for (auto& d : far) { const float t = 1 - std::min(1.f, d / THICK); d = role[g] ? 0 : std::sqrt(1 - t * t); }
                for (int pass = 0; pass < 3; pass++) {
                    for (int j = 1; j <= gh; j++) for (int i = 1; i <= gw; i++) {
                        float sum = 0;
                        for (int k = 0; k < 9; k++) sum += far[size_t((j + k / 3 - 1) * fw + i + k % 3 - 1)];
                        soft[size_t(j * fw + i)] = sum / 9;
                    }
                    far.swap(soft);
                }
                }
                auto high = [&](float px, float py) {       // in pixels from the first one of the border
                    px = std::max(0.f, std::min(float(fw) - 1.01f, px)); py = std::max(0.f, std::min(float(gh) + 0.99f, py));
                    const int i = int(px), j = int(py);
                    const float a = px - float(i), b = py - float(j);
                    return (far[size_t(j * fw + i)] * (1 - a) + far[size_t(j * fw + i + 1)] * a) * (1 - b) + (far[size_t((j + 1) * fw + i)] * (1 - a) + far[size_t((j + 1) * fw + i + 1)] * a) * b;
                };
                if (f.figures.size() != size_t(StageFrame::ATLAS * StageFrame::ATLAS)) f.figures.assign(size_t(StageFrame::ATLAS * StageFrame::ATLAS), 0);
                const int bw = fw * N;
                if (fresh) for (int j = 0; j < th; j++) for (int i = 0; i < tw; i++) {
                    int c = big[size_t(j * bw + i)];
                    const bool solid_ = c >= 0;
                    // Beyond the outline the colour goes on, so that nothing dark or light bleeds in.
                    for (int k = 0; k < 16 && c < 0; k++) {
                        static const int8_t dx[16] = {1, -1, 0, 0, 1, 1, -1, -1, 2, -2, 0, 0, 2, 2, -2, -2}, dy[16] = {0, 0, 1, -1, 1, -1, 1, -1, 0, 0, 2, -2, 2, -2, 2, -2};
                        const int x = i + dx[k], y_ = j + dy[k];
                        if (x >= 0 && y_ >= 0 && x < tw && y_ < th) c = big[size_t(y_ * bw + x)];
                    }
                    uint32_t rgba = 0;
                    if (c >= 0) {
                        const int k = v->colors[128 + (c & 127)];
                        rgba = uint32_t((k & 31) * 255 / 31) | uint32_t((k >> 5 & 31) * 255 / 31) << 8 | uint32_t((k >> 10 & 31) * 255 / 31) << 16;
                        if (solid_) rgba |= uint32_t(std::min(255.f, 128 + 127 * high((float(i) + 0.5f) / N - 0.5f, (float(j) + 0.5f) / N - 0.5f))) << 24;
                    }
                    ready.picture[size_t(j * tw + i)] = rgba;
                }
                for (int j = 0; j < th; j++) std::memcpy(&f.figures[size_t((atY + j) * StageFrame::ATLAS + atX)], &ready.picture[size_t(j * tw)], size_t(tw) * 4);
                // A surface that bulges with the relief.
                int pal = 0;
                for (auto& p : parts) if (p.owner == int(g)) pal = p.palette;
                const float bulge = role[g] ? 0.f : 4.f;
                for (int j = 0; j < gh + 2; j += 2) for (int i = 0; i < gw + 2; i += 2) {
                    const int e = std::min(i + 2, gw + 2), w_ = std::min(j + 2, gh + 2);
                    bool any = false;
                    for (int q = std::max(0, j - 1); q < std::min(gh + 2, w_ + 1); q++) for (int k = std::max(0, i - 1); k < std::min(fw, e + 1); k++) any |= small[size_t(q * fw + k)] >= 0;
                    if (!any) continue;
                    auto at = [&](int k, int q) { return StageSpriteVertex{X(x0 - 1 + k), y + bulge * (high(float(k) - 0.5f, float(q) - 0.5f) - 0.5f), Z(y0 - 1 + q), float(atX + k * N), float(atY + q * N), float(pal), ground}; };
                    face(f.figs, at(i, j), at(e, j), at(e, w_), at(i, w_));
                }
                atX += tw + 2; rowH = std::max(rowH, th + 2);
                f.figureRows = std::min(StageFrame::ATLAS, atY + rowH);
            }
        }
        for (int py = y0; py < y1; py++) {
            for (int kind = 0; kind < 2; kind++)    // 0: the front, 1: upper edges
                if (kind && (role[g] == 2 || drawn_)) break;
                else for (int px = x0, from = x0, step = 0, open = 0; px <= x1; px++) {
                    const bool on = px < x1 && spot(px, py) >= 0 && (!kind || spot(px, py - 1) < 0);
                    bool goes = open && on;
                    if (goes) {
                        const int d = spot(px, py) - spot(px - 1, py);
                        if (px - from == 1 && (d == 1 || d == -1)) step = d;
                        goes = next(spot(px - 1, py), spot(px, py), step) && step;
                    }
                    if (open && !goes) {
                        const int c = spot(from, py), n = px - from;
                        const float pal = float((c >> 16) + kind * 8 + (drawn_ ? 64 : 0)), v = float(c >> 8 & 255) + 0.5f, dir = n > 1 ? float(step) : 1.f;
                        const float u0 = float(c & 255) + (dir > 0 ? 0.001f : 0.999f), u1 = u0 + dir * (float(n) - 0.002f);
                        if (kind) face(edges, {X(from), y - deep, Z(py), u0, v, pal, ground}, {X(px), y - deep, Z(py), u1, v, pal, ground}, {X(px), y, Z(py), u1, v, pal, ground}, {X(from), y, Z(py), u0, v, pal, ground});
                        else face(role[g] == 2 ? tops : f.sprites, {X(from), y, Z(py), u0, v, pal, ground}, {X(px), y, Z(py), u1, v, pal, ground}, {X(px), y, Z(py + 1), u1, v, pal, ground}, {X(from), y, Z(py + 1), u0, v, pal, ground});
                        open = 0;
                    }
                    if (on && !open) { open = 1; from = px; step = 0; }
                }
        }
        if (role[g] != 2 && !drawn_) for (int side = -1; side <= 1; side += 2) for (int px = x0; px < x1; px++) for (int py = y0; py < y1; py++) {
            const int c = spot(px, py);
            if (c < 0 || spot(px + side, py) >= 0) continue;
            const float E = X(side < 0 ? px : px + 1), pal = float((c >> 16) + 16), u = float(c & 255) + 0.5f, v = float(c >> 8 & 255) + 0.5f;
            face(edges, {E, y - deep, Z(py), u, v, pal, ground}, {E, y, Z(py), u, v, pal, ground}, {E, y, Z(py + 1), u, v, pal, ground}, {E, y - deep, Z(py + 1), u, v, pal, ground});
        }
    }
    people_.swap(people);
    f.edges = f.sprites.size();
    f.sprites.insert(f.sprites.end(), edges.begin(), edges.end());
    f.tops = f.sprites.size();
    f.sprites.insert(f.sprites.end(), tops.begin(), tops.end());

    f.camX = camX; f.camY = camY;
    f.focusX = camX + 128; f.focusY = camY + 116;
    // The height follows the ground under the leader, not whatever passes the middle of the picture.
    if (now.lead) ground_ = level(now.leadX - left, now.leadY - top - 2);
    f.focusZ = ground_;

    f.marks = marks;
    for (auto& k : f.marks) { k.x -= left; k.y -= top; k.z = level(k.x, k.y); k.y += k.z; }

    // ---- text and panels ----
    f.flat.assign(256 * 224, 0);
    f.anyFlat = false;
    for (int y = 0; y < 224; y++) {
        const bool all = flatLine(y);
        for (int x = 0; x < 256; x++) {
            const int d = v->depth[y * 512 + x];
            if (!all && !((now.third != 1 && d == 49) || (now.third == 0 && d == 35))) continue;
            const int c = picture[y * w + x];
            f.flat[size_t(y * 256 + x)] = 0xFF000000u | uint32_t((c & 31) * 255 / 31) << 16 | uint32_t((c >> 5 & 63) * 255 / 63) << 8 | uint32_t((c >> 11) * 255 / 31);
            f.anyFlat = true;
        }
    }
    why_ = "3D";
    return true;
}
