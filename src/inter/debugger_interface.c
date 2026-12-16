// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-11-17
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file debugger_interface.c  ----------
//       RefalAB debugger functions
//-------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <errno.h>
#include "refalab.h"
#include "debugger_interface.h"
#include "interface.h"
#include "interpreter.h"

// States of the debugger that runs a whole program (refal_debugger); the statuses of the program steps
// and the end of the run: NOT_YET and ALREADY are the states S1 and S2 of the trace control (see the
// manual, "Controlling the trace"), DONE - the program ended normally, TRAP - the stop on a trap function,
// ABEND/ABEND1 - the stop on the step limit or on a failure, EOJ - the final report.
typedef enum debugger_states
{
    DBG_NOT_YET,
    DBG_ALREADY,
    DBG_DONE,
    DBG_TRAP,
    DBG_ABEND,
    DBG_ABEND1,
    DBG_EOJ
} T_DEBUGGER_STATES;

// The same states for the debugger of a nested process (debugger_status_table, called by Try).
typedef enum status_table_debugger_states
{
    DB_NOT_YET,
    DB_ALREADY,
    DB_TRAP,
    DB_ABEND,
    DB_EOJ,
    DB_DO,
    DB_AB
} T_STATUS_TABLE_DEBUGGER_STATES;

// The conditions that were given for one function name: the trace conditions
// > (gt), >= (ge), = (eq), != (ne), < (lt), <= (le) and the trap (tr). The names are kept in a list.
typedef struct determination
{
    struct determination *next;
    bool gt;
    bool ge;
    bool eq;
    bool ne;
    bool lt;
    bool le;
    bool tr;
    char *identifier;
} T_DETERMINATION;
// The list of the functions that have conditions; a function that is not in the list gets dummy_determination
// (no condition at all).
static T_DETERMINATION *last_determination = NULL;
static T_DETERMINATION *current_determination;
static T_DETERMINATION dummy_determination = {NULL, 0, 0, 0, 0, 0, 0, 0, NULL};

// Switches of the trace: any trace condition was given; no condition > or >= (so the trace starts at once);
// no condition = (so every function is traced); the mode e._=; (a failed match is not fatal).
static bool trace_condition = false;
static bool ge_all = true;
static bool eq_all = true;
static bool e_empty = false;
// Flags: the conditions that were met inside the current trace level.
static bool was_ge;
static bool was_le;
static bool was_eq;
// The range of the trace (FROM and TO) and the step at which the run stops (STOP).
static uint32_t step_from = 0;
static uint32_t step_upto = 0;
static uint32_t step_stop = MAX_STOP;
// Counter of the garbage collections.
static uint32_t garbage_collection_number = 0; // garbage collection counter
// The line read from the user and the parsing of it: the name or the number that is being read.
static char *parameters = NULL;
static size_t parameter_delimiters;
static size_t parameter_length;
static char *parameter = NULL;
// The name of the leading function of the current step ('%' for a reference).
static char identifier[UINT8_MAX + 1];
// The numbers of the steps and the cells of the leading term and of its result that the trace works with.
static uint32_t printed_step;
static uint32_t current_step;
static uint32_t leading_term_step;
static uint32_t result_step;
static T_LINKCB *k;
static const T_LINKCB *next_k;
static T_LINKCB *previous_k;
static T_LINKCB *next_dot;
static const T_LINKCB *result_previous_k;
static const T_LINKCB *result_next_dot;
// The place where the trace of a function with >= or <= was started (to print its final result later).
static uint32_t current_step_ge;
static T_LINKCB *dot_ge;
static const T_LINKCB *previous_k_ge, *next_dot_ge;
static uint32_t current_step_le;
static T_LINKCB *dot_le;
static const T_LINKCB *previous_k_le, *next_dot_le;

static void init_determinations_flags(void);
static char *card(void);
static void get_parameter(void);
static bool get_determination(void);
static bool get_number(int32_t *number);
static bool get_yes_no(const char *answer);
static void debugger_status_table(T_STATUS_TABLE *status_table);
static void get_identifier(const T_STATUS_TABLE *status_table);
static void one_step(T_STATUS_TABLE *status_table);
static void print_leading_term(void);
static void print_final_result(uint32_t x_step, const T_LINKCB *x_previous_k, const T_LINKCB *x_next_dot);
static void print_immediate_result(void);
static void print_step(void);

// The hook of the debugger (see debugger_interface.h): set to debugger_status_table by refal_debugger.
void (*status_table_debugger)(T_STATUS_TABLE *) = NULL;

// The debugger. First the questions are asked, each answer is a list of function names or a number:
// > >= = != < <=  - the trace conditions, TRAP - the functions to stop at, STOP - the step to stop at,
// FROM, TO - the range of the steps to trace, and e._=; (y/n) - the mode where a failed match deletes the
// leading term instead of stopping the program. Then the program is run step by step with the trace
// according to the answers; the program ends with the exit code 0 (the debugger never returns).
// An error of the answers or of the memory ends the debugger.
void refal_debugger(T_STATUS_TABLE *status_table)
{
    // read task for debugging
    init_determinations_flags();
    //----------------------------------
    printf("\n ***** RefalAB debugger ***** \n");
    //----------------------------------
    printf("\n > (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    size_t i;
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        ge_all = false;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->gt = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n >= (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        ge_all = false;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->ge = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n = (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        eq_all = false;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->eq = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n != (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->ne = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n < (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->lt = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n <= (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        trace_condition = true;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->le = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    printf("\n TRAP (function list) : ");
    parameters = card();
    if (parameters == NULL)
    {
        printf("\nRefalAB debugger: no memory or EOF in stdin\n");
        exit(1);
    }
    for (i = 0; *(parameters + i) == ' ' || *(parameters + i) == ','; i++)
        ;
    if (*(parameters + i) != '\0')
    {
        parameter = parameters + i;
        while (*parameter != '\0')
        {
            get_parameter();
            get_determination();
            current_determination->tr = true;
            parameter += parameter_length + parameter_delimiters;
        }
    }
    //----------------------------------
    while (true)
    {
        printf("\n STOP (step number) : ");
        parameters = card();
        if (parameters == NULL)
        {
            printf("\nRefalAB debugger: no memory or EOF in stdin\n");
            exit(1);
        }
        for (i = 0; *(parameters + i) == ' '; i++)
            ;
        if (*(parameters + i) != '\0')
            if (!get_number((int32_t *)&step_stop))
            {
                printf("\n                        Invalid number; repeat please.\n");
                continue;
            }
        break;
    }
    //----------------------------------
    while (true)
    {
        printf("\n FROM (step number) : ");
        parameters = card();
        if (parameters == NULL)
        {
            printf("\nRefalAB debugger: no memory or EOF in stdin\n");
            exit(1);
        }
        for (i = 0; *(parameters + i) == ' '; i++)
            ;
        if (*(parameters + i) != '\0')
            if (!get_number((int32_t *)&step_from))
            {
                printf("\n                        Invalid number; repeat please.\n");
                continue;
            }
        break;
    }
    //----------------------------------
    while (true)
    {
        printf("\n TO (step number) : ");
        parameters = card();
        if (parameters == NULL)
        {
            printf("\nRefalAB debugger: no memory or EOF in stdin\n");
            exit(1);
        }
        for (i = 0; *(parameters + i) == ' '; i++)
            ;
        if (*(parameters + i) != '\0')
            if (!get_number((int32_t *)&step_upto))
            {
                printf("\n                        Invalid number; repeat please.\n");
                continue;
            }
        break;
    }
    //----------------------------------
    while (true)
    {
        printf("\n e._=; (y/n) : ");
        parameters = card();
        if (parameters == NULL)
        {
            printf("\nRefalAB debugger: no memory or EOF in stdin\n");
            exit(1);
        }
        for (i = 0; *(parameters + i) == ' '; i++)
            ;
        if (*(parameters + i) != '\0')
            if (!get_yes_no(parameters + i))
            {
                printf("\n                        Answer is \"y/n\"; repeat please.\n");
                continue;
            }
        break;
    }
    printf("\n");
    //  set FROM and TO
    if (!step_from && (step_upto || trace_condition))
        step_from = 1;
    if (!step_upto && step_from)
        step_upto = MAX_STOP;
    //==================================
    //  initialization
    status_table_debugger = debugger_status_table;
    printed_step = 0;
    leading_term_step = 0;
    result_step = 0;
    result_next_dot = NULL;
    result_previous_k = result_next_dot;
    T_DEBUGGER_STATES debugger_state = DBG_NOT_YET;
    while (true)
        switch (debugger_state)
        {
            // station "not yet"
        case DBG_NOT_YET:
            if (status_table->dot == NULL)
            {
                debugger_state = DBG_DONE;
                break;
            }
            if (step_stop < status_table->step)
            {
                debugger_state = DBG_ABEND;
                break;
            }
            get_identifier(status_table);
            if (!ge_all && !current_determination->ge && !current_determination->gt)
            {
                if (current_determination->tr)
                {
                    debugger_state = DBG_TRAP;
                    break;
                }
                one_step(status_table);
                if (status_table->state != 1)
                {
                    debugger_state = DBG_ABEND;
                    break;
                }
                debugger_state = DBG_NOT_YET;
                break;
            }
            // enter into station "is already"
            if ((!ge_all && !current_determination->ge) || current_determination->gt)
                was_ge = false;
            else
            {
                was_ge = true;
                if (!ge_all)
                    print_leading_term();
            }
            //  cut
            current_step_ge = current_step;
            previous_k_ge = previous_k;
            next_dot_ge = next_dot;
            if (k->info.code == NULL)
                dot_ge = NULL;
            else
            {
                dot_ge = k->info.codep;
                k->info.code = NULL;
            }
            debugger_state = DBG_ALREADY;
            break;
        // "is already" station
        case DBG_ALREADY:
            if (current_determination->le || current_determination->lt)
            {
                //  "isn't already"
                if (current_determination->lt)
                    was_le = false;
                else
                {
                    was_le = true;
                    print_leading_term();
                }
                //   cut
                current_step_le = current_step;
                previous_k_le = previous_k;
                next_dot_le = next_dot;
                if (k->info.code == NULL)
                    dot_le = NULL;
                else
                {
                    dot_le = k->info.codep;
                    k->info.code = NULL;
                }
                // compute call entirely
                bool next_state = false;
                while (status_table->dot != NULL)
                {
                    get_identifier(status_table);
                    if (current_determination->tr)
                    {
                        debugger_state = DBG_TRAP;
                        next_state = true;
                        break;
                    }
                    one_step(status_table);
                    if (step_stop < status_table->step)
                    {
                        debugger_state = DBG_ABEND;
                        next_state = true;
                        break;
                    }
                    current_step = status_table->step + 1;
                    if (status_table->state != 1)
                    {
                        debugger_state = DBG_ABEND;
                        next_state = true;
                        break;
                    }
                }
                if (next_state)
                    break;
                //  joint
                current_step = status_table->step;
                status_table->dot = dot_le;
                if (was_le)
                    print_final_result(current_step_le, previous_k_le, next_dot_le);
            } // for label ALREADY
            else
            { // step in station "is already"
                if (step_stop < status_table->step)
                {
                    debugger_state = DBG_ABEND;
                    break;
                }
                if ((!eq_all && !current_determination->eq) || current_determination->ne)
                    was_eq = false;
                else
                {
                    was_eq = true;
                    print_leading_term();
                }
                if (current_determination->tr)
                {
                    debugger_state = DBG_TRAP;
                    break;
                }
                one_step(status_table);
                if (status_table->state != 1)
                {
                    debugger_state = DBG_ABEND;
                    break;
                }
                if (was_eq)
                    print_immediate_result();
            }
            if (status_table->dot != NULL)
            {
                get_identifier(status_table);
                debugger_state = DBG_ALREADY;
                break;
            }
            //  joint
            status_table->dot = dot_ge;
            if (!ge_all && was_ge)
                print_final_result(current_step_ge, previous_k_ge, next_dot_ge);
            debugger_state = DBG_NOT_YET;
            break;
        case DBG_DONE:
            printf("Concretization is executed\n");
            debugger_state = DBG_EOJ;
            break;
        case DBG_TRAP:
            printf("Function name trap\n");
            debugger_state = DBG_ABEND1;
            break;
        case DBG_ABEND:
            switch (status_table->state)
            {
            case 1:
                printf("Stop on step number\n");
                break;
            case 2:
                printf("Recognition impossible\n");
                break;
            case 3:
                printf("Free memory exhausted\n");
            }
            get_identifier(status_table);
            debugger_state = DBG_ABEND1;
            break;
        case DBG_ABEND1:
            printf("Leading functional term:\n");
            print_expression_m("     ", previous_k, next_dot, true);
            debugger_state = DBG_EOJ;
            break;
        case DBG_EOJ:
            if (garbage_collection_number != 0)
                printf("Garbage collection number = %" PRIu32 "\n", garbage_collection_number);
            print_status_table(status_table, true);
            delete_status_table(status_table);
            refal_terminate_memory();
            exit(0);
            return;
        }
}

// The debugger for a process that was started by Try. It follows the same trace rules as the main one
// but keeps the state of the trace of the outer process, which is saved and restored around the call.
static void debugger_status_table(T_STATUS_TABLE *status_table)
{
    T_LINKCB *save_previous_k = previous_k;
    T_LINKCB *save_next_dot = next_dot;
    T_LINKCB *save_k = k;
    const T_LINKCB *save_next_k = next_k;
    uint32_t save_result_step = result_step;
    const T_LINKCB *save_result_previous_k = result_previous_k;
    const T_LINKCB *save_result_next_dot = result_next_dot;
    T_STATUS_TABLE_DEBUGGER_STATES status_table_debugger_state = DB_NOT_YET;
    while (true)
        switch (status_table_debugger_state)
        {
        case DB_NOT_YET:
            if (status_table->dot == NULL)
            {
                status_table_debugger_state = DB_DO;
                break;
            }
            if (step_stop < status_table->step)
            {
                status_table_debugger_state = DB_ABEND;
                break;
            }
            get_identifier(status_table);
            if (!ge_all && !current_determination->ge && !current_determination->gt)
            {
                if (current_determination->tr)
                {
                    status_table_debugger_state = DB_TRAP;
                    break;
                }
                one_step(status_table);
                if (status_table->state != 1)
                {
                    status_table_debugger_state = DB_AB;
                    break;
                }
                status_table_debugger_state = DB_NOT_YET;
                break;
            }
            // enter into station "is already"
            if ((!ge_all && !current_determination->ge) || current_determination->gt)
                was_ge = false;
            else
            {
                was_ge = true;
                if (!ge_all)
                    print_leading_term();
            }
            //  cut
            current_step_ge = current_step;
            previous_k_ge = previous_k;
            next_dot_ge = next_dot;
            if (k->info.code == NULL)
                dot_ge = NULL;
            else
            {
                dot_ge = k->info.codep;
                k->info.code = NULL;
            }
            status_table_debugger_state = DB_ALREADY;
            break;
        // "is already" station
        case DB_ALREADY:
            if (current_determination->le || current_determination->lt)
            {
                //  "isn't already"
                if (current_determination->lt)
                    was_le = false;
                else
                {
                    was_le = true;
                    print_leading_term();
                }
                //   cut
                current_step_le = current_step;
                previous_k_le = previous_k;
                next_dot_le = next_dot;
                if (k->info.code == NULL)
                    dot_le = NULL;
                else
                {
                    dot_le = k->info.codep;
                    k->info.code = NULL;
                }
                // compute call entirely
                bool next_state = false;
                while (status_table->dot != NULL)
                {
                    get_identifier(status_table);
                    if (current_determination->tr)
                    {
                        status_table_debugger_state = DB_TRAP;
                        next_state = true;
                        break;
                    }
                    one_step(status_table);
                    if (step_stop < status_table->step)
                    {
                        status_table_debugger_state = DB_ABEND;
                        next_state = true;
                        break;
                    }
                    current_step = status_table->step + 1;
                    if (status_table->state != 1)
                    {
                        status_table_debugger_state = DB_AB;
                        next_state = true;
                        break;
                    }
                }
                if (next_state)
                    break;
                //  joint
                current_step = status_table->step;
                status_table->dot = dot_le;
                if (was_le)
                    print_final_result(current_step_le, previous_k_le, next_dot_le);
            } // for label ALREADY
            else
            { // step in station "is already"
                if (step_stop < status_table->step)
                {
                    status_table_debugger_state = DB_ABEND;
                    break;
                }
                if ((!eq_all && !current_determination->eq) || current_determination->ne)
                    was_eq = false;
                else
                {
                    was_eq = true;
                    print_leading_term();
                }
                if (current_determination->tr)
                {
                    status_table_debugger_state = DB_TRAP;
                    break;
                }
                one_step(status_table);
                if (status_table->state != 1)
                {
                    status_table_debugger_state = DB_AB;
                    break;
                }
                if (was_eq)
                    print_immediate_result();
            }
            if (status_table->dot != NULL)
            {
                get_identifier(status_table);
                status_table_debugger_state = DB_ALREADY;
                break;
            }
            //  joint
            status_table->dot = dot_ge;
            if (!ge_all && was_ge)
                print_final_result(current_step_ge, previous_k_ge, next_dot_ge);
            status_table_debugger_state = DB_NOT_YET;
            break;
        case DB_TRAP:
            printf("Function name trap\n");
            status_table_debugger_state = DB_ABEND;
            break;
        case DB_ABEND:
            printf("Leading functional term:\n");
            print_expression_m("     ", previous_k, next_dot, true);
            status_table_debugger_state = DB_EOJ;
            break;
        case DB_EOJ:
            if (garbage_collection_number != 0)
                printf("Garbage collection number = %" PRIu32 "\n", garbage_collection_number);
            print_status_table(status_table, true);
            exit(0);
            return;
        case DB_DO:
        case DB_AB:
            previous_k = save_previous_k;
            next_dot = save_next_dot;
            k = save_k;
            next_k = save_next_k;
            result_step = save_result_step;
            result_previous_k = save_result_previous_k;
            result_next_dot = save_result_next_dot;
            return;
        }
}

//    procedures
// Releases the list of the conditions.
static void init_determinations_flags(void)
{
    for (T_DETERMINATION *determination = last_determination; determination != NULL;)
    {
        free(determination->identifier);
        T_DETERMINATION *temp_determination = determination;
        determination = determination->next;
        free(temp_determination);
    }
    last_determination = NULL;
    return;
}

// Executes one step of the process. In the mode e._=; a failed match is not fatal:
// the leading term is deleted and the run goes on.
static void one_step(T_STATUS_TABLE *status_table)
{
    status_table->stop = status_table->step + 1;
    while (true)
    {
        refal_run(status_table);
        if (status_table->state != 3)
            break;
        if (refal.dynamic_boxes != NULL)
            garbage_collection_number++;
        if (more_free_memory())
            continue;
        break;
    }
#if defined REFALAB_DEBUG
    print_memory_state();
#endif
    if (e_empty && status_table->state == 2)
    {
        print_step();
        if (leading_term_step != current_step)
        {
            leading_term_step = current_step;
            print_expression_m("       Leading term : ", previous_k, next_dot, true);
        }
        printf("*** Recognition impossible\n");
        printf("*** Change leading term by empty term and continue ***\n");
        status_table->dot = k->info.codep;
        insert_to_free_memory(previous_k, next_dot);
        status_table->state = 1;
        status_table->step++;
    };
    return;
}

// Prints the number of the step.
static inline void print_step(void)
{
    if (current_step != printed_step)
    {
        printf("***** Step %" PRIu32 "\n", current_step);
        printed_step = current_step;
    }
    return;
}

// Prints the leading term of the step.
static inline void print_leading_term(void)
{
    if (current_step > step_upto || current_step < step_from)
        return;
    if (leading_term_step != current_step)
    {
        leading_term_step = current_step;
        if (result_step != current_step - 1 || result_previous_k != previous_k ||
            result_next_dot != next_dot)
        {
            print_step();
            print_expression_m("      Leading term : ", previous_k, next_dot, true);
        }
    }
    return;
}

// Prints the result of the step (the immediate replacement).
static inline void print_immediate_result(void)
{
    if (current_step > step_upto || current_step < step_from)
        return;
    print_step();
    print_expression_m("      Result : ", previous_k, next_dot, true);
    result_step = current_step;
    result_previous_k = previous_k;
    result_next_dot = next_dot;
    return;
}

// Prints the final result of a call: the expression that is left when all the calls inside
// are computed, with the step where the computation of the call ended.
static void print_final_result(uint32_t x_step, const T_LINKCB *x_previous_k, const T_LINKCB *x_next_dot)
{
    if (current_step > step_upto || current_step < step_from)
        return;
    print_step();
    if (current_step == result_step && result_previous_k == x_previous_k &&
        result_next_dot == x_next_dot)
    {
        if (x_step == current_step)
            return;
        printf("----- This is result of call on step %" PRIu32 "\n", x_step);
    }
    else
    {
        if (x_step == current_step)
        {
            print_immediate_result();
            return;
        }
        printf("----- Result of call on step %" PRIu32 " :\n", x_step);
        print_expression_m("     ", x_previous_k, x_next_dot, true);
        result_step = current_step;
        result_previous_k = x_previous_k;
        result_next_dot = x_next_dot;
    }
    return;
}

// Gets the name of the leading function of the next step and finds its conditions.
// The name of a reference is '%'; a function without conditions gets dummy_determination.
static void get_identifier(const T_STATUS_TABLE *status_table)
{
    current_step = status_table->step + 1;
    k = status_table->dot->info.codep;
    previous_k = k->previous;
    next_dot = status_table->dot->next;
    next_k = k->next;
    if (next_k->tag != TAGF)
    {
        identifier[0] = '%';
        identifier[1] = '\0';
    }
    else
    {
        const uint8_t *label_length = next_k->info.codef - 1;
        const char *label = (char *)label_length - *label_length;
        for (uint8_t i = 0; i < *label_length; i++)
            identifier[i] = (char)toupper((unsigned char)*(label + i));
        identifier[*label_length] = '\0';
    }
    current_determination = last_determination;
    if (strlen(identifier) == 0)
        current_determination = NULL;
    else
        while (current_determination != NULL)
        {
            if (strcmp(identifier, current_determination->identifier) == 0)
                break;
            current_determination = current_determination->next;
        }
    if (current_determination == NULL)
        current_determination = &dummy_determination;
    return;
}

// Reads a line from the standard input into a buffer that grows as needed.
// Returns NULL at the end of the input or when there is no memory.
static char *card(void)
{
    static char *buffer = NULL;
    static size_t buffer_size = 0;
    static size_t buffer_length = 0;
    if (buffer == NULL)
    {
        buffer_size = 128;
        buffer = malloc(buffer_size);
        if (buffer == NULL)
            return NULL;
    }
    buffer_length = 0;
    int symbol = getchar();
    while (symbol != EOF)
    {
        if (buffer_length + 1 == buffer_size)
        {
            size_t new_buffer_size = buffer_size + 128;
            char *new_buffer = realloc(buffer, new_buffer_size);
            if (new_buffer == NULL)
            {
                int temp_errno = errno;
                free(buffer);
                errno = temp_errno;
                buffer = NULL;
                return NULL;
            }
            buffer = new_buffer;
            buffer_size = new_buffer_size;
        }
        if (isspace(symbol) != 0)
            buffer[buffer_length++] = ' ';
        else
            buffer[buffer_length++] = (char)symbol;
        if (symbol == '\n')
            break;
        symbol = getchar();
    }
    buffer[buffer_length] = '\0';
    return buffer_length == 0 ? NULL : buffer;
}

// Takes the next name from the line: it is made upper case and its length and the length of
// the delimiters (blanks and commas) after it are measured.
static void get_parameter(void)
{
    for (parameter_length = 0;; parameter_length++)
    {
        *(parameter + parameter_length) = (char)toupper((unsigned char)*(parameter + parameter_length));
        if (*(parameter + parameter_length) == '\0' || *(parameter + parameter_length) == ' ' || *(parameter + parameter_length) == ',')
            break;
    }
    for (parameter_delimiters = 0; *(parameter + parameter_length + parameter_delimiters) == ' ' || *(parameter + parameter_length + parameter_delimiters) == ','; parameter_delimiters++)
        ;
    return;
}

// Finds the name of the parameter in the list of the conditions or adds it with no condition set.
static bool get_determination(void)
{
    current_determination = last_determination;
    while (current_determination != NULL)
    {
        if (strncmp(current_determination->identifier, parameter, parameter_length) == 0)
            if (*(current_determination->identifier + parameter_length) == '\0')
                return true;
        current_determination = current_determination->next;
    }
    bool no_memory = false;
    current_determination = (T_DETERMINATION *)malloc(sizeof(T_DETERMINATION));
    if (current_determination == NULL)
        no_memory = true;
    else
    {
        current_determination->identifier = malloc(parameter_length + 1);
        if (current_determination->identifier == NULL)
            no_memory = true;
    }
    if (no_memory)
    {
        printf("\nRefalAB debugger: no memory\n");
        exit(1);
        return false;
    }
    strncpy(current_determination->identifier, parameter, parameter_length);
    *(current_determination->identifier + parameter_length) = '\0';
    current_determination->next = last_determination;
    last_determination = current_determination;
    current_determination->ge = false;
    current_determination->gt = false;
    current_determination->eq = false;
    current_determination->ne = false;
    current_determination->le = false;
    current_determination->lt = false;
    current_determination->tr = false;
    return true;
}

// Reads a step number (1..MAX_STOP) from the line; false for anything else.
static bool get_number(int32_t *number)
{
    char *end_parameters;
    errno = 0;
    long int value = strtol(parameters, &end_parameters, 10);
    if (errno == ERANGE || value < 1 || value > MAX_STOP)
        return false;
    while (*end_parameters != '\0')
    {
        if (*end_parameters != ' ')
            return false;
        end_parameters++;
    }
    *number = (int32_t)value;
    return true;
}

// Checks the answer y or n; y turns the mode e._=; on.
static bool get_yes_no(const char *answer)
{
    if (*answer != 'y' && *answer != 'n')
        return false;
    const char *answer_end = answer + 1;
    while (*answer_end != '\0')
    {
        if (*answer_end != ' ')
            return false;
        answer_end++;
    }
    if (*answer == 'y')
        e_empty = true;
    return true;
}

//----------  end of file debugger_interface.c  ----------
