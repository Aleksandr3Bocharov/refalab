// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-11-17
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file refalab.h  ----------
//          Interpretator version
//--------------------------------------

#ifndef REFALAB_H
#define REFALAB_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>

// Tag values of a list cell (T_LINKCB.tag).
// Even tags mark terms, odd tags mark brackets (see BRACKET below).
// TAGO: a symbol, TAGF: a function label, TAGN: a macrodigit, TAGR: a reference to a box
#define TAGO 0
#define TAGF 2
#define TAGN 4
#define TAGR 6
// TAGLB/TAGRB: structure brackets, TAGK/TAGD: call brackets '<' and '>'.
#define TAGLB 1
#define TAGRB 3
#define TAGK 5
#define TAGD 7

#define Z_0 0
#define Z1 '0', '0', '0', '0', '0',
#define Z2 '0', '0', '0', '0',
#define Z3 '0', '0', '0',
#define Z4 '0', '0',
#define Z5 '0',
#define Z6
#define Z7 '0', '0', '0', '0', '0', '0', '0',
#define Z0 '0', '0', '0', '0', '0', '0',

// Marker of a global (externally visible) label.
#define G_L_B
// Accessors for the macrodigit and the bracket-test macros.
#define gcoden(p) p->info.coden
#define pcoden(p, W) p->info.coden = W
#define BRACKET(b) (b->tag & 0001) != 0
#define NOT_BRACKET(b) (b->tag & 0001) == 0

#define NMBL sizeof(uint8_t)
#define ZBLL sizeof(uint32_t)
#define LBLL sizeof(void *)
#define SMBL (ZBLL + LBLL)

#define MAX_NUMBER UINT32_MAX

#define MAX_STOP INT32_MAX

// The platform is chosen by the directive REFALAB_POSIX or REFALAB_APPLE; with neither of them it is Windows.
// The directives are independent and must not be defined together.
#if defined REFALAB_POSIX && defined REFALAB_APPLE
#error "REFALAB_POSIX and REFALAB_APPLE cannot be defined together"
#endif
#if defined REFALAB_POSIX
#define MAX_PATHFILENAME 4096
#elif defined REFALAB_APPLE
#define MAX_PATHFILENAME 1024
#else
#define MAX_PATHFILENAME 260
#endif

// pragma for 1 byte aligniment structure ------------
#pragma pack(push, 1)

typedef struct linkcb
{
    struct linkcb *previous;
    struct linkcb *next;
    uint32_t tag;
    union
    {
        char infoc;
        uint32_t coden;
        struct linkcb *codep;
        uint8_t *codef;
        void *code;
    } info;
} T_LINKCB;

#pragma pack(pop)

// ---------- end of pragma ----------

typedef struct status_table
{
    struct status_table *previous;
    struct status_table *next;
    uint8_t state;
    T_LINKCB *dot;
    uint32_t step;
    uint32_t stop;
    T_LINKCB *view;
    T_LINKCB *store;
} T_STATUS_TABLE;

typedef struct timespec T_TIMESPEC;

typedef struct refal
{
    T_STATUS_TABLE *last_status_table;
    T_STATUS_TABLE *first_status_table;
    uint8_t upshot;
    T_LINKCB *previous_argument;
    T_LINKCB *next_argument;
    T_LINKCB *previous_result;
    T_LINKCB *next_result;
    T_STATUS_TABLE *current_status_table;
    T_LINKCB *free_memory_head;
    T_LINKCB *static_boxes;
    T_LINKCB *dynamic_boxes;
    struct
    {
        size_t argc;
        char **argv;
    } arg;
    struct
    {
        bool mode;
        T_TIMESPEC start_time;
        T_TIMESPEC stop_time;
    } timer;
} T_REFAL;

typedef struct big_number
{
    char sign;
    T_LINKCB *begin;
    T_LINKCB *end;
    size_t length;
} T_BIG_NUMBER;

#endif

//----------  end of file refalab.h ----------
