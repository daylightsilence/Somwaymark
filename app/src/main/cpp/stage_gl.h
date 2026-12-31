// Draws the scene of stage.h with OpenGL ES 3.
#pragma once
#include <cstdint>
#include <string>
#include "stage.h"

struct StageLook { float yaw = 0, pitch = 50, zoom = 1; bool blur = true, flair = true, poly = false; };     // degrees; poly: painted surfaces, two-tone light and ink outlines instead of pixels

class StageGl {
public:
    static StageGl& get();
    void lost() { ready_ = tried_ = polyTried_ = polyReady_ = false; seen_ = 0; }                  // a new drawing surface: everything is gone
    bool draw(int width, int height, const StageLook& look);   // false: nothing drawn, show the usual picture
    static std::string state();                  // what went wrong on this device; empty: nothing
private:
    bool setup();
    bool sizes(int w, int h, bool poly);
    bool cartoon();
    void bake();
    void world(const float* mvp, const StageLook& look);
    bool ready_ = false, tried_ = false;
    StageFrame f_;
    uint32_t seen_ = 0, tilesStamp_ = 0, objectsStamp_ = 0;
    std::shared_ptr<const StageMap> shown_;
    int w_ = 0, h_ = 0;
    bool everBaked_ = false, polyTried_ = false, polyReady_ = false, depthPoly_ = false, erred_ = false;
    uint32_t pBake_ = 0, pMap_ = 0, pSprite_ = 0, pShadow_ = 0, pMark_ = 0, pBlur_ = 0, pFinal_ = 0, pFlat_ = 0, pDust_ = 0, pShine_ = 0;
    uint32_t tWords_ = 0, tPart_ = 0, tTiles_ = 0, tObjects_ = 0, tColors_ = 0, tFlat_ = 0, tBaked_[2] = {}, fBaked_ = 0, tFigures_ = 0, pFigure_ = 0, pMapP_ = 0, pFinalP_ = 0, vaFigure_ = 0, vbFigure_ = 0;
    uint32_t tScene_ = 0, tDepth_ = 0, rDepth_ = 0, fScene_ = 0, tBlur_[2] = {}, fBlur_[2] = {}, tGlow_[2] = {}, fGlow_[2] = {};
    uint32_t vaMap_ = 0, vbMap_ = 0, vaSprite_ = 0, vbSprite_ = 0, vaNone_ = 0;
    int mapCount_ = 0, mapStanding_ = 0;
    float focusZ_ = 0, haze_[3] = {};
    float sun_ = 0, night_ = 0, time_ = 0;       // follow the scene slowly
    std::shared_ptr<const StageMap> focusMap_;
};
