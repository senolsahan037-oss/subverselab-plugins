// Written by docs/v2_concept/cut_panel.py from layout.py: do not edit by hand. Units: panel pixels (1600 x 840).
#pragma once
namespace sedaui::layout
{
struct Part { const char* id; int x, y, w, h, sx, sy, frames; };   // the part's place on the panel, its first picture in panel_parts.jpg (2x), the number of pictures side by side
struct Knob { const char* id; float x, y, r; const char* name; };
struct Selector { const char* id; float x, y, r, spreadDeg; int n; const char* name; };
struct Toggle { const char* id; float x, y; const char* name; };
constexpr int kW = 1600, kH = 840, kNumLamps = 32;
constexpr int kLampSheetY = 2292, kLampsPerRow = 80, kLampLevels = 5;   // panel_parts.jpg: the lamps of the DELAY LINE, one cell per lamp and level
constexpr float kPlateBottom = 606.0f, kWinX0 = 640.0f, kWinY0 = 78.0f, kWinX1 = 1526.0f, kWinY1 = 156.0f;
inline constexpr Part kParts[] = {
    { "level", 81, 241, 118, 118, 0, 0, 8 },
    { "mix", 271, 241, 118, 118, 0, 236, 8 },
    { "feedback", 461, 241, 118, 118, 0, 472, 8 },
    { "time", 670, 225, 150, 150, 0, 708, 8 },
    { "depth", 1026, 241, 118, 118, 0, 1008, 8 },
    { "tone", 76, 466, 68, 68, 1888, 1008, 8 },
    { "comp", 196, 466, 68, 68, 0, 1244, 8 },
    { "wetHp", 316, 466, 68, 68, 1088, 1244, 8 },
    { "runaway", 551, 466, 68, 68, 0, 1380, 8 },
    { "chaos", 671, 466, 68, 68, 1088, 1380, 8 },
    { "note", 826, 466, 68, 68, 0, 1516, 8 },
    { "rate", 1051, 466, 68, 68, 1088, 1516, 8 },
    { "width", 1426, 466, 68, 68, 0, 1652, 8 },
    { "duck", 891, 666, 68, 68, 1088, 1652, 8 },
    { "throw", 1026, 666, 68, 68, 0, 1788, 8 },
    { "mode", 1250, 240, 120, 120, 1088, 1788, 4 },
    { "source", 722, 652, 96, 96, 2048, 1788, 5 },
    { "age", 427, 458, 80, 85, 0, 2028, 3 },
    { "sync", 865, 258, 80, 85, 480, 2028, 3 },
    { "noteAuto", 925, 458, 80, 85, 960, 2028, 3 },
    { "shape", 1175, 458, 80, 85, 1440, 2028, 3 },
    { "stereo", 1420, 258, 68, 85, 1920, 2028, 3 },
    { "bypass", 280, 655, 100, 104, 2328, 2028, 2 },
    { "lamp_bypass", 244, 691, 28, 28, 2728, 2028, 1 },
    { "listen", 1240, 655, 100, 104, 2784, 2028, 2 },
    { "lamp_listen", 1204, 691, 28, 28, 0, 2236, 1 },
    { "lamp_over", 582, 98, 28, 28, 56, 2236, 1 },
};
inline constexpr Knob kKnobs[] = {
    { "level", 140, 300, 54, "LEVEL" },
    { "mix", 330, 300, 54, "MIX" },
    { "feedback", 520, 300, 54, "FEEDBACK" },
    { "time", 745, 300, 70, "TIME" },
    { "depth", 1085, 300, 54, "DEPTH" },
    { "tone", 110, 500, 29, "TONE" },
    { "comp", 230, 500, 29, "COMPANDER" },
    { "wetHp", 350, 500, 29, "WET HP" },
    { "runaway", 585, 500, 29, "RUNAWAY" },
    { "chaos", 705, 500, 29, "CHAOS" },
    { "note", 860, 500, 29, "NOTE" },
    { "rate", 1085, 500, 29, "RATE" },
    { "width", 1460, 500, 29, "WIDTH" },
    { "duck", 925, 700, 29, "DUCK" },
    { "throw", 1060, 700, 29, "THROW" },
};
inline constexpr Selector kSelectors[] = {
    { "mode", 1310, 300, 46, 150, 4, "MODE" },
    { "source", 770, 700, 34, 190, 5, "SOURCE" },
};
inline constexpr Toggle kToggles[] = {
    { "age", 467, 500, "AGE" },
    { "sync", 905, 300, "SYNC" },
    { "noteAuto", 965, 500, "AUTO" },
    { "shape", 1215, 500, "SHAPE" },
    { "stereo", 1460, 300, "STEREO" },
};
inline constexpr Toggle kFeet[] = {
    { "bypass", 330, 705, "ECHO" },
    { "listen", 1290, 705, "LISTEN" },
};
}
