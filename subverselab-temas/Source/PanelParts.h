#pragma once
// Written by tools/build_panel_atlas.py from tools/blender/layout.py and the rendered layers: do not edit.

namespace parts
{
struct Box { float x, y, w, h; };                    // panel units
struct Part { float x, y, w, h; int ax, ay; };       // its place on the panel, and its corner in panel_parts.png (2 pixels per unit)
struct Spot { const char* id; int x, y, d; };        // centre and diameter
struct Eye { float x, y, r; };
struct Frame { int ax, ay; };

constexpr Part eyeLid[5] { { 571, 69, 58, 58, 148, 2528 }, { 473, 91, 62, 62, 1924, 2376 }, { 665, 91, 62, 62, 2050, 2376 }, { 390, 90, 48, 48, 1406, 2528 }, { 762, 90, 48, 48, 1504, 2528 } };
constexpr Part fire { 311, 56, 581, 385, 0, 0 };
constexpr Part lip { 380, 186, 440, 91, 0, 2010 };
constexpr Part lipHeat { 380, 197, 440, 78, 1090, 2194 };
constexpr Part toothUp[8] { { 384, 186, 66, 79, 824, 2194 }, { 442, 187, 57, 90, 364, 2194 }, { 493, 187, 57, 84, 592, 2194 }, { 546, 188, 58, 75, 2206, 2194 }, { 596, 188, 58, 75, 0, 2376 }, { 650, 188, 57, 83, 708, 2194 }, { 702, 188, 55, 89, 480, 2194 }, { 751, 186, 65, 79, 958, 2194 } };
constexpr Part jaw { 309, 163, 582, 192, 1164, 0 };
constexpr Part jawHeat { 341, 179, 482, 165, 0, 772 };
constexpr Part jawShadow { 302, 231, 606, 145, 302, 1708 };
constexpr Part toothLow[8] { { 356, 163, 68, 119, 1568, 1708 }, { 416, 207, 58, 75, 1972, 2194 }, { 468, 207, 57, 74, 118, 2376 }, { 519, 211, 67, 70, 352, 2376 }, { 614, 211, 67, 70, 488, 2376 }, { 675, 207, 58, 73, 234, 2376 }, { 727, 207, 57, 75, 2090, 2194 }, { 776, 163, 68, 119, 1706, 1708 } };
constexpr Part rod[2] { { 315, 166, 12, 139, 1516, 1708 }, { 873, 166, 12, 139, 1542, 1708 } };
constexpr Part plug[4] { { 323, 300, 132, 154, 966, 772 }, { 456, 300, 133, 154, 1232, 772 }, { 590, 300, 133, 154, 1500, 772 }, { 724, 300, 127, 154, 1768, 772 } };
constexpr Part prevDown { 330, 12, 42, 42, 298, 2650 };
constexpr Part nextDown { 730, 12, 42, 42, 212, 2650 };
constexpr Part saveDown { 774, 12, 98, 42, 384, 2650 };
constexpr Part listenDown { 36, 404, 140, 46, 1692, 2528 };
constexpr Part shuffleDown { 178, 404, 140, 46, 2068, 2528 };
constexpr Part helpDown { 1124, 13, 40, 40, 582, 2650 };
constexpr Part upDown { 20, 709, 52, 45, 106, 2650 };
constexpr Part downDown { 20, 749, 52, 45, 0, 2650 };
constexpr Part lockLit { 904, 10, 46, 46, 1974, 2528 };
constexpr Part arcLit { 994, 10, 44, 46, 1602, 2528 };
constexpr Part bat[5] { { -18, -30, 36, 60, 2176, 2376 }, { -18, -30, 36, 60, 2250, 2376 }, { -18, -30, 36, 60, 2324, 2376 }, { -18, -30, 36, 60, 0, 2528 }, { -18, -30, 36, 60, 74, 2528 } };

constexpr float heat[8][4] { { 0, 0, 0, 0 }, { 0.07f, 0.26f, 0.01f, 0.002f }, { 0.2f, 0.62f, 0.075f, 0.008f }, { 0.36f, 0.93f, 0.24f, 0.022f }, { 0.55f, 1, 0.47f, 0.075f }, { 0.74f, 1, 0.7f, 0.24f }, { 0.9f, 1, 0.9f, 0.56f }, { 1, 1, 0.98f, 0.86f } };   // iron as it heats up: how hot, red, green, blue

constexpr int knob84Size = 90;   constexpr Frame knob84[10] { { 882, 2010 }, { 1064, 2010 }, { 1246, 2010 }, { 1428, 2010 }, { 1610, 2010 }, { 1792, 2010 }, { 1974, 2010 }, { 2156, 2010 }, { 0, 2194 }, { 182, 2194 } };
constexpr int knob58Size = 64;   constexpr Frame knob58[10] { { 624, 2376 }, { 754, 2376 }, { 884, 2376 }, { 1014, 2376 }, { 1144, 2376 }, { 1274, 2376 }, { 1404, 2376 }, { 1534, 2376 }, { 1664, 2376 }, { 1794, 2376 } };
constexpr int knob50Size = 56;   constexpr Frame knob50[10] { { 266, 2528 }, { 380, 2528 }, { 494, 2528 }, { 608, 2528 }, { 722, 2528 }, { 836, 2528 }, { 950, 2528 }, { 1064, 2528 }, { 1178, 2528 }, { 1292, 2528 } };
constexpr int knob144Size = 150;   constexpr Frame knob144[8] { { 2024, 772 }, { 0, 1104 }, { 302, 1104 }, { 604, 1104 }, { 906, 1104 }, { 1208, 1104 }, { 1510, 1104 }, { 1812, 1104 } };
constexpr int knob144hotSize = 150;   constexpr Frame knob144hot[8] { { 0, 1406 }, { 302, 1406 }, { 604, 1406 }, { 906, 1406 }, { 1208, 1406 }, { 1510, 1406 }, { 1812, 1406 }, { 0, 1708 } };

constexpr Spot knobs[32] { { "depth", 100, 156, 84 }, { "angle", 244, 156, 84 }, { "pressure", 100, 306, 84 }, { "hum", 244, 306, 84 }, { "havoc", 1027, 170, 144 }, { "slam", 936, 310, 50 }, { "growl", 1027, 310, 50 }, { "swarm", 1118, 310, 50 }, { "howl", 981, 392, 50 }, { "starve", 1073, 392, 50 }, { "cutoff", 87, 514, 58 }, { "reso", 182, 514, 50 }, { "env", 277, 514, 50 }, { "decay", 372, 514, 50 }, { "contact", 497, 514, 58 }, { "attack", 599, 514, 50 }, { "release", 701, 514, 50 }, { "oxide", 803, 514, 50 }, { "body", 905, 514, 50 }, { "ground", 1007, 514, 50 }, { "spread", 160, 640, 50 }, { "tail", 240, 640, 58 }, { "razor", 320, 640, 50 }, { "vary", 400, 640, 50 }, { "stretch", 502, 640, 58 }, { "grain", 575, 640, 50 }, { "dirt", 648, 640, 50 }, { "orbit", 721, 640, 50 }, { "rate", 794, 640, 50 }, { "drive", 967, 640, 50 }, { "spring", 1045, 640, 50 }, { "level", 1123, 640, 50 } };
constexpr Spot switches[3] { { "pitch", 1091, 514, 0 }, { "system", 62, 640, 0 }, { "shape", 849, 640, 0 } };
constexpr Eye eyes[5] { { 600, 98, 28 }, { 504, 122, 30 }, { 696, 122, 30 }, { 414, 114, 23 }, { 786, 114, 23 } };
constexpr float brow[6][2] { { 642, 122 }, { 694, 110 }, { 760, 96 }, { 828, 85 }, { 872, 78 }, { 899, 49 } }, browPivot[2] { 776, 84 };   // lower edge of the right one when furious
constexpr int furious = 0, cheerful = 8, gentle = 12;
constexpr float browPose[13][4] { { 0, 0, 0, 0 }, { 2, -1, 1.125f, 1.5f }, { 4, -2, 2.25f, 3 }, { 6, -3, 3.375f, 4.5f }, { 8, -4, 4.5f, 6 }, { 10, -4, 5.625f, 7.5f }, { 12, -4, 6.75f, 9 }, { 14, -4, 7.875f, 10.5f }, { 16, -4, 9, 12 }, { 18, -4, 6.5f, 10 }, { 20, -4, 4, 8 }, { 22, -4, 1.5f, 6 }, { 24, -4, -1, 4 } };   // degrees the inner end is raised, moved outwards, lifted, arched
constexpr float upperX[8] { 422, 470, 522, 574, 626, 678, 730, 778 }, lowerX[8] { 394, 446, 496, 548, 652, 704, 754, 806 };
constexpr float upperTip[8] { 264, 276, 270, 262, 262, 270, 276, 264 };
constexpr float lowerTip[8] { 164, 208, 208, 212, 212, 208, 208, 164 };   // mouth shut
constexpr float jawTravel = 58, lidSeam = 0.24f, lidLean = 0.36f;

constexpr Box face { 300, 40, 600, 416 }, brows { 300, 40, 600, 122 }, beside { 900, 40, 50, 122 }, status { 436, 167, 328, 20 }, screen { 376, 17, 350, 32 }, zones { 532, 460, 626, 14 }, keys { 76, 712, 1102, 78 }, keysDown { 70, 706, 1114, 88 };
constexpr float keyWidth = 38, blackWidth = 0.62f, blackLength = 0.62f;
constexpr Box slots[4] { { 334, 408, 130, 40 }, { 468, 408, 130, 40 }, { 602, 408, 130, 40 }, { 736, 408, 130, 40 } };
constexpr Box prevKey { 334, 16, 34, 34 }, nextKey { 734, 16, 34, 34 }, saveKey { 778, 16, 90, 34 }, listenKey { 40, 408, 132, 38 }, shuffleKey { 182, 408, 132, 38 }, helpKey { 1128, 17, 32, 32 }, upKey { 24, 713, 44, 37 }, downKey { 24, 753, 44, 37 };
constexpr Spot lockLamp { "lock", 928, 33, 20 }, arcLamp { "arc", 1016, 33, 20 };
} // namespace parts
