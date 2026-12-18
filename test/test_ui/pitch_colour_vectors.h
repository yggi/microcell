#pragma once
// Lifted from yggi/music-commons contracts/pitch-colour/vectors.json @ 5d910a9: the stepped form of every
// MIDI note (version 2), as { midi, hex }; the smooth form and the quarter tones are left out, a note being whole here.
#include <cstdint>

struct PitchColourVector { int midi; uint32_t hex; };
static constexpr PitchColourVector PITCH_COLOUR_V2[] = {
    {0, 0x6C0036}, {1, 0x700400}, {2, 0x572D00}, {3, 0x473700},
    {4, 0x343F00}, {5, 0x00461C}, {6, 0x00443A}, {7, 0x00414A},
    {8, 0x003D5E}, {9, 0x1D00AB}, {10, 0x4B0087}, {11, 0x62005E},
    {12, 0x8F0049}, {13, 0x930700}, {14, 0x733E00}, {15, 0x5F4A00},
    {16, 0x465400}, {17, 0x005E28}, {18, 0x005A4F}, {19, 0x005763},
    {20, 0x00537C}, {21, 0x2900DF}, {22, 0x6400B1}, {23, 0x81007D},
    {24, 0xB2005D}, {25, 0xB80C00}, {26, 0x904F00}, {27, 0x785E00},
    {28, 0x5A6B00}, {29, 0x007634}, {30, 0x007264}, {31, 0x006F7D},
    {32, 0x00699B}, {33, 0x3331FF}, {34, 0x7E00DD}, {35, 0xA1009C},
    {36, 0xD70072}, {37, 0xDE1100}, {38, 0xAF6100}, {39, 0x927300},
    {40, 0x6E8200}, {41, 0x009041}, {42, 0x008B7A}, {43, 0x008797},
    {44, 0x007FBC}, {45, 0x4760FF}, {46, 0x9627FF}, {47, 0xC300BD},
    {48, 0xFE0087}, {49, 0xFF2F1D}, {50, 0xCE7300}, {51, 0xAD8900},
    {52, 0x829A00}, {53, 0x00AA4E}, {54, 0x00A490}, {55, 0x009FB3},
    {56, 0x0097DE}, {57, 0x6281FF}, {58, 0xA561FF}, {59, 0xE600DF},
    {60, 0xFF68A0}, {61, 0xFF735F}, {62, 0xEF8600}, {63, 0xC89F00},
    {64, 0x98B300}, {65, 0x00C55B}, {66, 0x00BFA8}, {67, 0x00B9CF},
    {68, 0x0EAFFF}, {69, 0x829EFF}, {70, 0xB688FF}, {71, 0xFF41F7},
    {72, 0xFF98B9}, {73, 0xFF9E8F}, {74, 0xFFA452}, {75, 0xE5B600},
    {76, 0xAECC00}, {77, 0x00E169}, {78, 0x00DAC0}, {79, 0x00D3ED},
    {80, 0x71C6FF}, {81, 0xA2B9FF}, {82, 0xC8AAFF}, {83, 0xFF89F6},
    {84, 0xFFC0D2}, {85, 0xFFC4B9}, {86, 0xFFC79B}, {87, 0xFFCE2D},
    {88, 0xC4E600}, {89, 0x00FD78}, {90, 0x00F5D8}, {91, 0x66E9FF},
    {92, 0xAADBFF}, {93, 0xC4D3FF}, {94, 0xDBCAFF}, {95, 0xFFB9F8},
    {96, 0xFFD9E3}, {97, 0xFFDBD5}, {98, 0xFFDDC3}, {99, 0xFFE294},
    {100, 0xD3F800}, {101, 0x9DFFB2}, {102, 0x7EFFE8}, {103, 0xACF2FF},
    {104, 0xCCE9FF}, {105, 0xDAE4FF}, {106, 0xE9DEFF}, {107, 0xFFD5FA},
    {108, 0xFFD9E3}, {109, 0xFFDBD5}, {110, 0xFFDDC3}, {111, 0xFFE294},
    {112, 0xD3F800}, {113, 0x9DFFB2}, {114, 0x7EFFE8}, {115, 0xACF2FF},
    {116, 0xCCE9FF}, {117, 0xDAE4FF}, {118, 0xE9DEFF}, {119, 0xFFD5FA},
    {120, 0xFFD9E3}, {121, 0xFFDBD5}, {122, 0xFFDDC3}, {123, 0xFFE294},
    {124, 0xD3F800}, {125, 0x9DFFB2}, {126, 0x7EFFE8}, {127, 0xACF2FF},
};
