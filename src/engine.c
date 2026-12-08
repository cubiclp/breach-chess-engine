#include "types.h"
#include "board.h"
#include "attacks.h"
#include "movegen.h"
#include "eval.h"
#include "search.h"
#include "uci.h"
#include "weights.h"
#include "../tuner/tuner.h"


void init_all()
{
    init_leaper_attacks();
    init_sliders_attacks(bishop);
    init_sliders_attacks(rook);
    init_random_keys();
    init_search_tables();
    init_weights();
    init_eval();
    // clear hash table
    clear_hash_table();
}

void deinit_all()
{
    deinit_weights();
}

void bench()
{
    printf("startpos\n");
    parse_fen(start_position);
    perft_test(6);
    clear_hash_table();
    printf("kiwipete\n");
    parse_fen(tricky_position);
    perft_test(5);
}

void debug(char *fen)
{
    parse_fen(fen);
    U64 total = 0;
    for (int i = 0; i < 1; i++)
    {
        clear_hash_table();
        U64 time = get_time_ms();
        search_position(14);
        U64 end = get_time_ms();
        printf("%llu ms\n", end - time);
        total += end - time;
    }
    printf("%llu ms on average\n", total / 100);
}

#define WEIGHTS_FILE_PATH_FOR_TUNING "C:\\Users\\User\\Documents\\programs\\c\\breachengine\\data\\weights.txt"
#define DATA_SET_PATH_FOR_TUNING_LICHESS "C:\\Users\\User\\Documents\\programs\\.data\\lichess-big3-resolved.book"
#define DATA_SET_PATH_FOR_TUNING  "C:\\Users\\User\\Documents\\programs\\.data\\quiet-labeled.epd"

void texel_tune()
{
    side = white;
    tune(WEIGHTS_FILE_PATH_FOR_TUNING, DATA_SET_PATH_FOR_TUNING_LICHESS, 0);
}

//#define BREACH_DEBUG

int main()
{
    init_all();

#ifdef BREACH_DEBUG
    debug(start_position);
    debug(tricky_position);
    debug(killer_position);
    debug(cmk_position);
#else
    uci_loop();
#endif

    deinit_all();

    return 0;
}