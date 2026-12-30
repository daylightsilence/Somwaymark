
// ---- added by Waymark: a read-only look at how the last picture was made ----
#include "view.h"
static WaymarkView waymark;
// What the picture was drawn with. Right after it the game loads the next pictures and figures, so a look at the
// console's memory once the frame is over would mix two of them.
static uint8 waymarkVideo[0x10000], waymarkSprites[544];
static uint16 waymarkColors[256];
static bool waymarkKept = false;
static void WaymarkKeep (void)
{
	memcpy(waymarkVideo, Memory.VRAM, sizeof waymarkVideo);
	memcpy(waymarkSprites, PPU.OAMData, sizeof waymarkSprites);
	memcpy(waymarkColors, PPU.CGDATA, sizeof waymarkColors);
	waymark.tiles1 = (uint32) PPU.BG[0].NameBase << 1;
	waymark.objTiles = PPU.OBJNameBase;
	waymark.objSecond = PPU.OBJNameSelect;
	waymark.objSize = PPU.OBJSizeSelect;
	waymarkKept = true;
}
static void WaymarkLines (void)
{
	if (GFX.StartY == 0) { memset(waymark.mode, 0xFF, sizeof waymark.mode); waymarkKept = false; }
	if (!waymarkKept && !PPU.ForcedBlanking) WaymarkKeep();
	for (uint32 y = GFX.StartY; y <= GFX.EndY && y < 240; y++)
	{
		waymark.mode[y] = PPU.ForcedBlanking ? 0xFF : PPU.BGMode;
		waymark.shown[y] = Memory.FillRAM[0x212c];
		waymark.map1[y] = PPU.BG[0].SCBase;
		waymark.h1[y] = LineData[y].BG[0].HOffset; waymark.v1[y] = LineData[y].BG[0].VOffset - 1;
		waymark.h2[y] = LineData[y].BG[1].HOffset; waymark.v2[y] = LineData[y].BG[1].VOffset - 1;
		waymark.bright[y] = PPU.Brightness;
		waymark.how[y] = Memory.FillRAM[0x2130]; waymark.math[y] = Memory.FillRAM[0x2131];
		waymark.fixed[y][0] = PPU.FixedColourRed; waymark.fixed[y][1] = PPU.FixedColourGreen; waymark.fixed[y][2] = PPU.FixedColourBlue;
	}
}
extern "C" __attribute__((visibility("default"))) const WaymarkView *retro_waymark_view (void)
{
	waymark.version = WAYMARK_VIEW;
	if (!waymarkKept) WaymarkKeep();
	waymark.colors = waymarkColors;
	waymark.sprites = waymarkSprites;
	waymark.video = waymarkVideo;
	waymark.depth = GFX.ZBuffer;
	return &waymark;
}
