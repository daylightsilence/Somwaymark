// Runs a libretro SNES core and keeps its last picture and sound.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include "module.h"
#include "rewind.h"

class Host {
public:
    static Host& get();
    bool openCore(const char* path, std::string& error);
    bool loadGame(const uint8_t* rom, size_t size, std::string& error);
    void run(uint32_t pad);
    void unload();
    bool loaded() const { return loaded_; }
    double sampleRate() const { return rate_; }
    double fps() const { return fps_; }
    std::vector<uint8_t> saveState();
    bool loadState(const uint8_t* d, size_t n);
    void remember();                         // keeps this moment for going back
    void forget() { past_.clear(); moment_ = {}; }
    bool back();                             // a little earlier; false at the beginning
    std::vector<uint8_t> sram();
    std::vector<uint8_t> scene();            // all that the 3D mod sees at this moment, to look at it elsewhere
    void setSram(const uint8_t* d, size_t n);
    void resetGame();
    uint8_t* wram();
    std::vector<uint16_t> picture;           // RGB565, tightly packed
    int width = 0, height = 0;
    std::vector<int16_t> sound;              // stereo, for the last run()
    GameModule& game() { return *game_; }
    bool supported() const { return supported_; }
    // libretro callbacks
    void video(const void* data, unsigned w, unsigned h, size_t pitch);
    bool environment(unsigned cmd, void* data);
    uint32_t pad = 0;
private:
    void* lib_ = nullptr;
    bool loaded_ = false, inited_ = false;
    double rate_ = 32040, fps_ = 60.0988;
    std::vector<uint8_t> rom_;
    std::unique_ptr<GameModule> game_;
    bool supported_ = false;
    Rewind past_{24u << 20};
    std::vector<uint8_t> moment_;
};
