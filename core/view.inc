
// ---- added by Waymark: a read-only look at how the last picture was made ----
#include "view.h"
static WaymarkView waymark;
static void WaymarkLines (void)
{
	if (GFX.StartY == 0) memset(waymark.mode, 0xFF, sizeof waymark.mode);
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
	waymark.colors = PPU.CGDATA;
	waymark.sprites = PPU.OAMData;
	waymark.video = Memory.VRAM;
	waymark.depth = GFX.ZBuffer;
	waymark.tiles1 = (uint32) PPU.BG[0].NameBase << 1;
	waymark.objTiles = PPU.OBJNameBase;
	waymark.objSecond = PPU.OBJNameSelect;
	waymark.objSize = PPU.OBJSizeSelect;
	return &waymark;
}
