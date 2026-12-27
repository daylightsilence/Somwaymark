#pragma once
#include <map>
#include "route.h"

// Super Metroid (the Japanese and American versions are the same).
class Metroid : public RouteGame {
public:
    ~Metroid() override { stop(); }
    bool init(const uint8_t* rom, size_t size) override;
    const char* name() const override { return "Super Metroid"; }
    const char* gaugeName() const override { return "Missiles and Power Bombs always full"; }
    const char* secondName() const override { return "Energy always full"; }
    const char* moneyName() const override { return ""; }
    bool hasExp() const override { return false; }
    const char* expNote() const override { return ""; }
    bool addGold(uint8_t*, int) override { return false; }
    bool addExp(uint8_t*, int) override { return false; }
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
    bool follow(const uint8_t*, int, float&, float&) const override { return false; }
    std::vector<Spot> chests(const uint8_t* wram, int map) const override;
    uint32_t storyHash(const uint8_t* wram) const override;
    std::string debugExtra(const uint8_t* wram) const override;
    int region(int map) const override { return b(0x8F, map + 1); }
    bool chart(const uint8_t* wram, const Spot& s, float& x, float& y) const override;
    void begin() override;

private:
    struct Thing { int number; float x, y; };              // an item that can be collected
    struct Lock { int kind, number; float x, y; };         // a coloured door
    struct Place {
        int w = 0, h = 0;
        std::vector<uint8_t> block, extra;                 // kind of each block, and its number
        std::vector<Thing> things;
        std::vector<Lock> locks;
    };
    int b(int bank, int addr) const { size_t o = size_t(bank & 0x7F) * 0x8000 + size_t(addr & 0x7FFF); return o < rom_.size() ? rom_[o] : 0; }
    int w(int bank, int addr) const { return b(bank, addr) | b(bank, addr + 1) << 8; }
    bool isRoom(int p) const;
    std::vector<uint8_t> unpack(int bank, int addr) const;
    std::vector<int> states(int room) const;               // the last one is the usual one
    void lists(int room, Place& p) const;                  // things and locks
    static bool taken(const uint8_t* r, int number) { return r[0xD870 + (number >> 3 & 31)] >> (number & 7) & 1; }

    std::vector<uint8_t> rom_;
    bool ready_ = false;                                   // the places are only touched on the search thread
    std::map<int, Place> places_;
};
