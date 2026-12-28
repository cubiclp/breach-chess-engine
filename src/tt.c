#include "tt.h"
#include "types.h"
#include "search.h"
#include "board.h"
#include "eval.h"

typedef struct {
    tt entries[tt_bucket_size];
} tt_bucket;

_Static_assert(sizeof(tt_bucket) == 64, "tt bucket must fit in one 64-byte cache line");

_Alignas(64) static tt_bucket hash_table[hash_buckets];
static uint8_t tt_age = 0;

void clear_hash_table(void)
{
    memset(hash_table, 0, sizeof(hash_table));
    tt_age = 0;
}

void tt_new_search(void)
{
    tt_age = (uint8_t)((tt_age + 1) & 63);
}

int probe_hash_entry(tt_data *out)
{
    tt_bucket *bucket = &hash_table[hash_key & hash_mask];
    U32 hash_upper = (U32)(hash_key >> 32);

    for (int i = 0; i < tt_bucket_size; i++)
    {
        tt *entry = &bucket->entries[i];
        uint8_t flag = entry->flag_age & 3;

        if (flag == hash_flag_none)
        {
            return 0;
        }

        if (entry->hash_upper == hash_upper)
        {
            int score = entry->score;

            // retrieve score independent from the actual path
            // from root node (position) to current node (position)
            if (score < -mate_score) score += ply;
            if (score > mate_score) score -= ply;

            out->score = score;
            out->move  = entry->move;
            out->eval  = entry->eval;
            out->depth = entry->depth;
            out->flag  = flag;
            return 1;
        }
    }

    return 0;
}

void write_hash_entry(int score, int depth, int hash_flag, int best_move, int static_eval)
{
    tt_bucket *bucket = &hash_table[hash_key & hash_mask];
    U32 hash_upper = (U32)(hash_key >> 32);

    tt *replace = &bucket->entries[0];
    int worst_quality = 1000000;

    // slots fill from 0..3 and are never cleared individually, so an empty slot
    // means this position cannot appear later in the bucket
    for (int i = 0; i < tt_bucket_size; i++)
    {
        tt *entry = &bucket->entries[i];
        uint8_t flag = entry->flag_age & 3;

        if (flag == hash_flag_none || entry->hash_upper == hash_upper)
        {
            replace = entry;
            break;
        }

        int age_diff = (int)(((unsigned)tt_age - (unsigned)(entry->flag_age >> 2)) & 63U);
        int quality = entry->depth - age_diff * 8;
        if (quality < worst_quality)
        {
            worst_quality = quality;
            replace = entry;
        }
    }

    uint8_t old_flag = replace->flag_age & 3;
    int same_pos = (old_flag != hash_flag_none && replace->hash_upper == hash_upper);

    // keep a much deeper entry for the same position from the current search
    if (same_pos && (replace->flag_age >> 2) == tt_age
        && hash_flag != hash_flag_exact && depth + 3 < replace->depth)
    {
        if (best_move != 0 && replace->move == 0)
        {
            replace->move = best_move;
        }
        return;
    }

    // no move found at this node (fail low): keep the old move if the entry
    // belongs to the same position, so we don't throw away a useful ordering hint
    if (best_move == 0 && same_pos)
    {
        best_move = replace->move;
    }

    // keep the old static eval if this write did not compute one (e.g. in check)
    if (static_eval == eval_none && same_pos)
    {
        static_eval = replace->eval;
    }
    else if (static_eval != eval_none)
    {
        if (static_eval > 31000) static_eval = 31000;
        if (static_eval < -31000) static_eval = -31000;
    }

    // store score independent from actual path from root position to current position
    if (score < -mate_score) score -= ply;
    if (score > mate_score) score += ply;

    replace->hash_upper = hash_upper;
    replace->score      = score;
    replace->move       = best_move;
    replace->eval       = (I16) static_eval;
    replace->depth      = (uint8_t) depth;
    replace->flag_age   = (uint8_t)((tt_age << 2) | (hash_flag & 3));
}