#ifndef WEIGHTS_H
#define WEIGHTS_H

#include "types.h"

typedef struct weights {
    I16 tempo;
    I16 material[6];
    I16 pst_pawn[2][64];   // [0] kings on the same side of the board, [1] on opposite sides; files mirrored so the own king is on the left
    I16 pst_knight[64];
    I16 pst_bishop[64];
    I16 pst_rook[64];
    I16 pst_queen[64];
    I16 pst_king[64];
    I16 mobility_knight[9];    // indexed by the number of safe squares attacked
    I16 mobility_bishop[14];
    I16 mobility_rook[15];
    I16 mobility_queen[28];
    I16 bishop_pair;
    I16 pawn_bishop_compensate;
    I16 doubled_pawns;
    I16 isolated_pawns;
    I16 connected_pawns[8];
    I16 phalanx_pawns[8];
    I16 backward_pawns;
    I16 passed_pawns[8];
    I16 king_attack_weight[4];
    I16 king_danger_div;
    I16 king_danger_max;
    I16 shield_near;
    I16 shield_far;
    I16 king_semi_open;
    I16 king_open;
    I16 passed_blocked;
    I16 passed_king_enemy;
    I16 passed_king_own;
    I16 rook_open;
    I16 rook_semi_open;
    I16 rook_seventh_rank;
} weights;

extern weights mg_weights;
extern weights eg_weights;

void init_weights();
void deinit_weights();
void parse_weights(char *raw);
void parse_weights_from_file(char *file);
void write_weights(char *file);

typedef struct personality {
    I16 is_default;
    I16 divide;
    I16 worst_move;
    I16 contempt;
    I16 keep_queens;
    I16 pst[2];
    I16 mobility[2];
    I16 bishops[2];
    I16 pawn_structure[2];
    I16 pawn_passed[2];
    I16 king_danger[2];
    I16 king_shelter[2];
    I16 passed_pieces[2];
    I16 rooks[2];
} personality;

static const personality personality_default = {
    .is_default = 1,
    .divide = 1,
    .worst_move = 0,
    .contempt = 0,
    .keep_queens = 0,
    .pst = {1, 1},
    .mobility = {100, 100},
    .bishops = {100, 100},
    .pawn_structure = {100, 100},
    .pawn_passed = {100, 100},
    .king_shelter = {100, 100},
    .king_danger = {100, 100},
    .passed_pieces = {100, 100},
    .rooks = {100, 100}
};

static const personality personality_aggressive = {
    .is_default = 0,
    .divide = 100,
    .worst_move = 0,
    .contempt = 35,
    .worst_move = 0,
    .keep_queens = 35,
    .pst = {110, 110},
    .mobility = {140, 140},
    .bishops = {110, 110},
    .pawn_structure = {65, 65},
    .pawn_passed = {110, 110},
    .king_shelter = {75, 75},
    .king_danger = {55, 190},
    .passed_pieces = {110, 110},
    .rooks = {135, 135}
};

static const personality personality_defensive = {
    .is_default = 0,
    .divide = 100,
    .worst_move = 0,
    .contempt = -25,
    .keep_queens = -35,
    .pst = {95, 95},
    .mobility = {85, 85},
    .bishops = {90, 90},
    .pawn_structure = {145, 145},
    .pawn_passed = {115, 115},
    .king_shelter = {150, 150},
    .king_danger = {190, 60},
    .passed_pieces = {115, 115},
    .rooks = {95, 95}
};

static const personality personality_positional = {
    .is_default = 0,
    .divide = 100,
    .worst_move = 0,
    .contempt = 10,
    .keep_queens = 0,
    .pst = {118, 118},
    .mobility = {90, 90},
    .bishops = {140, 140},
    .pawn_structure = {140, 140},
    .pawn_passed = {130, 130},
    .king_shelter = {115, 115},
    .king_danger = {100, 100},
    .passed_pieces = {140, 140},
    .rooks = {120, 120}
};

static const personality personality_active = {
    .is_default = 0,
    .divide = 100,
    .worst_move = 0,
    .contempt = 20,
    .keep_queens = 10,
    .pst = {120, 120},
    .mobility = {155, 155},
    .bishops = {125, 125},
    .pawn_structure = {75, 75},
    .pawn_passed = {115, 115},
    .king_shelter = {95, 95},
    .king_danger = {100, 105},
    .passed_pieces = {115, 115},
    .rooks = {150, 150}
};

static const personality personality_worst = {
    .is_default = 0,
    .divide = 100,
    .contempt = 0,
    .keep_queens = 0,
    .worst_move = 1,
    .pst = {100, 100},
    .mobility = {100, 100},
    .bishops = {100, 100},
    .pawn_structure = {100, 100},
    .pawn_passed = {100, 100},
    .king_shelter = {100, 100},
    .king_danger = {100, 100},
    .passed_pieces = {100, 100},
    .rooks = {100, 100}
};

extern personality current_personality;

void print_personality_option();

#endif