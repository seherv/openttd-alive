/* Written by tools/roadset/half_piece_tables.py from strip_spills.py's strip_ends. Rerun it, never edit this file. */

#ifndef TABLE_ROAD_PIECE_STRIPS_H
#define TABLE_ROAD_PIECE_STRIPS_H

static_assert(to_underlying(RoadPieceEnd::RunOn) == 0);
static_assert(to_underlying(RoadPieceEnd::Diagonal) == 1);
static_assert(to_underlying(RoadPieceEnd::Taper) == 2);
static_assert(to_underlying(RoadPieceEnd::Open) == 3);
static_assert(to_underlying(RoadPieceEnd::IntoStraight) == 4);
static_assert(to_underlying(RoadPieceEnd::IntoV) == 5);
static_assert(to_underlying(RoadPieceEnd::Capped) == 6);
static_assert(to_underlying(RoadPieceEnd::CappedThrough) == 7);
static_assert(to_underlying(RoadPieceEnd::StockCorner) == 8);
static_assert(to_underlying(RoadPieceEnd::End) == 9);

/** A pair of end kinds no map makes. */
static constexpr uint8_t ROAD_PIECE_NO_STRIP = 0xFF;

/** The strip, in SPR_ROAD_PAVED_STRIPS order, of a piece by its RoadPieceEnd at its first and second edge and its track from TRACK_UPPER. */
static constexpr uint8_t _road_piece_strips[9][9][4] = {{{0, 1, 2, 3}, {0, 1, 2, 3}, {25, 27, 29, 31}, {33, 35, 37, 39}, {4, 7, 10, 13}, {17, 19, 21, 23}, {73, 75, 77, 79}, {73, 75, 77, 79}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{0, 1, 2, 3}, {0, 1, 2, 3}, {25, 27, 29, 31}, {33, 35, 37, 39}, {4, 7, 10, 13}, {17, 19, 21, 23}, {73, 75, 77, 79}, {73, 75, 77, 79}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{24, 26, 28, 30}, {24, 26, 28, 30}, {6, 9, 12, 15}, {57, 59, 61, 63}, {4, 7, 10, 13}, {17, 19, 21, 23}, {81, 83, 85, 87}, {81, 83, 85, 87}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{32, 34, 36, 38}, {32, 34, 36, 38}, {56, 58, 60, 62}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {40, 42, 44, 46}, {48, 50, 52, 54}, {64, 66, 68, 70}, {64, 66, 68, 70}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{5, 8, 11, 14}, {5, 8, 11, 14}, {5, 8, 11, 14}, {41, 43, 45, 47}, {4, 7, 10, 13}, {17, 19, 21, 23}, {89, 91, 93, 95}, {89, 91, 93, 95}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{16, 18, 20, 22}, {16, 18, 20, 22}, {16, 18, 20, 22}, {49, 51, 53, 55}, {16, 18, 20, 22}, {17, 19, 21, 23}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{72, 74, 76, 78}, {72, 74, 76, 78}, {80, 82, 84, 86}, {65, 67, 69, 71}, {88, 90, 92, 94}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{72, 74, 76, 78}, {72, 74, 76, 78}, {80, 82, 84, 86}, {65, 67, 69, 71}, {88, 90, 92, 94}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}, {{ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}, {ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP, ROAD_PIECE_NO_STRIP}}};

/** Drawings of the carriageway beside a one-sided pair cap (pair_caps.py PARTNER_DRAWINGS). */
static constexpr uint PAIR_CAP_PARTNER_DRAWINGS = 8;
/** A pair piece's drawing beside a one-sided cap by its RoadPieceEnd at its first and second edge and which of them meets the cap, or UINT8_MAX where no cap kind draws it. */
static constexpr uint8_t _road_pair_cap_partners[9][9][2] = {{{0, 0}, {0, 0}, {1, 4}, {UINT8_MAX, UINT8_MAX}, {2, 6}, {3, 7}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{0, 0}, {0, 0}, {1, 4}, {UINT8_MAX, UINT8_MAX}, {2, 6}, {3, 7}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{4, 1}, {4, 1}, {5, 5}, {UINT8_MAX, UINT8_MAX}, {2, 6}, {3, 7}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{6, 2}, {6, 2}, {6, 2}, {UINT8_MAX, UINT8_MAX}, {2, 6}, {3, 7}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{7, 3}, {7, 3}, {7, 3}, {UINT8_MAX, UINT8_MAX}, {7, 3}, {3, 7}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}, {{UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}, {UINT8_MAX, UINT8_MAX}}};

/** A pair's lamp on its median past a joined cap's nose, by PairCapIndex's pair and end (pair_caps.py CAP_LAMPS). */
static const DrawRoadTileStruct _road_pair_cap_lamps[4][2] = {{{0x57E, 13, 3}, {0, 0, 0}}, {{0x57E, 3, 13}, {0, 0, 0}}, {{0x57E, 3, 3}, {0, 0, 0}}, {{0x57E, 13, 13}, {0, 0, 0}}};
/** Whether a cap's asphalt covers its lamp spot, so it stands no lamp, by PairCapIndex (pair_caps.py cap_lampless). */
static constexpr bool _road_pair_cap_lampless[68] = {false, false, false, false, false, false, true, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, false, true, false, false, false, false, false, false, false, true, false, false};

/** Sprite families a strip's piece sprite lies in. */
static constexpr uint ROAD_PIECE_FAMILIES = 6;
/** Where each family's sprites start, grass then paved. */
static const SpriteID _road_piece_families[ROAD_PIECE_FAMILIES] = {SPR_ROAD_HALF_PIECES, SPR_ROAD_HALF_PIECE_V, SPR_ROAD_HALF_PIECE_SQUARE, SPR_ROAD_HALF_PIECE_OPEN, SPR_ROAD_JUNCTION_PIECE, SPR_ROAD_JUNCTION_PIECE_SPREAD};
/** Sprites a roadside holds in each family. */
static constexpr uint8_t _road_piece_family_sprites[ROAD_PIECE_FAMILIES] = {16, 8, 8, 40, 16, 8};

/** A strip's piece sprite: its family and its place in a roadside's block there. */
struct RoadPieceStripSprite {
	uint8_t family;
	uint8_t place;
};

/** Each strip's piece sprite, in SPR_ROAD_PAVED_STRIPS order. */
static constexpr RoadPieceStripSprite _road_piece_strip_sprites[96] = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5}, {0, 6}, {0, 7}, {0, 8}, {0, 9}, {0, 10}, {0, 11}, {0, 12}, {0, 13}, {0, 14}, {0, 15}, {1, 0}, {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {1, 6}, {1, 7}, {2, 0}, {2, 1}, {2, 2}, {2, 3}, {2, 4}, {2, 5}, {2, 6}, {2, 7}, {3, 0}, {3, 1}, {3, 2}, {3, 3}, {3, 4}, {3, 5}, {3, 6}, {3, 7}, {3, 8}, {3, 9}, {3, 10}, {3, 11}, {3, 12}, {3, 13}, {3, 14}, {3, 15}, {3, 16}, {3, 17}, {3, 18}, {3, 19}, {3, 20}, {3, 21}, {3, 22}, {3, 23}, {3, 24}, {3, 25}, {3, 26}, {3, 27}, {3, 28}, {3, 29}, {3, 30}, {3, 31}, {3, 32}, {3, 33}, {3, 34}, {3, 35}, {3, 36}, {3, 37}, {3, 38}, {3, 39}, {4, 0}, {4, 1}, {4, 2}, {4, 3}, {4, 4}, {4, 5}, {4, 6}, {4, 7}, {4, 8}, {4, 9}, {4, 10}, {4, 11}, {4, 12}, {4, 13}, {4, 14}, {4, 15}, {5, 0}, {5, 1}, {5, 2}, {5, 3}, {5, 4}, {5, 5}, {5, 6}, {5, 7}};

#endif /* TABLE_ROAD_PIECE_STRIPS_H */
