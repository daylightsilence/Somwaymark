#pragma once
#include "route.h"

// The Legend of Zelda: A Link to the Past (USA).
class Zelda : public RouteGame {
public:
    ~Zelda() override { stop(); }
    bool init(const uint8_t* rom, size_t size) override;
    const char* name() const override { return "A Link to the Past"; }
    const char* gaugeName() const override { return "Magic, arrows and bombs always full"; }
    const char* secondName() const override { return "Hearts always full"; }
    const char* moneyName() const override { return "rupees"; }
    const char* moneyAmounts() const override { return "50,200,500"; }
    bool hasExp() const override { return false; }
    const char* expNote() const override { return ""; }
    bool addGold(uint8_t* wram, int amount) override;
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

private:
    struct Door { int dir, column; float x, y; };
    int b(int bank, int addr) const { size_t o = size_t(bank & 0x7F) * 0x8000 + size_t(addr & 0x7FFF); return o < rom_.size() ? rom_[o] : 0; }
    int w(int bank, int addr) const { return b(bank, addr) | b(bank, addr + 1) << 8; }
    static bool playing(const uint8_t* r);
    static int part(int area);                      // which piece of the overworld
    Spot outside(int area, float x, float y) const;
    Spot person(int room, int kind) const;          // where a person or boss of a room stands
    std::vector<Spot> peopleOutside(int area, int kind, const uint8_t* ram) const;
    std::vector<Door> doors(int room) const;
    std::vector<uint8_t> rom_;
};
