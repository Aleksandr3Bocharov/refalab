// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-09
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file xlexical.c  ----------
//                 Lexical MO:
//     Numb, Symb, First, Last,
//     Left, Right, Del_left, Del_right,
//     Length, Lengthw, Multe,
//     Chr, Ord, Upper, Lower,
//     Empty, Unbrackets,
//     Reverse, Reversew
//----------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include "refalab.h"
#include "interface.h"

// Numb: <Numb e.D> - converts a number written with characters into a macrodigit with a sign if needed:
// decimal, octal (a leading 0) or hexadecimal (0x), with an optional sign; an empty argument is zero.
// The absolute value is limited by 4294967295; the result is in the normal form. FAIL for anything else.
static void numb_(void)
{
    do
    {
        T_LINKCB *current_argument = refal.previous_argument->next;
        if (current_argument == refal.next_argument)
        {
            refal.previous_argument->tag = TAGN;
            refal.previous_argument->info.code = NULL;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        const char sign = current_argument->info.infoc;
        const T_LINKCB *sign_argument = current_argument;
        if (current_argument->tag == TAGO && (sign == '-' || sign == '+'))
        {
            if (current_argument->next == refal.next_argument)
                break;
            current_argument = current_argument->next;
            if (sign == '+')
                sign_argument = current_argument;
        }
        T_LINKCB *number_argument = current_argument;
        uint8_t base = 10;
        if (current_argument->tag == TAGO && current_argument->info.infoc == '0')
        {
            T_LINKCB *next_argument = current_argument->next;
            if (next_argument != refal.next_argument && next_argument->tag == TAGO)
            {
                char next_char = next_argument->info.infoc;
                if (next_char == 'x')
                {
                    base = 16;
                    current_argument = next_argument->next;
                    if (current_argument == refal.next_argument)
                        break;
                }
                else
                {
                    base = 8;
                    current_argument = next_argument;
                }
            }
        }
        uint64_t number = 0;
        bool impossible = false;
        for (; current_argument != refal.next_argument; current_argument = current_argument->next)
        {
            if (current_argument->tag != TAGO)
            {
                impossible = true;
                break;
            }
            char digit_char = current_argument->info.infoc;
            uint64_t digit_value = 0;
            bool is_valid_digit = false;
            if (digit_char >= '0' && digit_char <= '9')
            {
                digit_value = (uint64_t)(digit_char - '0');
                if (base == 10 || base == 16 || (base == 8 && digit_value <= 7))
                    is_valid_digit = true;
            }
            else if (base == 16)
            {
                if (digit_char >= 'a' && digit_char <= 'f')
                {
                    is_valid_digit = true;
                    digit_value = (uint64_t)(digit_char - 'a' + 10);
                }
                else if (digit_char >= 'A' && digit_char <= 'F')
                {
                    is_valid_digit = true;
                    digit_value = (uint64_t)(digit_char - 'A' + 10);
                }
            }
            if (!is_valid_digit)
            {
                impossible = true;
                break;
            }
            number = number * base + digit_value;
            if (number > MAX_NUMBER)
            {
                impossible = true;
                break;
            }
        }
        if (impossible)
            break;
        if (number == 0 && sign == '-')
            sign_argument = number_argument;
        number_argument->tag = TAGN;
        number_argument->info.code = NULL;
        pcoden(number_argument, (uint32_t)number);
        transplantation(refal.previous_result, sign_argument->previous, number_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char numb_0[] = {Z4 'N', 'U', 'M', 'B', (char)4};
G_L_B uint8_t refalab_numb = '\122';
void (*numb_1)(void) = numb_;

// Symb: <Symb s.B e.N> - writes the long integer e.N (not above 4294967295 in absolute value) with characters
// in the base B (8, 10 or 16). A plus sign is not written, zero is '0', a hexadecimal number gets the
// prefix 0x with upper case digits and an octal one the prefix 0. FAIL for a wrong base or number.
static void symb_(void)
{
    do
    {
        T_LINKCB *current_argument = refal.previous_argument->next;
        size_t argument_length = 1;
        if (current_argument->tag != TAGN)
            break;
        uint32_t base = gcoden(current_argument);
        if (base != 8 && base != 10 && base != 16)
            break;
        argument_length++;
        current_argument = current_argument->next;
        char sign = current_argument->info.infoc;
        T_LINKCB *sign_argument = current_argument;
        if (current_argument->tag == TAGO && (sign == '-' || sign == '+'))
        {
            if (current_argument->next == refal.next_argument)
                break;
            argument_length++;
            current_argument = current_argument->next;
            if (sign == '+')
                sign_argument = current_argument;
        }
        else
            sign = '+';
        T_LINKCB *begin_number_argument = current_argument;
        while (current_argument->tag == TAGN && gcoden(current_argument) == 0)
        {
            argument_length++;
            current_argument = current_argument->next;
        }
        uint8_t i;
        bool impossible = false;
        for (i = 0; current_argument != refal.next_argument; i++, argument_length++, current_argument = current_argument->next)
            if (current_argument->tag != TAGN || i == 1)
            {
                impossible = true;
                break;
            }
        if (impossible)
            break;
        if (i == 0)
        {
            char number_string[4];
            if (base == 8)
                sprintf(number_string, "0%" PRIo32, 0);
            else if (base == 10)
                sprintf(number_string, "%" PRIu32, 0);
            else
                sprintf(number_string, "0x%" PRIX32, 0);
            const size_t number_length = strlen(number_string);
            if (number_length > argument_length)
                if (!extended_insert_from_free_memory(refal.next_result, number_length - argument_length))
                    return;
            current_argument = set_string_expression(number_string, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, current_argument->next);
            return;
        }
        current_argument = current_argument->previous;
        uint32_t number = gcoden(current_argument);
        char number_string[13];
        if (base == 8)
            sprintf(number_string, "0%" PRIo32, number);
        else if (base == 10)
            sprintf(number_string, "%" PRIu32, number);
        else
            sprintf(number_string, "0x%" PRIX32, number);
        const size_t number_length = strlen(number_string);
        const size_t result_need = number_length + (sign == '-' ? 1 : 0);
        if (result_need > argument_length)
            if (!extended_insert_from_free_memory(refal.next_result, result_need - argument_length))
                return;
        transplantation(refal.next_argument->previous, refal.next_result, sign_argument);
        current_argument = set_string_expression(number_string, begin_number_argument->previous);
        transplantation(refal.previous_result, sign_argument->previous, current_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char symb_0[] = {Z4 'S', 'Y', 'M', 'B', (char)4};
G_L_B uint8_t refalab_symb = '\122';
void (*symb_1)(void) = symb_;

// First: <First n.N e.E> --> (e.E1) e.E2, where e.E1 is the first N terms of e.E (level zero).
// FAIL when e.E has fewer than N terms.
static void first_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        T_LINKCB *current_argument = first_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->next;
            if (current_argument == refal.next_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGLB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        current_argument = current_argument->next;
        refal.previous_argument->tag = TAGLB;
        refal.previous_argument->info.codep = first_argument;
        first_argument->tag = TAGRB;
        first_argument->info.codep = refal.previous_argument;
        transplantation(refal.previous_argument, first_argument, current_argument);
        transplantation(refal.previous_result, refal.next_result, refal.next_argument);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char first_0[] = {Z5 'F', 'I', 'R', 'S', 'T', (char)5};
G_L_B uint8_t refalab_first = '\122';
void (*first_1)(void) = first_;

// Last: <Last n.N e.E> --> (e.E1) e.E2, where e.E2 is the last N terms of e.E.
// FAIL when e.E has fewer than N terms.
static void last_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        T_LINKCB *current_argument = refal.next_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->previous;
            if (current_argument == first_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGRB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        current_argument = current_argument->previous;
        refal.previous_argument->tag = TAGLB;
        refal.previous_argument->info.codep = first_argument;
        first_argument->tag = TAGRB;
        first_argument->info.codep = refal.previous_argument;
        transplantation(refal.previous_argument, current_argument, refal.next_argument);
        transplantation(refal.previous_result, first_argument, refal.next_argument);
        transplantation(refal.next_result->previous, refal.next_result, refal.next_argument);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char last_0[] = {Z4 'L', 'A', 'S', 'T', (char)4};
G_L_B uint8_t refalab_last = '\122';
void (*last_1)(void) = last_;

// Left: <Left n.N e.E> - the term number N from the beginning of e.E (level zero).
// FAIL when N is zero or e.E has fewer than N terms.
static void left_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        if (number == 0)
            break;
        T_LINKCB *current_argument = first_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->next;
            if (current_argument == refal.next_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGLB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        T_LINKCB *current_argument_begin = current_argument;
        if (current_argument->tag == TAGRB)
            current_argument_begin = current_argument->info.codep;
        transplantation(refal.previous_result, current_argument_begin->previous, current_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char left_0[] = {Z4 'L', 'E', 'F', 'T', (char)4};
G_L_B uint8_t refalab_left = '\122';
void (*left_1)(void) = left_;

// Right: <Right n.N e.E> - the term number N from the end of e.E; FAIL as for Left.
static void right_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        if (number == 0)
            break;
        T_LINKCB *current_argument = refal.next_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->previous;
            if (current_argument == first_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGRB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        T_LINKCB *current_argument_end = current_argument;
        if (current_argument->tag == TAGLB)
            current_argument_end = current_argument->info.codep;
        transplantation(refal.previous_result, current_argument->previous, current_argument_end->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char right_0[] = {Z5 'R', 'I', 'G', 'H', 'T', (char)5};
G_L_B uint8_t refalab_right = '\122';
void (*right_1)(void) = right_;

// Del_left: <Del_left n.N e.E> - e.E without its first N terms. FAIL when e.E has fewer terms.
static void del_left_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        if (number == 0)
            break;
        T_LINKCB *current_argument = first_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->next;
            if (current_argument == refal.next_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGLB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        T_LINKCB *current_argument_begin = current_argument;
        if (current_argument->tag == TAGRB)
            current_argument_begin = current_argument->info.codep;
        insert_to_free_memory(current_argument_begin->previous, current_argument->next);
        transplantation(refal.previous_result, first_argument, refal.next_argument);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char del_left_0[] = {Z0 'D', 'E', 'L', '_', 'L', 'E', 'F', 'T', (char)8};
G_L_B uint8_t refalab_del_left = '\122';
void (*del_left_1)(void) = del_left_;

// Del_right: <Del_right n.N e.E> - e.E without its last N terms. FAIL when e.E has fewer terms.
static void del_right_(void)
{
    do
    {
        T_LINKCB *first_argument = refal.previous_argument->next;
        if (first_argument == refal.next_argument || first_argument->tag != TAGN)
            break;
        const uint32_t number = gcoden(first_argument);
        if (number == 0)
            break;
        T_LINKCB *current_argument = refal.next_argument;
        bool impossible = false;
        for (uint32_t k = 0; k < number; k++)
        {
            current_argument = current_argument->previous;
            if (current_argument == first_argument)
            {
                impossible = true;
                break;
            }
            if (current_argument->tag == TAGRB)
                current_argument = current_argument->info.codep;
        }
        if (impossible)
            break;
        T_LINKCB *current_argument_end = current_argument;
        if (current_argument->tag == TAGLB)
            current_argument_end = current_argument->info.codep;
        insert_to_free_memory(current_argument->previous, current_argument_end->next);
        transplantation(refal.previous_result, first_argument, refal.next_argument);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char del_right_0[] = {Z1 'D', 'E', 'L', '_', 'R', 'I', 'G', 'H', 'T', (char)9};
G_L_B uint8_t refalab_del_right = '\122';
void (*del_right_1)(void) = del_right_;

// Length: <Length e.E> --> w.L e.E, where L is the number of all the symbols and brackets in e.E
// (a length that does not fit a macrodigit is returned as a bracketed pair of two macrodigits).
static void length_(void)
{
    uint64_t length = 0;
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        length++;
        current_argument = current_argument->next;
    }
    if (length > MAX_NUMBER)
    {
        if (!extended_insert_from_free_memory(refal.previous_argument, 3))
            return;
        refal.previous_argument->tag = TAGLB;
        current_argument = refal.previous_argument->next;
        current_argument->tag = TAGN;
        current_argument->info.code = NULL;
        pcoden(current_argument, (uint32_t)(length >> 32));
        current_argument = current_argument->next;
        current_argument->tag = TAGN;
        current_argument->info.code = NULL;
        pcoden(current_argument, (uint32_t)length);
        current_argument = current_argument->next;
        current_argument->tag = TAGRB;
        current_argument->info.codep = refal.previous_argument;
        refal.previous_argument->info.codep = current_argument;
    }
    else
    {
        refal.previous_argument->tag = TAGN;
        refal.previous_argument->info.code = NULL;
        pcoden(refal.previous_argument, (uint32_t)length);
    }
    transplantation(refal.previous_result, refal.next_result, refal.next_argument);
    return;
}
char length_0[] = {Z6 'L', 'E', 'N', 'G', 'T', 'H', (char)6};
G_L_B uint8_t refalab_length = '\122';
void (*length_1)(void) = length_;

// Lengthw: <Lengthw e.E> --> w.L e.E, where L is the number of the terms of e.E at level zero.
static void lengthw_(void)
{
    uint64_t length = 0;
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        length++;
        if (current_argument->tag == TAGLB)
            current_argument = current_argument->info.codep;
        current_argument = current_argument->next;
    }
    if (length > MAX_NUMBER)
    {
        if (!extended_insert_from_free_memory(refal.previous_argument, 3))
            return;
        refal.previous_argument->tag = TAGLB;
        current_argument = refal.previous_argument->next;
        current_argument->tag = TAGN;
        current_argument->info.code = NULL;
        pcoden(current_argument, (uint32_t)(length >> 32));
        current_argument = current_argument->next;
        current_argument->tag = TAGN;
        current_argument->info.code = NULL;
        pcoden(current_argument, (uint32_t)length);
        current_argument = current_argument->next;
        current_argument->tag = TAGRB;
        current_argument->info.codep = refal.previous_argument;
        refal.previous_argument->info.codep = current_argument;
    }
    else
    {
        refal.previous_argument->tag = TAGN;
        refal.previous_argument->info.code = NULL;
        pcoden(refal.previous_argument, (uint32_t)length);
    }
    transplantation(refal.previous_result, refal.next_result, refal.next_argument);
    return;
}
char lengthw_0[] = {Z7 'L', 'E', 'N', 'G', 'T', 'H', 'W', (char)7};
G_L_B uint8_t refalab_lengthw = '\122';
void (*lengthw_1)(void) = lengthw_;

// Multe: <Multe n.N e.E> - N copies of e.E one after another (the empty expression when N is zero).
static void multe_(void)
{
    const T_LINKCB *symbol_number = refal.previous_argument->next;
    if (symbol_number == refal.next_argument || symbol_number->tag != TAGN)
    {
        refal.upshot = 2;
        return;
    }; // FAIL
    uint32_t number = gcoden(symbol_number);
    if (number == 0)
        return;
    const T_LINKCB *first_expression = symbol_number->next;
    if (first_expression == refal.next_argument)
        return;
    if (first_expression->next != refal.next_argument)
    {
        do
        {
            if (!copy_expression(refal.next_result->previous, first_expression->previous, refal.next_argument))
            {
                refal.upshot = 3;
                return;
            }; // LACK
            number--;
        } while (number >= 1);
    }
    else
    {
        if (number > 3)
            if (!extended_insert_from_free_memory(refal.next_result, number - 3))
                return; //  LACK
        const uint32_t expression_tag = first_expression->tag;
        void *expression_code = first_expression->info.code;
        T_LINKCB *current_argument = refal.next_result;
        for (uint32_t i = 0; i < number; i++)
        {
            current_argument = current_argument->next;
            current_argument->tag = expression_tag;
            current_argument->info.code = expression_code;
        }
        transplantation(refal.previous_result, refal.next_result, current_argument->next);
    }
    return;
}
char multe_0[] = {Z5 'M', 'U', 'L', 'T', 'E', (char)5};
G_L_B uint8_t refalab_multe = '\122';
void (*multe_1)(void) = multe_;

// Chr: <Chr e.N> - every macrodigit of e.N is replaced by the character with the 8-bit code (modulo 256).
static void chr_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        if (current_argument->tag == TAGN)
        {
            const char symbol = (char)gcoden(current_argument); // read before info.code is cleared: the union
            current_argument->tag = TAGO;
            current_argument->info.code = NULL;
            current_argument->info.infoc = symbol;
        }
        current_argument = current_argument->next;
    }
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char chr_0[] = {Z3 'C', 'H', 'R', (char)3};
G_L_B uint8_t refalab_chr = '\122';
void (*chr_1)(void) = chr_;

// Ord: <Ord e.C> - every character of e.C is replaced by the macrodigit with its 8-bit code.
static void ord_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        if (current_argument->tag == TAGO)
            current_argument->tag = TAGN;
        current_argument = current_argument->next;
    }
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char ord_0[] = {Z3 'O', 'R', 'D', (char)3};
G_L_B uint8_t refalab_ord = '\122';
void (*ord_1)(void) = ord_;

// Upper: <Upper e.C> - the lower case Latin letters of e.C are made upper case.
static void upper_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        if (current_argument->tag == TAGO)
            current_argument->info.infoc = (char)toupper((unsigned char)current_argument->info.infoc);
        current_argument = current_argument->next;
    }
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char upper_0[] = {Z5 'U', 'P', 'P', 'E', 'R', (char)5};
G_L_B uint8_t refalab_upper = '\122';
void (*upper_1)(void) = upper_;

// Lower: <Lower e.C> - the upper case Latin letters of e.C are made lower case.
static void lower_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        if (current_argument->tag == TAGO)
            current_argument->info.infoc = (char)tolower((unsigned char)current_argument->info.infoc);
        current_argument = current_argument->next;
    }
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char lower_0[] = {Z5 'L', 'O', 'W', 'E', 'R', (char)5};
G_L_B uint8_t refalab_lower = '\122';
void (*lower_1)(void) = lower_;

// Empty: <Empty e.E> - the empty expression (the argument is dropped).
static void empty_(void)
{
    return;
}
char empty_0[] = {Z5 'E', 'M', 'P', 'T', 'Y', (char)5};
G_L_B uint8_t refalab_empty = '\122';
void (*empty_1)(void) = empty_;

// Unbrackets: <Unbrackets (e.E)> --> e.E. FAIL unless the argument is one bracketed term.
static void unbrackets_(void)
{
    T_LINKCB *left_bracket = refal.previous_argument->next;
    T_LINKCB *right_bracket = left_bracket->info.codep;
    if (left_bracket->tag != TAGLB || right_bracket->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    transplantation(refal.previous_result, left_bracket, right_bracket);
    return;
}
char unbrackets_0[] = {Z2 'U', 'N', 'B', 'R', 'A', 'C', 'K', 'E', 'T', 'S', (char)10};
G_L_B uint8_t refalab_unbrackets = '\122';
void (*unbrackets_1)(void) = unbrackets_;

// Reverse: <Reverse e.E> - reverses the order of the terms of e.E at every level, brackets included.
static void reverse_(void)
{
    if (refal.previous_argument->next == refal.next_argument)
        return;
    T_LINKCB *current_argument = refal.previous_argument->next;
    while (current_argument != refal.next_argument)
    {
        T_LINKCB *next_argument = current_argument->next;
        current_argument->next = current_argument->previous;
        current_argument->previous = next_argument;
        if (current_argument->tag == TAGLB)
            current_argument->tag = TAGRB;
        else if (current_argument->tag == TAGRB)
            current_argument->tag = TAGLB;
        current_argument = next_argument;
    }
    T_LINKCB *first_term = refal.next_argument->previous;
    T_LINKCB *last_term = refal.previous_argument->next;
    refal.previous_argument->next = first_term;
    first_term->previous = refal.previous_argument;
    refal.next_argument->previous = last_term;
    last_term->next = refal.next_argument;
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char reverse_0[] = {Z7 'R', 'E', 'V', 'E', 'R', 'S', 'E', (char)7};
G_L_B uint8_t refalab_reverse = '\122';
void (*reverse_1)(void) = reverse_;

// Reversew: <Reversew e.E> - reverses the order of the terms of e.E at level zero only.
static void reversew_(void)
{
    if (refal.previous_argument->next == refal.next_argument)
        return;
    T_LINKCB *current_argument = refal.previous_argument->next;
    T_LINKCB *last_term_head = NULL;
    T_LINKCB *last_term_tail = NULL;
    while (current_argument != refal.next_argument)
    {
        T_LINKCB *current_term_begin = current_argument;
        T_LINKCB *current_term_end = current_argument;
        if (current_argument->tag == TAGLB)
        {
            current_term_end = current_argument->info.codep;
            current_argument = current_term_end->next;
        }
        else
            current_argument = current_argument->next;
        if (last_term_head == NULL)
        {
            current_term_end->next = refal.next_argument;
            last_term_tail = current_term_end;
        }
        else
        {
            current_term_end->next = last_term_head;
            last_term_head->previous = current_term_end;
        }
        last_term_head = current_term_begin;
    }
    refal.previous_argument->next = last_term_head;
    last_term_head->previous = refal.previous_argument;
    refal.next_argument->previous = last_term_tail;
    last_term_tail->next = refal.next_argument;
    transplantation(refal.previous_result, refal.previous_argument, refal.next_argument);
    return;
}
char reversew_0[] = {Z0 'R', 'E', 'V', 'E', 'R', 'S', 'E', 'W', (char)8};
G_L_B uint8_t refalab_reversew = '\122';
void (*reversew_1)(void) = reversew_;

//----------  end of file xlexical.c  ----------
