#pragma once
// Written by tools/build_panel_atlas.py. Place on the panel in panel units; position in panel_parts.png in its own pixels (2x).
namespace parts
{
struct Part { int x, y, w, h, lit[2], down[2], downlit[2]; };   // -1 = the part has no such state
constexpr Part tapeKey { 40, 88, 104, 80, { 0, 0 }, { 208, 0 }, { 416, 0 } };
constexpr Part bypassKey { 144, 88, 104, 80, { 624, 0 }, { 832, 0 }, { 0, 160 } };
constexpr Part autoKey { 254, 88, 104, 80, { 208, 160 }, { 416, 160 }, { 624, 160 } };
constexpr Part copy0 { 828, 78, 57, 62, { 832, 160 }, { 946, 160 }, { 0, 320 } };
constexpr Part copy1 { 885, 78, 57, 62, { 114, 320 }, { 228, 320 }, { 342, 320 } };
constexpr Part copy2 { 942, 78, 57, 62, { 456, 320 }, { 570, 320 }, { 684, 320 } };
constexpr Part copy3 { 999, 78, 57, 62, { 798, 320 }, { 912, 320 }, { 0, 444 } };
constexpr Part deckRew { 294, 528, 64, 54, { 114, 444 }, { 242, 444 }, { 370, 444 } };
constexpr Part deckPlay { 358, 528, 64, 54, { 498, 444 }, { 626, 444 }, { 754, 444 } };
constexpr Part deckFfwd { 422, 528, 64, 54, { 882, 444 }, { 0, 568 }, { 128, 568 } };
constexpr Part deckStop { 486, 528, 64, 54, { 256, 568 }, { 384, 568 }, { 512, 568 } };
constexpr Part deckTangle { 550, 528, 64, 54, { 640, 568 }, { 768, 568 }, { 896, 568 } };
constexpr Part deckFlip { 614, 528, 64, 54, { 0, 676 }, { 128, 676 }, { 256, 676 } };
constexpr Part deckHalf { 678, 528, 64, 54, { 384, 676 }, { 512, 676 }, { 640, 676 } };
constexpr Part deckCrinkle { 742, 528, 64, 54, { 768, 676 }, { 896, 676 }, { 0, 784 } };
constexpr Part trackKey { 822, 140, 82, 50, { 128, 784 }, { 292, 784 }, { 456, 784 } };
constexpr Part head0 { 106, 494, 116, 32, { -1, -1 }, { 620, 784 }, { -1, -1 } };
constexpr Part head1 { 363, 494, 116, 32, { -1, -1 }, { 852, 784 }, { -1, -1 } };
constexpr Part head2 { 621, 494, 116, 32, { -1, -1 }, { 0, 892 }, { -1, -1 } };
constexpr Part head3 { 878, 494, 116, 32, { -1, -1 }, { 232, 892 }, { -1, -1 } };
constexpr Part lamp0 { 242, 390, 20, 20, { 464, 892 }, { -1, -1 }, { -1, -1 } };
constexpr Part lamp1 { 499, 390, 20, 20, { 504, 892 }, { -1, -1 }, { -1, -1 } };
constexpr Part lamp2 { 757, 390, 20, 20, { 544, 892 }, { -1, -1 }, { -1, -1 } };
constexpr Part lamp3 { 1014, 390, 20, 20, { 584, 892 }, { -1, -1 }, { -1, -1 } };
constexpr Part hub { 121, 448, 20, 20, { -1, -1 }, { -1, -1 }, { 624, 892 } };
}
