#pragma once
#include <mutex>
#include "route.h"
#include "stage.h"

// Lufia II: Rise of the Sinistrals (USA).
class Lufia : public RouteGame, public StageGame {
public:
    ~Lufia() override { stop(); }
    bool init(const uint8_t* rom, size_t size) override;
    const char* name() const override { return "Lufia II"; }
    const char* gaugeName() const override { return "IP gauge always full"; }
    const char* secondName() const override { return "No random battles on the world map"; }
    StageGame* stage() override { return this; }
    void stageNow(const uint8_t* ram, int place, StageNow& now) override;
    bool stageMap(const uint8_t* ram, const StageNow& now, StageInput& in) override;
    const char* expNote() const override { return "Level ups arrive after your next won battle."; }
    bool addGold(uint8_t* wram, int amount) override;
    bool addExp(uint8_t* wram, int amount) override;
    std::string beatTitle(int index) const override;
    int beatCount() const override;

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

private:
    enum Kind { Ready, Story, Person, Zone };
    struct Run {                                   // what one script does with the flags as they are
        int map = 0, number = 0; Kind kind = Ready;
        std::vector<int> sets;                     // story flags
        struct Go { int map, story, place; };      // story -1: through exit `place` of this map
        std::vector<Go> goes;
    };
    int b(size_t o) const { return o < rom_.size() ? rom_[o] : 0; }
    int w(size_t o) const { return b(o) | b(o + 1) << 8; }
    size_t record(int map) const;
    size_t table(int map, int offset) const;       // first row, or 0
    void walk(Run& out, size_t base, size_t at, const uint8_t* flags, int& budget, int depth) const;
    std::vector<Run> runs(const Snapshot& s) const;
    std::vector<Spot> sources(const std::vector<Run>& all, const Run& r, const Snapshot& s, int depth) const;
    Spot place(int map, int number) const;
    const std::vector<Run>& known(const Snapshot& s) const;      // runs(), kept for one search
    bool exitRow(int map, int number, Way& out) const;
    void arrivals(const std::vector<Run>& all, const Run::Go& g, int from, int depth, std::vector<Spot>& out) const;
    static bool playing(const uint8_t* r);

    std::vector<uint8_t> rom_;
    mutable std::vector<Run> runs_;                // only touched on the search thread
    mutable uint32_t runsOf_ = 0;
    int originX_ = 0, originY_ = 0, originOf_ = -1;      // the part of a large map that is shown in 3D
    bool inFight_ = false;
    int lastExp_ = 0;
};
