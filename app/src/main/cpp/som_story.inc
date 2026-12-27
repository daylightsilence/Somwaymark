// The story as steps. A step is done when one of its `done` tests holds or its bosses are gone.
// `strong` steps also prove that every step of an earlier group is done.
// Flag numbers follow the randomizer project's public list of event flags.
struct Done { int flag, atLeast; };
struct Step {
    int group; bool strong; const char* title;
    std::vector<int> maps, flags; std::vector<Done> done; std::vector<int> bosses;
};
static const std::vector<Step> STORY = {
    {1, true, "Pull the sword from the stone", {128}, {0x00, 0x10}, {{0x00, 1}}, {}},
    {2, true, "Go back to Potos Village and see the Elder", {131, 257, 258, 259, 260}, {0x10}, {{0x10, 11}}, {}},
    {3, true, "Meet Luka at the Water Palace", {139, 137, 136, 140}, {0x11}, {{0x11, 11}}, {}},
    {4, false, "Visit Pandora Castle", {265, 264, 266, 267, 145, 144}, {0x12, 0x13}, {{0x12, 1}, {0x13, 1}, {0x0D, 1}}, {}},
    {5, true, "Gaia's Navel: visit the Dwarf Village", {297, 294, 287, 293, 295, 296}, {0x14, 0x15}, {}, {290}},
    {6, true, "Haunted Forest: defeat Spikey Tiger in Elinee's castle", {}, {}, {{0x11, 13}}, {310}},
    {7, true, "Find Undine in her cave", {278, 277}, {0xA9}, {{0xA9, 1}}, {}},
    {8, true, "Water Palace: defeat Jabberwocky", {}, {}, {}, {143}},
    {9, true, "Underground Palace: defeat Fire Gigas and meet Gnome", {276}, {0xA8, 0x91}, {{0xA8, 1}}, {495}},
    {10, true, "Win back the Water Seed on the Scorpion Army ship", {}, {}, {{0x11, 14}}, {317}},
    {11, false, "Bring the Water Seed back to Luka", {139, 137}, {0x11, 0x90}, {{0x90, 1}, {0x11, 15}}, {}},
    {12, false, "Pandora Ruins: stop Thanatos", {165, 166, 160, 161}, {0x12, 0x1A}, {{0x12, 9}, {0x1E, 1}}, {}},
    {13, true, "Upper Land: defeat Spring Beak near the Sprite Village", {}, {}, {}, {60}},
    {14, true, "Wind Palace: meet Sylphid", {273}, {0xAB, 0x92}, {{0xAB, 1}}, {}},
    {15, true, "Matango: defeat Great Viper in the cave", {}, {}, {}, {325}},
    {16, true, "Kakkara Desert: escape from the Sand Ship", {339, 319, 318, 270, 271, 324, 99, 98, 89}, {0x28}, {{0x28, 12}}, {340}},
    {17, true, "Ice Country: find Salamando", {197, 335, 194}, {0x27, 0xAA}, {{0x27, 9}, {0xAA, 1}}, {}},
    {18, true, "Ice Castle: defeat Frost Gigas", {}, {}, {}, {364}},
    {19, true, "Fire Palace: defeat Minotaur", {}, {}, {}, {347}},
    {20, false, "Fire Palace: restore the Fire Seed", {349}, {0x93}, {{0x93, 1}}, {}},
    {21, true, "Empire: get through Southtown to the Resistance", {127, 124, 114, 122, 123, 126, 115}, {0x5A, 0x30, 0x32}, {{0x32, 1}}, {}},
    {22, true, "Northtown Ruins: defeat Doom's Wall", {}, {}, {}, {407}},
    {23, true, "Northtown Ruins: defeat Vampire", {}, {}, {}, {408}},
    {24, true, "Northtown Castle: face the Emperor", {377}, {0x34, 0x35}, {}, {100}},
    {25, true, "Gold Isle: defeat Gorgon Bull in the Light Palace", {}, {}, {}, {119}},
    {25, true, "Light Palace: meet Lumina", {120}, {0xAC, 0x94}, {{0xAC, 1}}, {}},
    {25, true, "Palace of Darkness: defeat Lime Slime and meet Shade", {375}, {0xAD, 0x95}, {{0xAD, 1}}, {489}},
    {25, true, "Moon Palace: meet Luna", {351}, {0xAE, 0x96}, {{0xAE, 1}}, {}},
    {26, false, "Tasnica: see the King", {121, 51, 36, 37}, {0x3C}, {{0x3C, 2}}, {}},
    {27, false, "Sage Joch's cave: pass the Test of Courage", {72, 18, 62}, {0x3F}, {{0x3F, 5}}, {}},
    {28, true, "Tree Palace: defeat Aegagropilon", {}, {}, {}, {238}},
    {29, true, "Sunken Continent: defeat Hydra", {}, {}, {}, {434}},
    {29, true, "Sunken Continent: defeat Kettle Kin", {}, {}, {}, {46}},
    {29, true, "Grand Palace: defeat Snap Dragon", {}, {}, {}, {430}},
    {29, true, "Grand Palace: defeat Hexas", {}, {}, {{0x44, 6}}, {418}},
    {29, true, "Grand Palace: defeat Mech Rider", {}, {}, {}, {237}},
    {30, true, "Pure Land: reach the Mana Tree", {198}, {0x46}, {}, {204, 213, 230, 231, 226, 232}},
    {31, true, "Mana Fortress: defeat Buffy", {}, {}, {}, {244}},
    {32, true, "Mana Fortress: defeat Dread Slime", {}, {}, {}, {488}},
    {33, true, "Mana Fortress: defeat Dark Lich", {}, {}, {{0x4E, 8}}, {246, 245}},
    {34, true, "Defeat the Mana Beast", {}, {}, {{0x4E, 9}}, {253}},
};

// Side goals: finished when the item is in the bag, or when every chest flag is set.
struct Side { const char* title; std::vector<int> maps, flags; int item; std::vector<int> chests; Done need; bool drum; };
static const std::vector<Side> SIDES = {
    {"Magic Rope chest in Gaia's Navel", {289}, {0xD7}, 6, {}, {0x14, 1}, false},
    {"Pandora Castle treasure room", {268}, {0xD3, 0xD4, 0xD5, 0xD6}, -1, {0xD3, 0xD4, 0xD5, 0xD6}, {0x12, 8}, false},
    {"Midge Mallet from the Dwarf Village", {292, 293, 287}, {0x5C}, 9, {}, {0x1E, 1}, false},
    {"Sea Hare's Tail for the Moogle Belt", {449, 448, 89, 376}, {0x29}, 8, {}, {0x00, 1}, true},
};
