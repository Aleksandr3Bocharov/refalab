// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-11-17
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file interface.h  ----------
//           C-interface functions
//----------------------------------------

#ifndef INTERFACE_H
#define INTERFACE_H

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "refalab.h"

// C interface of the interpreter for the modules written in C (see interface.c).
// The state of the machine.
extern T_REFAL refal;

// Starting, ending and the command line of a program.
extern void refal_abort_end(const char *abort_message);
extern void delete_status_table(const T_STATUS_TABLE *status_table);
extern void insert_to_free_memory(T_LINKCB *before, T_LINKCB *after);
extern void refal_execute(uint8_t *refalab_function);
extern void refal_get_args(int argc, char *argv[]);
extern T_LINKCB *get_string_expression(char *string, size_t max_string_size, T_LINKCB *begin, const T_LINKCB *max_after);
extern void refal_initiate(void);
// Printing of expressions and of the state of a process.
extern void print_status_table(T_STATUS_TABLE *status_table, bool additional_info);
extern void print_expression(const char *begin_string, const T_LINKCB *before, const T_LINKCB *after, const bool new_line);
extern void print_expression_m(const char *begin_string, const T_LINKCB *before, const T_LINKCB *after, const bool new_line);
extern void print_expression_s(const char *begin_string, const T_LINKCB *before, const T_LINKCB *after, const bool new_line);
// Conversion between C strings and expressions.
extern bool set_eof_linkcb(int file_result, FILE *file, T_LINKCB *linkcb);
extern T_LINKCB *set_string_expression(const char *string, T_LINKCB *before);
extern void refal_terminate_memory(void);
#if defined REFALAB_DEBUG
extern void print_memory_state(void);
#endif
// Moving of expressions, long integers and comparisons.
extern void transplantation(T_LINKCB *where, T_LINKCB *before, T_LINKCB *after);
extern bool read_big_number_expression(T_BIG_NUMBER *big_number, const T_LINKCB *before, const T_LINKCB *after);
extern bool read_big_numbers_expression(T_BIG_NUMBER *big_number1, T_BIG_NUMBER *big_number2, const T_LINKCB *before, const T_LINKCB *middle, const T_LINKCB *after);
extern void exchange_big_numbers(T_BIG_NUMBER *big_number1, T_BIG_NUMBER *big_number2);
extern int8_t compare_big_numbers(const T_BIG_NUMBER *big_number1, const T_BIG_NUMBER *big_number2);
extern int8_t compare_big_numbers_absolute(const T_BIG_NUMBER *big_number1, const T_BIG_NUMBER *big_number2);
extern int8_t compare_expressions_lexicographic(const T_LINKCB *before, const T_LINKCB *middle, const T_LINKCB *after);
// Table of the open files, indexed by the number that a Refal program uses.
extern FILE *file_get(uint32_t id_number);
extern bool file_add(uint32_t id_number, FILE *file);
extern bool file_remove(uint32_t id_number);

// Copying, processes and the list of free cells (list memory).
extern bool copy_expression(T_LINKCB *where, T_LINKCB *before, T_LINKCB *after);
extern bool create_status_table(T_STATUS_TABLE *status_table);
extern bool exist_status_table(const T_STATUS_TABLE *status_table);
extern bool more_free_memory(void);
extern bool insert_from_free_memory(T_LINKCB *where, size_t count);
extern bool extended_insert_from_free_memory(T_LINKCB *where, size_t count);
extern bool insert_view_k_function_dot(T_STATUS_TABLE *status_table, uint8_t *refalab_function);
extern T_LINKCB *find_duplicate(const T_LINKCB *before, const T_LINKCB *after, const T_LINKCB *before_duplicate);
extern bool check_count_free_memory(size_t count);

#endif
