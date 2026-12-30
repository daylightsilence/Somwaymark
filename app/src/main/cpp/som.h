// Secret of Mana (USA) support: cheats, story tracking, route finding and markers.
// Pure logic, no Android or emulator dependency: it is handed the ROM bytes and the
// console's 128 KiB of work RAM.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "module.h"

namespace som {

using Flags = std::array<uint8_t, 256>;

struct Pos { int map = -1, x = 0, y = 0, layer = 0; };   // tile coordinates

// What a script can do, as far as the markers care.
struct ScriptInfo {
    std::vector<int> warps;       // door ids; 0x10000|n = world map spot n
    std::vector<uint8_t> writes;  // event flags the script changes
    std::vector<uint8_t> raises;  // those that get a higher value than they have now
    bool mayStay = false;         // some path through the script ends without a warp
};

// A flag has to lie between lo and hi, or outside of that.
struct Need {
    int flag, lo, hi; bool outside;
    bool met(int v) const { return (v >= lo && v <= hi) != outside; }
    bool operator==(const Need& o) const { return flag == o.flag && lo == o.lo && hi == o.hi && outside == o.outside; }
};
// All that a script could do, each with the conditions that do not hold yet.
struct ScriptPaths {
    struct Change { int flag, from, to; std::vector<Need> needs; };
    struct Warp { int to; std::vector<Need> needs; };
    std::vector<Change> changes;
    std::vector<Warp> warps;
};

struct Entity { int flag, lo, hi, x, y, layer, type, event; };

struct MapGrid {
    int w = 0, h = 0, w2 = 0, h2 = 0, base = 0xC0, entry = 0;
    std::vector<uint8_t> tiles[2];           // 128 x 128 each
    std::array<uint32_t, 256> attr[2]{};     // b0 | b1<<8 | b2<<16 | b3<<24
    bool ok = false;
};

class Rom {
public:
    bool load(const uint8_t* data, size_t size);
    bool valid() const { return valid_; }
    uint8_t b(uint32_t a) const { size_t o = a & 0x1FFFFF; return o < d_.size() ? d_[o] : 0; }
    int w(uint32_t a) const { return b(a) | b(a + 1) << 8; }
    std::vector<int> triggers(int map) const;            // trigger words, entry trigger included
    std::vector<Entity> entities(int map) const;
    ScriptInfo script(int event, const Flags* flags) const;
    ScriptPaths paths(int event, const Flags& flags) const;
    bool entryTrigger(int map) const { return headerByte3(map) & 4; }
    Pos door(int id) const;
    int landing(int cell) const;                         // map reached by landing in a 256 px cell
    Pos landingPos(int cell) const;
    MapGrid grid(int map, const Flags& flags) const;
    int headerByte3(int map) const;
private:
    std::vector<uint8_t> d_;
    bool valid_ = false;
    void piece(int id, uint8_t* mem, int dest, int& w, int& h) const;
};

struct Goal {
    std::string title;
    std::vector<int> maps;
    std::vector<int> flags;      // scripts that change one of these are what we look for
    std::vector<int> bosses;     // maps whose boss must be beaten
    std::vector<int> events;     // set: exactly these scripts, on any map, instead of `maps` and `flags`
};

struct Route {
    bool found = false;
    int cost = 0;
    bool here = false;           // the goal itself is on the current map
    bool exact = false;          // the goal's position is known, not only its map
    int event = -1;              // event of the goal object, to follow it when it walks
    int trigger = -1;            // trigger list index of the exit to take
    bool returnTile = false;     // leave through a "back outside" tile
    bool viaObject = false;      // the way on is a person or object (a cannon, a ferry)
    int x = 0, y = 0, layer = 0; // tile to mark on the current map
    int goalMap = -1;
    std::vector<int> flyCells;   // world cells to land in when Flammie is the way
    bool first = false;          // not the goal itself, but what has to be done before it
    int gate = -1, gateWarp = -1;    // the first script on the way that does not let one pass yet, and where it leads
};

class Game : public GameModule {
public:
    ~Game() override;
    bool init(const uint8_t* rom, size_t size) override;
    const char* name() const override { return "Secret of Mana"; }
    const char* gaugeName() const override { return "Every attack at 100%"; }
    const char* expNote() const override { return "Level ups arrive after the next enemy you defeat."; }
    bool supported() const { return rom_.valid(); }
    void frame(uint8_t* wram) override;                                 // once per emulated frame, before drawing
    void draw(uint16_t* fb, int w, int h, int pitchPixels) override;    // RGB565
    void reset() override;                                              // after loading a state
    bool addGold(uint8_t* wram, int amount) override;
    bool addExp(uint8_t* wram, int amount) override;
    std::string status() override;                                      // objective text for the UI
    std::string debugInfo(const uint8_t* wram) override;
    int beat() const override { return beatShown_; }
    void setBeat(int index) override;                                   // -1 = automatic
    void refreshBeat(const uint8_t* wram) override { if (rom_.valid()) beatShown_ = currentBeat(wram); }
    bool automatic() const { return forced_ < 0; }
    std::string beatTitle(int index) const override;
    int beatCount() const override;
    bool pinHere(const uint8_t* wram) override;                         // correct the current step's marker
    void clearPin() override;
    std::string pins() override;
    void loadPins(const std::string& text) override;

    // exposed for tests
    int currentBeat(const uint8_t* wram) const;
    Route find(const Pos& from, const MapGrid& live, const Pos& saved, const Goal& goal, const Flags& flags,
               bool strict, bool air) const;
    const Rom& rom() const { return rom_; }

private:
    struct Marker { bool on = false; int x = 0, y = 0, layer = 0, event = -1; bool chest = false; };
    struct Shot { Pos from; MapGrid live; Pos saved; Flags flags; Goal story; std::vector<Goal> sides;
                  bool wantStory, wantSide, flammie, air = false; Pos pin; bool hasPin; };
    struct Result { Route story, side; std::string sideTitle; };

    Goal goalFor(int beat, const Flags& f) const;
    // What opens the way: from conditions that do not hold back to scripts that can be started now.
    struct Source { int map; bool entity; Entity e; };
    using Paths = std::map<int, ScriptPaths>;
    const std::map<int, std::vector<Source>>& sources() const;
    std::vector<Need> missing(const Goal& goal, const Flags& f, Paths& paths) const;
    Goal before(std::vector<Need> needs, const Flags& f, Paths& paths) const;
    const ScriptPaths& pathsOf(int event, const Flags& f, Paths& paths) const;
    mutable std::map<int, std::vector<Source>> sources_;     // only used by the search thread
    std::vector<Goal> sideGoals(const uint8_t* wram) const;
    bool bossBeaten(int map, const Flags& f, bool& known) const;
    void startSearch(const uint8_t* wram, const Pos& p);
    void work(std::shared_ptr<Shot> s, uint32_t ticket);
    static MapGrid liveGrid(const uint8_t* wram, int base, int entry);

    Rom rom_;
    int forced_ = -1, beatShown_ = 0;
    // cheats
    uint32_t lastExp_[3] = {0, 0, 0};
    bool expValid_ = false;
    int expMap_ = -1;
    // search
    std::mutex m_;
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<uint32_t> ticket_{0};
    Result result_;
    uint32_t key_ = 0;
    int resultMap_ = -1;
    // per frame picture state
    uint32_t frames_ = 0;
    bool field_ = false, flying_ = false;
    int camX_ = 0, camY_ = 0, cam2X_ = 0, cam2Y_ = 0, mapW_ = 0, mapH_ = 0;
    float arrowX_ = 0, arrowY_ = 0, sideArrowX_ = 0, sideArrowY_ = 0;
    bool arrow_ = false, sideArrow_ = false;
    int flightX_ = 0, flightY_ = 0;
    bool flatMap_ = false;                             // the world map opened with Start in flight
    float mapX_ = 0, mapY_ = 0, sideMapX_ = 0, sideMapY_ = 0;
    Marker story_;
    std::vector<Marker> sides_;
    bool flammieOwned_ = false;
    struct Pin { int beat; Pos p; };
    std::vector<Pin> pins_;
    std::string status_;
};

// Grid search: cost from a tile to every tile. Solid tiles are expensive rather than
// impossible, because jumps, whip posts, bushes and locked doors all look solid.
std::vector<int> flood(const MapGrid& g, int x, int y, int layer);

}  // namespace som
