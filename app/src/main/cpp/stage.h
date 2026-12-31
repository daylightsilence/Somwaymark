// The 3D mod for Chrono Trigger and Lufia II: reads the map, the walls, the walking levels and the sprites from
// the console's memory after each frame and turns them into a scene. No drawing happens here.
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>
#include "../../../../core/view.h"

struct StageVertex { float x, y, z, u, v; float shade, kind; };       // map pixels; y: south, z: up; u, v: place in the map picture
enum StageKind { STAGE_GROUND = 0, STAGE_OBJECT = 1, STAGE_FILL = 2, STAGE_SIDE = 3 };    // SIDE: of something that stands; never see-through where its picture has a gap

struct StageMap {
    int w = 0, h = 0;                              // cells of 16 pixels
    std::vector<uint16_t> words;                   // 128 x 128 pairs: first and second layer
    std::vector<uint8_t> part;                     // 128 x 128: bit 0/1: this layer belongs to a standing object
    std::vector<uint8_t> mask;                     // the same for each of 1024 x 1024 pixels, without the ground inside a block
    std::vector<float> level;                      // height of the ground of each cell
    std::vector<float> front;                      // where the thing in a cell stands, south edge; 0: nothing
    std::vector<uint8_t> hides;                    // its picture is drawn over people
    std::vector<uint8_t> ramp;                     // stairs and slopes
    std::vector<StageVertex> verts;                // triangles; those that stand come after `standing`
    size_t standing = 0;
    bool outside = false;                          // under the open sky
    float uses[128] = {};                          // how much of the open floor has each colour
    bool dim = false;                              // made while the colours were still dark
};
struct StageSpriteVertex { float x, y, z, u, v, kind, floor; };     // kind: palette, +8: an upper edge, +16: a side
struct StageMark { float x, y, z; uint32_t rgb; float scale, angle; bool away; };
struct StageFrame {
    bool on = false;
    uint32_t number = 0;
    std::shared_ptr<const StageMap> map;
    std::vector<uint8_t> tiles, objects;           // colour numbers: 256 x 256 and 128 x 256
    uint32_t tilesStamp = 0, objectsStamp = 0;
    uint16_t colors[256] = {};
    float sun = 0, night = 0;                      // outside: by day, by night
    float bright = 1, addBg[3] = {}, halfBg = 1, addObj[3] = {}, halfObj = 1;
    float camX = 0, camY = 0, focusX = 0, focusY = 0, focusZ = 0;
    std::vector<StageSpriteVertex> sprites;        // triangles; the fronts, then from `edges` on what gives them depth
    static constexpr int ATLAS = 1024;
    std::vector<uint32_t> figures;                 // the cartoon style: smooth pictures of the figures, RGB and relief
    std::vector<StageSpriteVertex> figs;           // where they stand; u, v: in that picture
    int figureRows = 0;
    size_t edges = 0, tops = 0;                    // from `tops` on: over everything else, like the numbers of a fight
    std::vector<StageMark> marks;
    std::vector<uint32_t> flat;                    // 256 x 224, RGBA: text and panels, drawn on top
    bool anyFlat = false;
};

// ---- what a game has to tell ----
struct StageCell { int a = -1, b = -1; uint16_t wa[4] = {}, wb[4] = {}; bool wall = true, ramp = false; int plane = 0, hollow = 0; bool closed = false; };
    // a, b: number of the piece of picture on the first and second layer, below 1024, and its tile words: upper left,
    // upper right, lower left, lower right. plane: height of the floor, from 1 on, only as an order.
    // hollow: 1 closed, but without a wall around it, so perhaps water; 2 a hole or water, things fall into it.
    // closed: no part of the world one can be in, such as rock, water, or the inside of a wood.
struct StageInput { int w = 0, h = 0; std::vector<StageCell> cells; bool mixed = false, flat = false, dusk = false, rocky = false; };     // at most 64 x 64; mixed: blocks hold ground and things in one picture; flat: nothing stands; dusk: the dark around its rooms has a colour; rocky: closed ground lies flat even in the dark
struct StageActor { int tile, wide, tall, x, y, id = 0; };       // first sprite tile, size in tiles, middle and foot in the picture
struct StageNow {
    const char* why = nullptr;                     // set: no 3D now
    bool field = false;                            // walking about; not set: a fight on the map as it was
    int place = -1;
    std::vector<uint8_t> raw;                      // all that the map is made of, to notice changes
    float camX = 0, camY = 0;                      // upper left corner of the picture on the map
    int originX = 0, originY = 0;                  // first cell of the input, for maps larger than 64 x 64
    bool lead = false;
    float leadX = 0, leadY = 0;
    bool apart = false;                            // the second layer moves by itself here, now or later
    bool under = false;                            // the second layer lies far below and may lag behind a little
    int third = 0;                                 // third layer: 0 text, 1 mist or light, 2 mist with text in front
    std::vector<StageActor> actors;
};
class StageGame {
public:
    virtual ~StageGame() = default;
    virtual void stageNow(const uint8_t* ram, int place, StageNow& now) = 0;         // place: the one that is known, or -1
    virtual bool stageMap(const uint8_t* ram, const StageNow& now, StageInput& in) = 0;
};

class Stage {
public:
    static Stage& get();
    bool wanted = false;                           // set on the emulation thread
    std::atomic<bool> solid{false};                // smooth figures with a relief, for the cartoon style
    void reset();                                  // another game or state
    void moved() { camKnown_ = false; people_.clear(); }            // went back in time
    // After a frame. picture: 256 x 224 before markers were drawn on it.
    void frame(StageGame& game, const uint8_t* ram, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks);
    bool take(StageFrame& out, uint32_t& seen);    // for the drawing thread; false: nothing newer
    const char* why() const { return why_; }
    int64_t spot() const { return spot_; }         // number of the place and the part of it that is shown; -1: not walking about

    static std::shared_ptr<StageMap> build(const StageInput& input, const uint8_t* tiles, const uint8_t* wet, const uint32_t* tone, const uint16_t* colors);
private:
    bool compose(StageGame& game, const uint8_t* r, const WaymarkView* v, const uint16_t* picture, int w, int h, const std::vector<StageMark>& marks);
    std::mutex m_;
    StageFrame next_, work_;
    const char* why_ = "off";
    uint32_t number_ = 0;
    // The map as the field left it: fights use the same memory for other things.
    std::vector<uint8_t> raw_, rawTiles_, rawObjects_, tiles_, objects_;
    uint32_t tilesStamp_ = 0, objectsStamp_ = 0;
    std::vector<uint8_t> moving_;                  // tiles whose pixels change by themselves: water, lava
    std::vector<uint16_t> colors_;                 // to notice colours that change by themselves
    std::vector<uint8_t> lively_;
    int64_t spot_ = -1;
    uint64_t built_ = 0;                           // what the scene was made of
    int recheck_ = 0, rechecks_ = 0;               // frames until the map is worked out again, because something began to move
    int originX_ = 0, originY_ = 0;
    int place_ = -1, sinceChange_ = 0, good_ = 0;
    bool known_ = false, camKnown_ = false;
    float camX_ = 0, camY_ = 0, ground_ = 0;
    int lastH_ = 0, lastV_ = 0;
    int third_ = 0;
    struct Smooth { std::vector<float> high; std::vector<uint32_t> picture; };
    std::map<uint64_t, Smooth> smooth_;            // the cartoon style: poses that are ready
    int held_ = 0;                                 // frames without a world in them that were passed over
    int astray_ = 0;                               // frames of a fight with the layers apart
    struct Known { int id; float x, y, z; int hidden, below; bool shown, placed; };      // people and things of the last picture
    std::vector<Known> people_;
    std::vector<StageActor> roster_;               // who was there when a fight began
    std::vector<StageActor> poses_[2];             // the last two frames
    std::set<int> apart_;                          // places whose second layer moves by itself
    std::shared_ptr<const StageMap> map_;
};
