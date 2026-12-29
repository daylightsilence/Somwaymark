// What the app asks of a supported game.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct StageMark;
class StageGame;

struct Settings {
    bool fullGauge = false, second = false;
    int expMultiplier = 1;
    bool story = true, side = true;
};

class GameModule {
public:
    virtual ~GameModule() = default;
    virtual bool init(const uint8_t* rom, size_t size) = 0;   // false: not this game
    virtual const char* name() const = 0;
    virtual const char* gaugeName() const = 0;                // text of the gauge cheat
    virtual const char* expNote() const = 0;
    virtual const char* secondName() const { return ""; }     // another cheat to switch on; empty: none
    virtual const char* moneyName() const { return "money"; }  // empty: the game has none
    virtual const char* moneyAmounts() const { return "1000,10000,100000"; }
    virtual bool hasExp() const { return true; }
    virtual void frame(uint8_t* wram) = 0;
    virtual void draw(uint16_t* fb, int w, int h, int pitchPixels) = 0;
    virtual StageGame* stage() { return nullptr; }            // for the 3D mod; none: it does not know this game
    virtual std::vector<StageMark> marks() const;             // the same markers for the 3D scene
    virtual void reset() = 0;                                 // after loading a state
    virtual bool addGold(uint8_t* wram, int amount) = 0;
    virtual bool addExp(uint8_t* wram, int amount) = 0;
    virtual std::string status() = 0;
    virtual std::string debugInfo(const uint8_t* wram) = 0;
    virtual int beat() const = 0;
    virtual void setBeat(int index) = 0;                      // -1: automatic
    virtual void refreshBeat(const uint8_t* wram) = 0;
    virtual std::string beatTitle(int index) const = 0;
    virtual int beatCount() const = 0;
    virtual bool pinHere(const uint8_t* wram) = 0;
    virtual void clearPin() = 0;
    virtual std::string pins() = 0;
    virtual void loadPins(const std::string& text) = 0;
    Settings settings;
};
