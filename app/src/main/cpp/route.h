// Shared by Chrono Trigger and Lufia II: a map of places, the way to the goal, and the markers.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "module.h"

struct Spot { int map = -1; float x = 0, y = 0; bool known = true; int id = -1; int extra = 0; };   // pixels; id: who to follow; extra: only a fallback
struct Way { Spot at, to; int cost = 0; std::string hint; };                         // a way from one map to another
struct Snapshot { std::vector<uint8_t> ram; uint32_t number = 0; };                  // the console's memory at one moment
using Field = std::function<int(float x, float y)>;                                  // walking cost to a place, in tiles

struct Found {
    bool found = false, here = false, exact = false;
    int cost = 0, goalMap = -1;
    Spot mark, goal, out;      // out: where the way first leaves the part of the world the party is in
    std::string hint;
};

struct View {                  // what the picture shows now
    bool show = false;         // walking about, no menu, text or fight
    int map = -1;
    float x = 0, y = 0;        // party, pixels
    float camX = 0, camY = 0;  // upper left corner of the picture
    float bottom = 214, top = 10;
    bool chart = false;        // the game's own map screen is open
};

class RouteGame : public GameModule {
public:
    ~RouteGame() override;
    void frame(uint8_t* wram) override;
    void draw(uint16_t* fb, int w, int h, int pitch) override;
    std::vector<StageMark> marks() const override;
    void reset() override;
    std::string status() override;
    std::string debugInfo(const uint8_t* wram) override;
    int beat() const override { return step_; }
    void setBeat(int index) override;
    void refreshBeat(const uint8_t* wram) override { step_ = pickStep(wram); }
    bool pinHere(const uint8_t* wram) override;
    void clearPin() override;
    std::string pins() override;
    void loadPins(const std::string& text) override;

    Found search(const Snapshot& s, const Spot& from, const std::vector<Spot>& goals) const;

protected:
    // Each game supplies these. The const ones may run on the search thread.
    virtual void cheats(uint8_t* wram) = 0;
    virtual View view(const uint8_t* wram) const = 0;
    virtual int storyStep(const uint8_t* wram) const = 0;
    virtual std::vector<Spot> goals(int step, const Snapshot& s) const = 0;
    virtual std::vector<std::pair<std::string, std::vector<Spot>>> sideGoals(const Snapshot& s) const = 0;
    virtual std::vector<Way> ways(const Spot& at, const Snapshot& s) const = 0;
    virtual Field field(const Spot& at, const Snapshot& s) const = 0;
    virtual bool follow(const uint8_t* wram, int id, float& x, float& y) const = 0;
    virtual std::vector<Spot> chests(const uint8_t* wram, int map) const = 0;
    virtual uint32_t storyHash(const uint8_t* wram) const = 0;
    virtual std::string debugExtra(const uint8_t* wram) const = 0;
    virtual int region(int) const { return 0; }              // parts of the world with a map screen of their own
    virtual bool chart(const uint8_t*, const Spot&, float&, float&) const { return false; }   // place on that screen
    virtual void begin() {}                                  // before the first search of a game
    void stop();
    uint32_t frames_ = 0;

private:
    int pickStep(const uint8_t* wram) const;
    struct Pin { int step; Spot at; };
    struct Result { Found story, side; std::string sideTitle; int map = -1; };
    std::vector<Pin> pins_;
    int forced_ = -1, step_ = 0;
    std::mutex m_;
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<uint32_t> ticket_{0};
    Result result_;
    uint32_t key_ = 0, asked_ = 0;
    int askedMap_ = -1, askedStep_ = -1;
    std::string status_;
    View view_;
    bool storyOn_ = false, sideOn_ = false;
    float storyX_ = 0, storyY_ = 0, sideX_ = 0, sideY_ = 0;
    std::vector<Spot> chests_, dots_;
};
