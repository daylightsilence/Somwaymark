// What the 3D mod needs to know about the last picture. Shared by the Snes9x core (built with
// core/patch.sh) and the app.
#pragma once
#include <stdint.h>
#define WAYMARK_VIEW 2
struct WaymarkView {
    uint32_t version;
    uint8_t mode[240];            // background mode of each line, 0xFF: dark
    uint8_t shown[240];           // $212C: layers on the main screen
    uint16_t map1[240];           // where the first layer's tile map was, in words
    uint16_t h1[240], v1[240], h2[240], v2[240];      // scroll of the first two layers
    uint8_t bright[240], how[240], math[240], fixed[240][3];      // light, $2130, $2131, fixed colour
    const uint16_t* colors;       // 256 of 15 bits
    const uint8_t* sprites;       // 544 bytes
    const uint8_t* video;         // 64 KB
    const uint8_t* depth;         // which layer won, 512 wide
    uint32_t tiles1, objTiles, objSecond;             // byte addresses
    uint8_t objSize;
};
