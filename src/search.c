#include "search.h"
#include "attacks.h"
#include "movegen.h"
#include "eval.h"
#include "uci.h"
#include "board.h"
#include "tt.h"
#include "staticanalysis.h"
#include <stdarg.h>

int current_search_depth;

// most valuable victim & less valuable attacker

/*

    (Victims) Pawn Knight Bishop   Rook  Queen   King
  (Attackers)
        Pawn   105    205    305    405    505    605
      Knight   104    204    304    404    504    604
      Bishop   103    203    303    403    503    603
        Rook   102    202    302    402    502    602
       Queen   101    201    301    401    501    601
        King   100    200    300    400    500    600

*/

// MVV LVA [attacker][victim]
static int mvv_lva[12][12] = {
    105, 205, 305, 405, 505, 605,  105, 205, 305, 405, 505, 605,
   104, 204, 304, 404, 504, 604,  104, 204, 304, 404, 504, 604,
   103, 203, 303, 403, 503, 603,  103, 203, 303, 403, 503, 603,
   102, 202, 302, 402, 502, 602,  102, 202, 302, 402, 502, 602,
   101, 201, 301, 401, 501, 601,  101, 201, 301, 401, 501, 601,
   100, 200, 300, 400, 500, 600,  100, 200, 300, 400, 500, 600,

   105, 205, 305, 405, 505, 605,  105, 205, 305, 405, 505, 605,
   104, 204, 304, 404, 504, 604,  104, 204, 304, 404, 504, 604,
   103, 203, 303, 403, 503, 603,  103, 203, 303, 403, 503, 603,
   102, 202, 302, 402, 502, 602,  102, 202, 302, 402, 502, 602,
   101, 201, 301, 401, 501, 601,  101, 201, 301, 401, 501, 601,
   100, 200, 300, 400, 500, 600,  100, 200, 300, 400, 500, 600
};

#define max_ply 64

static int excluded_moves[64];
static int excluded_count;

// killer moves [id][ply]
static int killer_moves[2][max_ply];

// history moves [piece][board square]
static int history_moves[12][64];

static int counter_moves[12][64];

/*
      ================================
            Triangular PV table
      --------------------------------
        PV line: e2e4 e7e5 g1f3 b8c6
      ================================

           0    1    2    3    4    5

      0    m1   m2   m3   m4   m5   m6

      1    0    m2   m3   m4   m5   m6

      2    0    0    m3   m4   m5   m6

      3    0    0    0    m4   m5   m6

      4    0    0    0    0    m5   m6

      5    0    0    0    0    0    m6
*/

static int pv_length[max_ply];

static int pv_table[max_ply][max_ply];

static int follow_pv, score_pv;

static inline void enable_pv_scoring(moves *move_list)
{
    follow_pv = 0;

    for (int count = 0; count < move_list->count; count++)
    {
        if (pv_table[0][ply] == move_list->moves[count])
        {
            score_pv = 1;
            follow_pv = 1;
        }
    }
}

#define MOVE_SCORE_PV 20000
#define MOVE_SCORE_TT 15000
#define MOVE_SCORE_GOOD_CAPTURES 10000
#define MOVE_SCORE_PROMOTION_QUEEN 9500
#define MOVE_SCORE_FIRST_KILLER 9000
#define MOVE_SCORE_SECOND_KILLER 8000
#define MOVE_SCORE_COUNTER 7500
#define MOVE_SCORE_HISTORY_MAX 7000
#define MOVE_SCORE_PROMOTION_NON_QUEEN (-8000)
#define MOVE_SCORE_BAD_CAPTURES (-10000)

/*  =======================
         Move ordering
    =======================

    1. PV move                      20000
    2. Transposition table move     15000
    3. Good captures in MVV/LVA     10000+
    4. 1st killer move              9000
    5. 2nd killer move              8000
    6. History moves                +-7000
    7. Unsorted moves               0
    8. Bad captures                 -10000
*/

static inline int score_move(int move, int tt_move, int use_see, int countermove)
{
    if (score_pv)
    {
        if (pv_table[0][ply] == move)
        {
            score_pv = 0;
            return MOVE_SCORE_PV;
        }
    }

    if (tt_move && move == tt_move)
    {
        return MOVE_SCORE_TT;
    }

    // score capture move
    if (get_move_capture(move))
    {
        int target_piece = piece_P;
        int start_piece, end_piece;
        if (side == white)
        {
            start_piece = piece_p;
            end_piece = piece_k;
        }
        else
        {
            start_piece = piece_P;
            end_piece = piece_K;
        }
        for (int bb_piece = start_piece; bb_piece <= end_piece; bb_piece++)
        {
            if (get_bit(bitboards[bb_piece], get_move_target(move)))
            {
                target_piece = bb_piece;
                break;
            }
        }
        if (use_see)
        {
            int mvv = mvv_lva[get_move_piece(move)][target_piece];
            int attacker = get_move_piece(move) % 6;
            int victim   = target_piece % 6;
            int good     = see_values[victim] >= see_values[attacker] || see_ge(move, 0);
            return good ? mvv + MOVE_SCORE_GOOD_CAPTURES : mvv + MOVE_SCORE_BAD_CAPTURES;
        } else
        {
            return mvv_lva[get_move_piece(move)][target_piece] + MOVE_SCORE_GOOD_CAPTURES;
        }
    }
    // score quiet move
    else
    {
        // quiet promotions: queen first, underpromotions last
        int promoted = get_move_promoted(move);
        if (promoted)
        {
            if (promoted == piece_Q || promoted == piece_q) return MOVE_SCORE_PROMOTION_QUEEN;
            return MOVE_SCORE_PROMOTION_NON_QUEEN;   // below any history value (history stays within ±7000)
        }
        // score 1st killer move
        if (killer_moves[0][ply] == move)
        {
            return MOVE_SCORE_FIRST_KILLER;
        }
        else if (killer_moves[1][ply] == move)
        {
            return MOVE_SCORE_SECOND_KILLER;
        }
        else if (countermove != 0 && move == countermove)
        {
            return MOVE_SCORE_COUNTER;
        }
        // history moves
        else
        {
            return history_moves[get_move_piece(move)][get_move_target(move)];
        }
    }

    return 0;
}

static inline void score_moves(moves *move_list, int *scores_out, int tt_move, int use_see, int countermove)
{
    for (int count = 0; count < move_list->count; count++)
    {
        scores_out[count] = score_move(move_list->moves[count], tt_move, use_see, countermove);
    }
}


// arranges the list such that moves[move_index] has the highest scoring move
static inline void arrange_next_move(moves *move_list, int *scores, int move_index)
{
    if (move_index == move_list->count - 1)
    {
        // only one move remaining in the list
        return;
    }

    int best_index = move_index;
    for (int i = move_index + 1; i < move_list->count; i++)
    {
        if (scores[i] > scores[best_index])
        {
            best_index = i;
        }
    }

    // best move already inplace
    if (best_index == move_index)
    {
        return;
    }

    int move_temp = move_list->moves[move_index];
    int score_temp = scores[move_index];
    move_list->moves[move_index] = move_list->moves[best_index];
    scores[move_index] = scores[best_index];
    move_list->moves[best_index] = move_temp;
    scores[best_index] = score_temp;
}

void print_move_scores(moves *move_list, int use_see)
{
    printf("  Move scores: \n\n");
    for (int count = 0; count < move_list->count; count++)
    {
        printf("  move: ");
        print_move(move_list->moves[count]);
        printf(" score: %d\n", score_move(move_list->moves[count], 0, use_see, 0));
    }
}

static inline int is_repetition(void)
{
    for (int index = 0; index < repetition_index; index++)
    {
        if (repetition_table[index] == hash_key)
        {
            return 1;
        }
    }
    return 0;
}

static inline void update_history(int piece, int target, int bonus)
{
    int *h = &history_moves[piece][target];
    *h += bonus - *h * abs(bonus) / MOVE_SCORE_HISTORY_MAX;
}

static inline void age_history(void)
{
    for (int i = 0; i < 12; i++)
    {
        for (int j = 0; j < 64; j++)
        {
            history_moves[i][j] /= 2;
        }
    }
}

void clear_history(void)
{
    memset(history_moves, 0, sizeof(history_moves));
    memset(counter_moves, 0, sizeof(counter_moves));
}

// refine static eval using a TT score when its bound tightens the estimate
static inline int refine_eval(int static_eval, const tt_data *tte)
{
    if (abs(tte->score) >= mate_score)
    {
        return static_eval;
    }

    if (tte->flag == hash_flag_exact
        || (tte->flag == hash_flag_beta  && tte->score > static_eval)
        || (tte->flag == hash_flag_alpha && tte->score < static_eval))
    {
        return tte->score;
    }

    return static_eval;
}

static inline int quiescene(int alpha, int beta)
{
    if ((nodes & 2047) == 0)
    {
        communicate();
    }

    // too deep ply, array overflow, likely this is never reached (64 plys deep)
    if (ply >= max_ply - 1)
    {
        return evaluate();
    }

    int pv_node = beta - alpha > 1;

    tt_data tte;
    int tt_hit = probe_hash_entry(&tte);
    int tt_move = tt_hit ? tte.move : 0;

    if (!pv_node && tt_hit)
    {
        if (tte.flag == hash_flag_exact) return tte.score;
        if (tte.flag == hash_flag_alpha && tte.score <= alpha) return alpha;
        if (tte.flag == hash_flag_beta  && tte.score >= beta)  return beta;
    }

    nodes++;

    int in_check = is_square_attacked((side == white)
        ? get_ls1b_index(bitboards[piece_K])
        : get_ls1b_index(bitboards[piece_k]), side ^ 1);

    int raw_eval = eval_none;

    if (!in_check)
    {
        raw_eval = (tt_hit && tte.eval != eval_none) ? tte.eval : evaluate();
        int stand_pat = tt_hit ? refine_eval(raw_eval, &tte) : raw_eval;

        // fail hard cutoff
        if (stand_pat >= beta)
        {
            return beta;
        }

        if (stand_pat > alpha)
        {
            alpha = stand_pat;
        }
    }

    moves move_list[1];
    if (in_check)
    {
        generate_moves(move_list);
    }
    else
    {
        generate_captures(move_list);
    }

    int move_scores[256];
    score_moves(move_list, move_scores, tt_move, 0, 0);

    int legal_moves = 0;
    int best_move = 0;

    for (int count = 0; count < move_list->count; count++)
    {
        arrange_next_move(move_list, move_scores, count);

        int move = move_list->moves[count];

        if (!in_check && see(move) < 0)
        {
            continue;
        }

        copy_board();
        ply++;

        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;

        if (make_move(move) == 0)
        {
            // illegal move
            ply--;

            // decrement repetition index
            repetition_index--;

            continue;
        }

        legal_moves++;

        int score = -quiescene(-beta, -alpha);

        ply--;

        // decrement repetition index
        repetition_index--;

        restore_board();

        if (stopped == 1)
        {
            return 0;
        }

        // found a better move
        if (score > alpha)
        {
            alpha = score;
            best_move = move;

            // fail hard beta cutoff
            if (score >= beta)
            {
                write_hash_entry(beta, 0, hash_flag_beta, best_move, raw_eval);
                return beta;
            }
        }
    }

    if (in_check && legal_moves == 0)
    {
        return -mate_value + ply;
    }

    write_hash_entry(alpha, 0, hash_flag_alpha, best_move, raw_eval);

    // node/move fails low
    return alpha;
}

// maybe decrease this to 3 or 2
static const int reduction_limit = 3;

static int static_evals[max_ply];

static int lmr_table[64][64];

void init_search_tables(void)
{
    for (int d = 1; d < 64; d++)
    {
        for (int m = 1; m < 64; m++)
        {
            lmr_table[d][m] = (int)(0.75 + log(d) * log(m) / 2.25);
        }
    }
}

static inline int futility_margin(int depth)
{
    return 100 + 80 * depth;
}

static inline int lmp_margin(int depth, int improving)
{
    return (3 + depth * depth) / (2 - improving);
}

static inline int see_prune_margin(int depth, int is_quiet)
{
    return is_quiet ? -25 * depth * depth : -90 * depth * depth;
}
static inline int draw_score()
{
    return (ply & 1) ?  current_personality.contempt : -current_personality.contempt;
}

// negamax alpha beta search
static inline int negamax(int alpha, int beta, int depth, int can_null, int prev_move)
{
    int score;

    int hash_flag = hash_flag_alpha;

    // best move found at this node, stored in the transposition table
    int best_move = 0;

    if (ply && is_repetition())
    {
        return draw_score();
    }

    if ((nodes & 2047) == 0)
    {
        communicate();
    }

    pv_length[ply] = ply;

    // too deep ply, array overflow, likely this is never reached (64 plys deep)
    if (ply >= max_ply - 1)
    {
        return evaluate();
    }

    int in_check = is_square_attacked((side == white)
        ? get_ls1b_index(bitboards[piece_K])
        : get_ls1b_index(bitboards[piece_k]), side ^ 1);

    // check for 50 move rule
    if (ply && half_move_clock >= 100 && !in_check)
    {
        return draw_score();
    }

    if (in_check) depth++;
    if (depth <= 0) return quiescene(alpha, beta);

    // a hack by Pedro Castro to figure out whether the current is PV node or not
    int pv_node = beta - alpha > 1;

    tt_data tte;
    int tt_hit = probe_hash_entry(&tte);
    int tt_move = tt_hit ? tte.move : 0;

    // read hash entry if not root ply and not PV node
    if (ply && !pv_node && tt_hit && tte.depth >= depth)
    {
        if (tte.flag == hash_flag_exact) return tte.score;
        if (tte.flag == hash_flag_alpha && tte.score <= alpha) return alpha;
        if (tte.flag == hash_flag_beta  && tte.score >= beta)  return beta;
    }

    nodes++;

    int worst_root = ply == 0 && current_personality.worst_move;

    int raw_eval = eval_none;
    int static_eval = eval_none;
    if (!in_check)
    {
        raw_eval = (tt_hit && tte.eval != eval_none) ? tte.eval : evaluate();
        static_eval = tt_hit ? refine_eval(raw_eval, &tte) : raw_eval;
    }
    static_evals[ply] = raw_eval;

    int improving = 0;
    if (!in_check)
    {
        if (ply >= 2 && static_evals[ply - 2] != eval_none)
        {
            improving = raw_eval > static_evals[ply - 2];
        }
        else if (ply >= 4 && static_evals[ply - 4] != eval_none)
        {
            improving = raw_eval > static_evals[ply - 4];
        }
    }

    // reverse futility pruning: static eval is so far above beta that a shallow search won't change that
    int rfp_margin = (improving ? 80 : 100) * depth;
    if (!pv_node && !in_check && depth <= 6 && abs(beta) < mate_score && static_eval - rfp_margin >= beta)
    {
        return beta;
    }

    int legal_moves = 0;

    int has_non_pawn = (occupancies[side] & ~(bitboards[side * 6 + piece_P] | bitboards[side * 6 + piece_K])) != 0;

    // null move pruning
    if (!pv_node && can_null && !in_check && ply > 0
        && depth >= 3 && static_eval >= beta
        && abs(beta) < mate_score && has_non_pawn)
    {
        copy_board();

        ply++;

        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;

        if (enpassant != no_sq)
        {
            hash_key ^= enpassant_keys[enpassant];
        }

        enpassant = no_sq;
        side ^= 1;
        hash_key ^= side_key;

        int eval_bonus = (static_eval - beta) / 200;
        if (eval_bonus > 3) eval_bonus = 3;

        int R = 3 + depth / 3 + eval_bonus;
        int next_depth = depth - 1 - R;
        if (next_depth < 1) next_depth = 1;

        // depth - 1 - R, R grows with depth
        score = -negamax(-beta, -beta + 1, next_depth, 0, 0);

        ply--;

        // decrement repetition index
        repetition_index--;

        restore_board();

        if (stopped == 1)
        {
            return 0;
        }

        // fail hard beta cutoff
        if (score >= beta)
        {
            // node/move fails high
            return beta;
        }
    }

    // internal iterative reduction
    if (depth >= 4 && tt_move == 0)
    {
        depth--;
    }

    moves move_list[1];
    generate_moves(move_list);

    if (follow_pv)
    {
        enable_pv_scoring(move_list);
    }

    int countermove = 0;
    if (prev_move != 0)
    {
        countermove = counter_moves[get_move_piece(prev_move)][get_move_target(prev_move)];
    }

    int move_scores[256];
    score_moves(move_list, move_scores, tt_move, 1, countermove);

    int moves_searched = 0;

    int quiets[256];
    int quiet_count = 0;

    for (int count = 0; count < move_list->count; count++)
    {
        arrange_next_move(move_list, move_scores, count);

        int move = move_list->moves[count];
        int move_score = move_scores[count];

        if (ply == 0 && excluded_count > 0)
        {
            int excluded = 0;
            for (int i = 0; i < excluded_count; i++)
            {
                if (move == excluded_moves [i])
                {
                    excluded = 1;
                    break;
                }
            }
            if (excluded)
            {
                continue;
            }
        }

        int is_quiet = get_move_capture(move) == 0 && get_move_promoted(move) == 0;

        // SEE pruning
        if (moves_searched > 0 && !pv_node && !in_check && depth <= 6
            && get_move_promoted(move) == 0 && abs(alpha) < mate_score)
        {
            if (!see_ge(move, see_prune_margin(depth, is_quiet)))
            {
                continue;
            }
        }

        copy_board();
        ply++;

        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;

        if (make_move(move_list->moves[count]) == 0)
        {
            // illegal move
            ply--;

            // decrement repetition index
            repetition_index--;

            continue;
        }

        legal_moves++;

        int gives_check = -1;

        // Quiet move pruning (Futility Pruning & Late Move Pruning) on non-PV nodes.
        // Checked after make_move so checking moves are never pruned, and after
        // legal_moves++ so pruned moves can never fake checkmate/stalemate.
        if (moves_searched > 0 && !pv_node && !in_check && is_quiet && abs(alpha) < mate_score)
        {
            int prune_fp = depth <= 3 && static_eval + futility_margin(depth) <= alpha;
            int prune_lmp = depth <= 5 && quiet_count >= lmp_margin(depth, improving);

            if (prune_fp || prune_lmp)
            {
                gives_check = is_square_attacked(get_ls1b_index(bitboards[side == white ? piece_K : piece_k]), side ^ 1);
                if (!gives_check)
                {
                    ply--;
                    repetition_index--;
                    restore_board();
                    continue;
                }
            }
        }

        if (worst_root)
        {
            score = negamax(-infinity, infinity, depth - 1, 1, move);
        }
        // full depth search
        else if (moves_searched == 0)
        {
            score = -negamax(-beta, -alpha, depth - 1, 1, move);
        }
        // LMR (late move reduction)
        else
        {

            // condition to consider LMR
            if(depth >= reduction_limit &&
                in_check == 0 &&
                is_quiet &&
                moves_searched >= 2 + pv_node)
            {
                if (gives_check == -1)
                {
                    gives_check = is_square_attacked(get_ls1b_index(bitboards[side == white ? piece_K : piece_k]), side ^ 1);
                }

                if (!gives_check)
                {
                    // search current move with reduced depth:
                    int R = lmr_table[depth < 63 ? depth : 63][moves_searched < 63 ? moves_searched : 63];
                    if (pv_node) R--;
                    // killer move check
                    if (move_score < MOVE_SCORE_PROMOTION_QUEEN && move_score > MOVE_SCORE_HISTORY_MAX) R--;
                    // check for history move
                    if (move_score >= -MOVE_SCORE_HISTORY_MAX && move_score <= MOVE_SCORE_HISTORY_MAX)
                    {
                        R -= move_score / 5000;
                    }
                    if (!improving) R++;
                    if (R < 1)
                    {
                        // hack to ensure that full-depth search is done
                        score = alpha + 1;
                    }
                    else
                    {
                        if (R > depth - 2) R = depth - 2;
                        score = -negamax(-alpha - 1, -alpha, depth - 1 - R, 1, move);
                    }
                }
                else
                {
                    score = alpha + 1;
                }
            }
            // hack to ensure that full-depth search is done
            else
            {
                score = alpha + 1;
            }

            // PVS (principle variation search)
            if(score > alpha)
            {
                // re-search at full depth but with narrowed score bandwith
                score = -negamax(-alpha - 1, -alpha, depth-1, 1, move);

                // if LMR fails re-search at full depth and full score bandwith
                if((score > alpha) && (score < beta))
                    score = -negamax(-beta, -alpha, depth-1, 1, move);
            }
        }


        ply--;

        // decrement repetition index
        repetition_index--;

        restore_board();

        if (stopped == 1)
        {
            return 0;
        }

        moves_searched++;

        // found a better move
        if (worst_root ? (score >= alpha) : (score > alpha))
        {
            hash_flag = hash_flag_exact;

            // remember the best move so far for the transposition table
            best_move = move_list->moves[count];

            // PV (principal variation) node/move
            alpha = score;

            pv_table[ply][ply] = move_list->moves[count];

            for (int next_ply = ply + 1; next_ply < pv_length[ply + 1]; next_ply++)
            {
                pv_table[ply][next_ply] = pv_table[ply + 1][next_ply];
            }

            pv_length[ply] = pv_length[ply + 1];

            //fail hard beta cutoff
            if (score >= beta)
            {
                if (!(ply == 0 && excluded_count > 0))
                {
                    write_hash_entry(beta, depth, hash_flag_beta, best_move, raw_eval);
                }

                // only for quiet moves
                if (is_quiet)
                {
                    // story killer moves
                    // killer moves (don't store the same move in both slots)
                    if (killer_moves[0][ply] != move_list->moves[count])
                    {
                        killer_moves[1][ply] = killer_moves[0][ply];
                        killer_moves[0][ply] = move_list->moves[count];
                    }

                    // history bonus for the cutoff move, malus for the quiets tried before it
                    int bonus = depth * depth;
                    if (bonus > 1600) bonus = 1600;
                    update_history(get_move_piece(move_list->moves[count]), get_move_target(move_list->moves[count]), bonus);
                    for (int i = 0; i < quiet_count; i++)
                    {
                        update_history(get_move_piece(quiets[i]), get_move_target(quiets[i]), -bonus);
                    }

                    // update counter moves
                    if (prev_move != 0)
                    {
                        counter_moves[get_move_piece(prev_move)][get_move_target(prev_move)] = move;
                    }
                }

                // move/node fails high
                return beta;
            }
        }

        if (get_move_capture(move_list->moves[count]) == 0 && get_move_promoted(move_list->moves[count]) == 0)
        {
            quiets[quiet_count++] = move_list->moves[count];
        }
    }

    // we have no legel moves left
    if (legal_moves == 0)
    {
        // we are in checkmate
        if (in_check)
        {
            return -mate_value + ply;
        }
        // we are in stalemate
        else
        {
            return 0;
        }
    }

    if (!worst_root && !(ply == 0 && excluded_count > 0))
    {
        write_hash_entry(alpha, depth, hash_flag, best_move, raw_eval);
    }

    // node/move fails low
    return alpha;
}

static int min_info_depth = 6;   // make this a UCI option later if you like

static void append(char *buf, size_t size, const char *fmt, ...)
{
    size_t len = strlen(buf);
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf + len, size - len, fmt, args);
    va_end(args);
}

typedef struct {
    int score;
    int length;
    int moves[max_ply];
} PVLine;

static void format_pv_info(char *buf, size_t size, int depth, int multipv_idx, const PVLine *line, U64 elapsed)
{
    buf[0] = '\0';
    U64 nps = nodes * 1000 / (elapsed ? elapsed : 1);

    if (line->score > -mate_value && line->score < -mate_score)
        append(buf, size,
               "info depth %d multipv %d score mate %d nodes %llu nps %llu time %llu pv ",
               depth, multipv_idx, -(line->score + mate_value + 1) / 2,
               (unsigned long long) nodes, nps, elapsed);

    else if (line->score > mate_score && line->score < mate_value)
        append(buf, size,
               "info depth %d multipv %d score mate %d nodes %llu nps %llu time %llu pv ",
               depth, multipv_idx, (mate_value - line->score + 1) / 2,
               (unsigned long long) nodes, nps, elapsed);

    else
        append(buf, size,
               "info depth %d multipv %d score cp %d nodes %llu nps %llu time %llu pv ",
               depth, multipv_idx, line->score,
               (unsigned long long) nodes, nps, elapsed);

    for (int i = 0; i < line->length; i++)
    {
        char mv[6];
        append(buf, size, "%s ", print_move_to_string(line->moves[i], mv));
    }
}

void search_position(int depth)
{
    starttime = get_time_ms();
    int score = 0;
    nodes = 0;
    stopped = 0;
    follow_pv = 0;
    score_pv = 0;

    memset(killer_moves, 0, sizeof(killer_moves));
    memset(pv_table, 0, sizeof(pv_table));
    memset(pv_length, 0, sizeof(pv_length));
    age_history();
    tt_new_search();

    for (int i = 0; i < max_ply; i++)
    {
        static_evals[i] = eval_none;
    }

    int alpha = -infinity;
    int beta = infinity;

    int best_root_move = 0;

    char info_buf[2048] = "";
    int info_printed = 0;

    // iterative deepening
    for (int current_depth = 1; current_depth <= depth; current_depth++)
    {
        current_search_depth = current_depth;

        if (stopped == 1)
        {
            break;
        }

        excluded_count = 0;

        PVLine pv_lines[64];
        int pv_count = 0;

        for (int pv = 1; pv <= multipv; pv++)
        {
            if (current_personality.worst_move || multipv > 1)
            {
                alpha = -infinity;
                beta = infinity;
                follow_pv = 0;
            }
            else
            {
                follow_pv = 1;
            }

            if (pv > 1)
            {
                pv_table[0][0] = 0;
                pv_length[0] = 0;
            }

            score = negamax(alpha, beta, current_depth, 1, 0);

            if (stopped == 1) break;

            if (current_personality.worst_move)
            {
                score = -score;
            }
            else if ((score <= alpha) || (score >= beta))
            {
                alpha = -infinity;
                beta = infinity;
                pv--;
                continue;
            }

            if (pv_table[0][0] == 0) break;

            if (pv == 1)
            {
                best_root_move = pv_table[0][0];
            }

            if (excluded_count < 64)
            {
                excluded_moves[excluded_count++] = pv_table[0][0];
            }

            if (multipv == 1)
            {
                alpha = score - 50;
                beta = score + 50;
            }

            PVLine new_line;
            new_line.score = score;
            new_line.length = pv_length[0] < max_ply ? pv_length[0] : max_ply;
            memcpy(new_line.moves, pv_table[0], sizeof(int) * new_line.length);

            int pos = pv_count++;
            while (pos > 0 && new_line.score > pv_lines[pos - 1].score)
            {
                pv_lines[pos] = pv_lines[pos - 1];
                pos--;
            }
            pv_lines[pos] = new_line;

            best_root_move = pv_lines[0].moves[0];
        }

        if (!stopped && pv_count > 0)
        {
            U64 elapsed = get_time_ms() - starttime;
            for (int i = 0; i < pv_count; i++)
            {
                format_pv_info(info_buf, sizeof(info_buf), current_depth, i + 1, &pv_lines[i], elapsed);
                if (current_depth >= min_info_depth || current_depth == depth)
                {
                    printf("%s\n", info_buf);
                    info_printed = 1;
                }
            }
        }
    }

    // never print an empty/garbage move (e.g. "stop" during depth 1)
    // safety in case of a stop during search 1 depth
    // just get the first legal move and play it instead of an illegal move
    if (best_root_move == 0)
    {
        moves ml[1];
        generate_moves(ml);
        for (int i = 0; i < ml->count; i++)
        {
            copy_board();
            int legal = make_move(ml->moves[i]);
            restore_board();
            if (legal)
            {
                best_root_move = ml->moves[i];
                break;
            }
        }
    }

    if (!info_printed && info_buf[0])
    {
        printf("%s\n", info_buf);
    }

    while (infinite && !stopped)
    {
        communicate();
#ifdef _WIN32
        Sleep(1);
#else
        usleep(1000);
#endif
    }

    char buf[6];
    printf("bestmove %s\n", print_move_to_string(best_root_move, buf));
}