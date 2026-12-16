// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-16
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file generate_operators.h  ----------
//    generation of the assembly language operators
//-------------------------------------------------

#ifndef GENERATE_OPERATORS_H
#define GENERATE_OPERATORS_H

#include <stdint.h>
#include "avl_identifiers.h"

// A symbol of the compiled text: the tag (TAGO, TAGF or TAGN) selects what the union
// holds - a character, a macrodigit or the label of a function.
typedef struct linkti
{
    uint32_t tag;
    union
    {
        char infoc;
        uint32_t coden;
        T_LABEL *codef;
    } info;
} T_LINKTI;

// Generators of assembly language statements (see generate_operators.c).
extern void generate_operator(uint8_t operator);
extern void generate_operator_l(uint8_t operator, T_LABEL *l);
extern void generate_operator_n(uint8_t operator, uint8_t n);
extern void generate_operator_n_m(uint8_t operator, uint8_t n, uint8_t m);
extern void generate_operator_s(uint8_t operator, const T_LINKTI *code);
extern void generate_symbol(const T_LINKTI *code);
#if defined REFALAB_DEBUG
extern const char *operator_name(uint8_t operator);
extern void debug_print_symbol(const T_LINKTI *code);
#endif

#endif
