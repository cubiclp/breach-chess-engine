#ifndef TT_H
#define TT_H

#include "types.h"

// hash table size (0x800000 entries * 16 bytes = 128MB, 4 entries per 64-byte cache line)
#define hash_size 0x800000
#define tt_bucket_size 4
#define hash_buckets (hash_size / tt_bucket_size)
#define hash_mask (hash_buckets - 1)

#define hash_flag_none  0
#define hash_flag_exact 1
#define hash_flag_alpha 2
#define hash_flag_beta  3

// transposition table entry
//   hash_upper: upper 32 bits of the position key (lower bits select the bucket)
//   score:      score relative to the node (mate scores are made path independent)
//   move:       best move found at this node (0 = none), used for move ordering
//   eval:       cached raw static evaluation (eval_none if not available)
//   depth:      search depth (0 for quiescence search)
//   flag_age:   low 2 bits = bound flag, high 6 bits = search generation
typedef struct {
    U32 hash_upper;
    int score;
    int move;
    I16 eval;
    uint8_t depth;
    uint8_t flag_age;
} tt;

_Static_assert(sizeof(tt) == 16, "tt entry must be 16 bytes");

// unpacked probe result returned to search
typedef struct {
    int score;
    int move;
    int eval;
    int depth;
    int flag;
} tt_data;

void clear_hash_table(void);
void tt_new_search(void);
int probe_hash_entry(tt_data *out);
void write_hash_entry(int score, int depth, int hash_flag, int best_move, int static_eval);

#endif
