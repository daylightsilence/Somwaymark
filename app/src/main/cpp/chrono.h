#pragma once
#include <map>
#include <memory>
#include "route.h"
#include "stage.h"

// Chrono Trigger (USA).
class Chrono : public RouteGame, public StageGame {
public:
    ~Chrono() override { stop(); }
    bool init(const uint8_t* rom, size_t size) override;
    const char* name() const override { return "Chrono Trigger"; }
    const char* gaugeName() const override { return "Battle gauge always full"; }
    StageGame* stage() override { return this; }
    void stageNow(const uint8_t* ram, int place, StageNow& now) override;
    bool stageMap(const uint8_t* ram, const StageNow& now, StageInput& in) override;
    const char* expNote() const override { return "The experience arrives with your next won battle."; }
    bool addGold(uint8_t* wram, int amount) override;
    bool addExp(uint8_t* wram, int amount) override;
    std::string beatTitle(int index) const override;
    int beatCount() const override;

    static std::vector<uint8_t> unpack(const std::vector<uint8_t>& rom, size_t at);   // the game's compression

protected:
    void cheats(uint8_t* wram) override;
    View view(const uint8_t* wram) const override;
    int storyStep(const uint8_t* wram) const override;
    std::vector<Spot> goals(int step, const Snapshot& s) const override;
    std::vector<std::pair<std::string, std::vector<Spot>>> sideGoals(const Snapshot& s) const override;
    std::vector<Way> ways(const Spot& at, const Snapshot& s) const override;
    Field field(const Spot& at, const Snapshot& s) const override;
    bool follow(const uint8_t* wram, int id, float& x, float& y) const override;
    std::vector<Spot> chests(const uint8_t* wram, int map) const override;
    uint32_t storyHash(const uint8_t* wram) const override;
    std::string debugExtra(const uint8_t* wram) const override;
    void begin() override;

private:
    struct Scene {                                 // the event script of one place
        std::vector<uint8_t> code;                 // 16 function pointers for each object, then the commands
        int objects = 0;
        std::vector<bool> party;                   // objects that are the heroes
        bool isX[256] = {}, isY[256] = {};         // variables that hold the leader's tile
    };
    struct Need { int at, value, how; bool want; };        // a variable in bank $7F that has to change before this runs
    struct Path { size_t at; int story, x0, x1, y0, y1; bool idle; std::vector<Need> needs; };   // the leader's tile when this runs
    struct Hit { bool go; int value, x, y; Path when; bool sets = false; };     // sets the story, goes to a place, or (sets) does what was looked for
    struct Grid { int w = 0, h = 0; std::vector<uint8_t> wall; };

    int b(size_t o) const { return o < rom_.size() ? rom_[o] : 0; }
    int w(size_t o) const { return b(o) | b(o + 1) << 8; }
    size_t far(size_t o) const { return size_t(w(o) | (b(o + 2) & 0x3F) << 16); }
    static int length(const std::vector<uint8_t>& c, size_t at);
    static size_t function(const Scene& s, int object, int number);
    void walk(const Scene& s, int object, int number, const uint8_t* ram, int story, bool loose, std::vector<Hit>& out, bool here = false, const Need* watch = nullptr) const;
    std::vector<Spot> setters(const Need& n, int map, const Snapshot& s, int depth) const;
    Spot source(const Scene& s, int map, int object, int number, const Hit& h, const Snapshot& snap) const;
    static bool playing(const uint8_t* r);

    std::vector<uint8_t> rom_;
    mutable int sweeps_ = 0;                       // searches through all places so far, for one goal
    bool ready_ = false;                           // the rest is only touched on the search thread
    std::vector<Scene> scenes_;
    std::vector<std::pair<int, int>> setsStory_;   // each command that moves the story on: value, place
    std::vector<uint8_t> doors_[8];                // entrances of the world maps
    mutable std::map<int, std::shared_ptr<Grid>> grids_;

    bool inFight_ = false, counting_ = false;
    int lastExp_ = 0, owedExp_ = 0;
};
