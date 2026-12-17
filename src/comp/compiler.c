// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-17
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file compiler.c  ----------
//      The main file of RefalAB compiler
//---------------------------------------

#define _POSIX_C_SOURCE 199309L
#if defined REFALAB_APPLE
#define _DARWIN_C_SOURCE // Apple: with only _POSIX_C_SOURCE clock_gettime is not declared
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>
#if defined REFALAB_POSIX || defined REFALAB_APPLE
#include <sys/wait.h>
#endif
#include "refalab.h"
#include "compiler.h"
#include "print_errors.h"
#include "macrocode.h"
#include "generate_operators.h"
#include "identifiers.h"
#include "compile_sentence.h"
#include "specifier_pool.h"
#include "compile_output.h"
#include "function_pool.h"

#ifndef CLANG_VERSION
#define CLANG_VERSION "unknown"
#endif

#ifndef CLANG_TARGET_TRIPLE
#define CLANG_TARGET_TRIPLE "unknown-target"
#endif

#ifndef CLANG_THREAD_MODEL
#define CLANG_THREAD_MODEL "unknown"
#endif

#define PRINT_ERROR_008 \
    print_error_string(8, "Unexpected end of module")

#define PRINT_ERROR_100(symbol) \
    print_error_string_symbol(100, "Illegal symbol", symbol)

#define PRINT_ERROR_130 \
    print_error_string(130, "Invalid directive format")

#define PRINT_ERROR_210 \
    print_error_string(210, "Range: invalid character syntax")

#define PRINT_ERROR_212 \
    print_error_string(212, "Range: mixed types (character and number)")

// Codes of the specifier terms written into the module image
// (they correspond to the SP_* codes of specifier_pool.c).
#define ns_b 0006
#define ns_cll 0000
#define ns_d 0013
#define ns_f 0007
#define ns_l 0014
#define ns_n 0010
#define ns_ng 0002
#define ns_ngw 0003
#define ns_o 0012
#define ns_r 0011
#define ns_rc 0016
#define ns_rn 0015
#define ns_s 0005
#define ns_sc 0004
#define ns_w 0001

#if defined REFALAB_POSIX
#define MAX_PATHFILENAME 4096
#elif defined REFALAB_APPLE
#define MAX_PATHFILENAME 1024
#else
#define MAX_PATHFILENAME 260
#endif

// States of the module compilation in main: START_OF_MODULE reads the START directive,
// NEXT_STM/KEYS process the directives one by one up to END, then the module is finished
// (END_STATEMENT) and the program ends (END_OF_SYSIN).
typedef enum module_states
{
    START_OF_MODULE,
    NEXT_STM,
    KEYS,
    END_IS_MISSING,
    END_STATEMENT,
    END_OF_SYSIN
} T_MODULE_STATES;

// States of the scanner of a sentence element (scan_sentence_element).
typedef enum scanner_states
{
    STATE0,
    SCNERR,
    SCNSC,
    EGO,
    SCNBN,
    SCNL,
    SCNR,
    SCNS,
    SCNW,
    SCNVV,
    SCNE,
    SCNV,
    SCNVD,
    SCNVI,
    SCNKK,
    SCNP,
    SCNEOL,
    SCNEOS,
    SCNA,
    STATE1,
    SCNCHR,
    STATE2,
    STATE3,
    FSCN,
    NSCN,
    RSCN,
    OSCN,
    DSCN,
    LSCN,
    SABBR,
    OSH101,
    OSH102,
    OSH103,
    OSH115,
    SOSH203,
    SOSH204,
    SCNGCR,
    SCNRET
} T_SCANNER_STATES;

// States of the specifier compiler (compile_specifer, compile_range).
typedef enum specifier_states
{
    SPCBLO,
    SPCPRC,
    SPCFF,
    SPCL,
    SPCR,
    SPCR1,
    SPCR2,
    SPCR3,
    SPCESC,
    SPCSP,
    SPCA,
    SPCA1,
    SPCRG,
    SPCES,
    SPCEB,
    SPCEW,
    SPCEF,
    SPCEN,
    SPCER,
    SPCEO,
    SPCEL,
    SPCED,
    SPCGC,
    OSH200,
    OSH202,
    OSH203,
    OSH204,
    OSH205,
    OSH206,
    OSH208
} T_SPECIFIER_STATES;

typedef struct timespec T_TIMESPEC;

// Global tables shared with the other modules of the compiler (see compiler.h).
T_OPTIONS options;

T_SCANNER scanner;

T_SENTENCE_ELEMENT current_sentence_element;

// The source listing file (NULL when the listing is off), the terminal and the LLVM IR output.
FILE *refalab_source_listing, *terminal;
FILE *llvm_source; // for llvm

// True while the source is scanned ahead: nothing is printed to the listing then.
bool suppress_listing = false;

// Flags of the compiler: an error was found in a module; the matching direction of the sentence
// (left to right or reverse); the state of the scanner (inside a chain of characters,
// after '<', inside a long number); the sentence is being scanned in the left part; the end
// of the source.
static struct
{
    bool was_error;
    bool compile_direction;  // L,R - flag
    bool scanner_station;    // scanner station - in(1),out(0) literal chain
    bool scanner_station_k;  // scanner station k - id(1),any(0) after k
    bool scanner_big_number; // scanner big number - has more macro digits
    bool left_part_sentence; // left part sentence flag
    bool end_refalab_source; // "refalab_source" end flag
} flags;

// The source text is loaded into memory and scanned there by the cursor (an offset).
static FILE *refalab_source;               // refalab source
static char *refalab_source_buffer = NULL; // refalab source buffer
static size_t refalab_source_size = 0;     // refalab source size
static size_t refalab_source_cursor = 0;   // refalab source cursor
// Errors found in the current module; with errors no output is produced.
static uint32_t errors_count;
// The keyword of the current directive (after '$').
static char statement_key[8];
static size_t module_length; // module length
// Start of the compilation, for the elapsed time report.
static T_TIMESPEC time_begin;

// Buffers for the scanning of long numbers: the decimal digits and the macrodigits
// that they are converted to.
// for big numbers
static char *big_number_digits = NULL; // digits buffer
static size_t big_number_digits_capacity = 0;
static uint32_t *big_number_buffer = NULL; // macrodigits buffer
static size_t big_number_buffer_capacity = 0;
static size_t big_number_count = 0;
static size_t big_number_index = 0;

static void quote_argument(char *destination, const char *source);
static void load_refalab_source_to_memory(void);
static void get_statement_key(bool is_func);
static void blanks_out(void);
static void handle_identifiers_extern(void (*handler)(const char *, uint8_t, size_t, const char *, uint8_t, size_t));
static void handle_identifiers(void (*handler)(const char *, uint8_t, size_t));
static void equ(void);
static void func(void);
static void specifier(void);
static void print_conclusion(void);
static void print_card_refalab_source_listing(void);
static void generate_specifier(uint8_t n);
static bool compile_specifer(char tail);
static bool compile_range(void);
static char get_char_object(void);
static bool get_macrodigit(T_LINKTI *code);
static bool get_identifier(char *identifier, uint8_t *identifier_length);
static bool get_identifier_extern(char *identifier, uint8_t *identifier_length);
static bool get_multiple_symbol(T_LINKTI *code, char *identifier, uint8_t *identifier_length);

// Primitives of the source reading. get_current_char returns the character under the
// cursor ('\0' and the end flag at the end of the text); next_char moves on and prints
// the finished line to the listing; previous_char steps back; seek_char skips to a character.
static inline char get_current_char(void)
{
    if (refalab_source_buffer == NULL || refalab_source_cursor >= refalab_source_size)
    {
        flags.end_refalab_source = true;
        return '\0';
    }
    return *(refalab_source_buffer + refalab_source_cursor);
}

static inline void next_char(void)
{
    bool new_line = false;
    if (refalab_source_buffer != NULL && refalab_source_cursor < refalab_source_size && *(refalab_source_buffer + refalab_source_cursor) == '\n')
        new_line = true;
    if (refalab_source_cursor < refalab_source_size)
        refalab_source_cursor++;
    if (refalab_source_cursor >= refalab_source_size)
        flags.end_refalab_source = true;
    if (new_line)
        print_card_refalab_source_listing();
}

static inline void previous_char(void)
{
    if (refalab_source_cursor > refalab_source_size)
        refalab_source_cursor = refalab_source_size;
    if (refalab_source_cursor != 0)
        refalab_source_cursor--;
    if (refalab_source_cursor < refalab_source_size && refalab_source_size > 0)
        flags.end_refalab_source = false;
    else
        flags.end_refalab_source = true;
    return;
}

static inline void seek_char(char seek)
{
    while (get_current_char() != seek && !flags.end_refalab_source)
        next_char();
}

// Start and end of the time measurement.
static inline void SET_time(void)
{
    clock_gettime(CLOCK_MONOTONIC, &time_begin);
    return;
}

static inline void GET_time(void)
{
    T_TIMESPEC time_end;
    clock_gettime(CLOCK_MONOTONIC, &time_end);
    long int nanoseconds = time_end.tv_nsec - time_begin.tv_nsec;
    long long int seconds = (long long int)difftime(time_end.tv_sec, time_begin.tv_sec);
    if (nanoseconds < 0)
    {
        nanoseconds += 1000000000;
        seconds--;
    }
    long long int minutes = seconds / 60;
    seconds %= 60;
    char string_time[64];
    sprintf(string_time, "%02lld:%02lld.%09ld", minutes, seconds, nanoseconds);
    printf("                       elapsed time      = %s\n", string_time);
    return;
}

// The compiler. Usage: refalabc source_file [options]; the source is source_file.ref.
// Options: -nn - no function names, -ns - no source listing, -fn - full names,
// -ll - only the LLVM module, -l,[options] - options for clang.
// Output: source_file.lst (listing), source_file.ll (LLVM IR) and, unless -ll is given,
// the object file made by clang. The exit code is 0 on success, 1 on a compilation
// error and 8 on a file error.
// The module is processed by the state machine below; every directive is dispatched
// by its keyword.
int main(int argc, char *argv[])
{
    terminal = NULL;
    scanner.module_number = 0;
    printf("\n");
    // Aleksandr Bocharov   // compiler version
    printf("RefalAB Version 2.3-dev 20261217 (c) Aleksandr Bocharov\n");
    printf("https://github.com/Aleksandr3Bocharov/refalab\n");
    printf("Compiled with clang version: %s\n", CLANG_VERSION);
    printf("Target: %s\n", CLANG_TARGET_TRIPLE);
    printf("Thread model: %s", CLANG_THREAD_MODEL);
    printf("\n");
    if (argc < 2)
    {
#if defined REFALAB_DEBUG
        const char *compiler_name = "refalabc_dbg";
#else
        const char *compiler_name = "refalabc";
#endif
        printf("\nSyntax: %s source_file [option ... option]", compiler_name);
        printf("\nOptions:");
        printf("\n   -nn  No function names");
        printf("\n   -ns  No source listing");
        printf("\n   -fn  Full names");
        printf("\n   -ll  LLVM module");
        printf("\n   -l,[options] LLVM options");
        printf("\n\n");
        exit(1);
    };
    if (strlen(argv[1]) > MAX_PATHFILENAME - 4)
    {
        printf("\nSource file name too long\n");
        exit(1);
    }
    char filename[MAX_PATHFILENAME + 1];
    strcpy(filename, argv[1]);
    strcat(filename, ".ref");
    printf("\n%s:\n", filename);
    refalab_source = fopen(filename, Rbin);
    if (refalab_source == NULL)
    {
        printf("Can't open %s\n", filename);
        exit(1);
    };
    terminal = stdout;
    refalab_source_listing = NULL;
    SET_time();
    options.source_listing = true;
    options.full_name = false;
    options.names = true;
    options.llvm_source_only = false;
    options.llvm_options[0] = '\0';
    options.llvm_options[8191] = '\0';
    for (int j = 2; j < argc; ++j)
        if (strcmp(argv[j], "-nn") == 0)
            options.names = false;
        else if (strcmp(argv[j], "-ns") == 0)
            options.source_listing = false;
        else if (strcmp(argv[j], "-fn") == 0)
            options.full_name = true;
        else if (strcmp(argv[j], "-ll") == 0)
            options.llvm_source_only = true;
        else if (strncmp(argv[j], "-l,", 3) == 0)
            strncpy(options.llvm_options, &argv[j][3], 8191);
        else
        {
            printf("Unknown option: %s\n", argv[j]);
            printf("Options may be: -nn, -ns, -fn, -ll, -l,[options]\n");
            exit(1);
        }
    if (options.source_listing)
    {
        strcpy(filename, argv[1]);
        strcat(filename, ".lst");
        refalab_source_listing = fopen(filename, "w");
        if (refalab_source_listing == NULL)
        {
            printf("Can't open %s\n", filename);
            exit(8);
        }
    }
    strcpy(filename, argv[1]);
    strcat(filename, ".ll");
    llvm_source = fopen(filename, "w");
    if (llvm_source == NULL)
    {
        printf("Can't open %s\n", filename);
        exit(8);
    }
    flags.was_error = false;
    T_MODULE_STATES module_state = START_OF_MODULE;
    while (true)
        switch (module_state)
        {
        // Start of a module: the pools are initialised, the source is loaded and the START
        // directive with the name of the module is read.
        case START_OF_MODULE:
            errors_count = 0;
            scanner.module_number++;
            flags.end_refalab_source = false;
            module_length = 0;
            specifier_pool_init();
            function_pool_init();
            compile_output_init();
            // "start" - directive work
            load_refalab_source_to_memory();
            if (flags.end_refalab_source)
            {
                module_state = END_OF_SYSIN;
                break;
            }
            get_statement_key(false);
            module_init();
            if (strcmp(statement_key, "START") != 0)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                print_error_string(1, "START-directive missing");
                scanner.module_name_length = 0;
                macrocode_start();
                module_state = KEYS;
                break;
            }
            blanks_out();
            char module_name[MAX_IDENTIFIER_LENGTH];
            uint8_t module_name_length;
            if (get_identifier(module_name, &module_name_length))
            {
                memcpy(scanner.module_name, module_name, module_name_length);
                scanner.module_name_length = module_name_length;
            }
            else
                scanner.module_name_length = 0;
#if defined REFALAB_DEBUG
            fprintf(stderr, "compiler: module %u start, name=%.*s, source size=%zu bytes\n", (unsigned)scanner.module_number, scanner.module_name_length, scanner.module_name, refalab_source_size);
#endif
            macrocode_start();
            blanks_out();
            if (get_current_char() == ';')
                next_char();
            else
            {
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_130;
                seek_char(';');
                if (get_current_char() == ';')
                    next_char();
            }
            if (!flags.end_refalab_source)
            {
                module_state = NEXT_STM;
                break;
            }
            module_state = END_IS_MISSING;
            break;
        // Reads the key of the next directive.
        case NEXT_STM:
            // read of next sentence
            get_statement_key(false);
            module_state = KEYS;
            break;
        // Dispatch by the keyword: START (a second one is an error), END, ENTRY, EXTERN, EMPTY, SWAP,
        // SPEC, EQU and FUNC. FUNC is followed by a name and a body in braces or ';' (an empty function).
        case KEYS:
#if defined REFALAB_DEBUG
            {
                size_t line, column;
                get_location(&line, &column, refalab_source_cursor);
                fprintf(stderr, "compiler: directive $%s, line=%zu column=%zu\n", statement_key, line, column);
            }
#endif
            if (strcmp(statement_key, "START") == 0)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                print_error_string(2, "Too many START-directive");
                blanks_out();
                get_identifier(module_name, &module_name_length);
                blanks_out();
                if (get_current_char() == ';')
                    next_char();
                else
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    PRINT_ERROR_130;
                    seek_char(';');
                    if (get_current_char() == ';')
                        next_char();
                }
            }
            else if (strcmp(statement_key, "END") == 0)
            {
                blanks_out();
                if (get_current_char() == '.')
                {
                    next_char();
                    blanks_out();
                    if (get_current_char() != '\0')
                    {
                        scanner.last_error_cursor = refalab_source_cursor;
                        PRINT_ERROR_008;
                    }
                }
                else
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    PRINT_ERROR_130;
                    seek_char('.');
                    if (get_current_char() == '.')
                    {
                        next_char();
                        blanks_out();
                        if (get_current_char() != '\0')
                        {
                            scanner.last_error_cursor = refalab_source_cursor;
                            PRINT_ERROR_008;
                        }
                    }
                }
                module_state = END_STATEMENT;
                break;
            }
            else if (strcmp(statement_key, "ENTRY") == 0)
                handle_identifiers_extern(set_entry);
            else if (strcmp(statement_key, "EXTERN") == 0)
                handle_identifiers_extern(set_extrn);
            else if (strcmp(statement_key, "EMPTY") == 0)
                handle_identifiers(set_empty);
            else if (strcmp(statement_key, "SWAP") == 0)
                handle_identifiers(set_swap);
            else if (strcmp(statement_key, "SPEC") == 0)
                specifier();
            else if (strcmp(statement_key, "EQU") == 0)
                equ();
            else if (strcmp(statement_key, "FUNC") == 0)
            {
                blanks_out();
                bool error130 = false;
                scanner.label_cursor_number = refalab_source_cursor;
                if (!get_identifier(scanner.label_name, &scanner.label_name_length))
                    error130 = true;
                else
                {
#if defined REFALAB_DEBUG
                    fprintf(stderr, "compiler: function %.*s\n", scanner.label_name_length, scanner.label_name);
#endif
                    blanks_out();
                    const char current_char = get_current_char();
                    if (current_char == ';')
                    {
                        set_empty(scanner.label_name, scanner.label_name_length, scanner.label_cursor_number);
                        next_char();
                    }
                    else if (current_char == '{')
                    {
                        next_char();
                        blanks_out();
                        if (get_current_char() == '}')
                        {
                            set_empty(scanner.label_name, scanner.label_name_length, scanner.label_cursor_number);
                            next_char();
                        }
                        else
                            func();
                    }
                    else
                        error130 = true;
                }
                if (error130)
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    PRINT_ERROR_130;
                    seek_char(';');
                    if (get_current_char() == ';')
                        next_char();
                }
            }
            else
            {
                if (strlen(statement_key) != 0)
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    print_error_string(9, "Unknown directive");
                }
                seek_char(';');
                if (get_current_char() == ';')
                    next_char();
            }
            if (!flags.end_refalab_source)
            {
                module_state = NEXT_STM;
                break;
            }
            module_state = END_IS_MISSING;
            break;
        // The source ended without the END directive.
        case END_IS_MISSING:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(3, "END-directive missing");
            module_state = END_STATEMENT;
            break;
        // End of the module. Without errors the specifiers and the functions are written out
        // and the module image is produced; then everything is released and the result is printed.
        case END_STATEMENT:
#if defined REFALAB_DEBUG
            fprintf(stderr, "compiler: end of module, errors=%d\n", errors_count);
#endif
            if (errors_count == 0)
            {
                specifier_pool_finalize();
                function_pool_finalize();
            }
            module_end();
            if (errors_count != 0)
            {
                flags.was_error = true;
                module_length = 0;
            }
            else
            {
                macrocode_end();
                module_length = macrocode_where();
            }
            specifier_pool_clear();
            compile_output_init();
            function_pool_clear();
            module_terminate();
            print_conclusion();
            module_state = END_OF_SYSIN;
            break;
        // End of the program: files are closed, the empty or erroneous .ll file is removed,
        // otherwise it is compiled to an object file by clang.
        case END_OF_SYSIN:
#if defined REFALAB_DEBUG
            fprintf(stderr, "free(main): refalab_source_buffer=%p\n", (void *)refalab_source_buffer);
#endif
            free(refalab_source_buffer);
            refalab_source_buffer = NULL;
            fclose(refalab_source);
            if (options.source_listing)
                fclose(refalab_source_listing);
            module_length = macrocode_where();
            fclose(llvm_source);
            if (module_length == 0 || flags.was_error)
                unlink(filename);
            else if (!options.llvm_source_only)
            {
                char quoted_filename[4 * MAX_PATHFILENAME + 3];
                quote_argument(quoted_filename, filename);
                char string_llvm[9 + sizeof(quoted_filename) + 1 + 8191 + 1];
                sprintf(string_llvm, "clang -c %s %s", quoted_filename, options.llvm_options);
                int result_as = system(string_llvm);
#if defined REFALAB_POSIX || defined REFALAB_APPLE
                if (WIFEXITED(result_as) != 0)
                    result_as = WEXITSTATUS(result_as);
                else
                    result_as = -1;
#endif
                if (result_as != 0)
                {
                    printf("Error compiling to object file\n");
                    exit(1);
                }
            }
            if (flags.was_error)
                exit(1);
            else
                exit(0);
            return 0;
        }
} // main program  end

// Writes the file name into the command of the shell as one argument: in apostrophes on POSIX and Apple (an apostrophe inside is
// written as '\'' ), in double quotes on Windows (a double quote cannot be in a file name there, a pair of % is written as ^%).
static void quote_argument(char *destination, const char *source)
{
#if defined REFALAB_POSIX || defined REFALAB_APPLE
    *destination++ = '\'';
    for (; *source != '\0'; source++)
        if (*source == '\'')
        {
            memcpy(destination, "'\\''", 4);
            destination += 4;
        }
        else
            *destination++ = *source;
    *destination++ = '\'';
#else
    const char *first_percent = strchr(source, '%');
    bool may_expand = first_percent != NULL && strchr(first_percent + 1, '%') != NULL;
    *destination++ = '"';
    for (; *source != '\0'; source++)
        if (*source == '%' && may_expand)
        {
            // cmd.exe expands %name% even in double quotes: with two or more signs % each is written outside as ^%.
            memcpy(destination, "\"^%\"", 4);
            destination += 4;
        }
        else
            *destination++ = *source;
    *destination++ = '"';
#endif
    *destination = '\0';
}

// Reads the whole source file into memory, dropping the '\r' of the '\r\n' line ends.
static void load_refalab_source_to_memory(void)
{
    if (refalab_source_buffer != NULL)
    {
#if defined REFALAB_DEBUG
        fprintf(stderr, "free(load_refalab_source_to_memory): refalab_source_buffer=%p\n", (void *)refalab_source_buffer);
#endif
        free(refalab_source_buffer);
        refalab_source_buffer = NULL;
    }
    refalab_source_size = 0;
    refalab_source_cursor = 0;
    fseek(refalab_source, 0, SEEK_END);
    long int file_size = ftell(refalab_source);
    fseek(refalab_source, 0, SEEK_SET);
    if (file_size <= 0)
    {
        flags.end_refalab_source = true;
        return;
    }
    refalab_source_buffer = (char *)malloc(file_size + 1);
    if (refalab_source_buffer == NULL)
        error_no_memory();
#if defined REFALAB_DEBUG
    fprintf(stderr, "malloc(load_refalab_source_to_memory): refalab_source_buffer=%p\n", (void *)refalab_source_buffer);
#endif
    size_t read_bytes = fread(refalab_source_buffer, 1, file_size, refalab_source);
    if (read_bytes == 0 && ferror(refalab_source))
    {
#if defined REFALAB_DEBUG
        fprintf(stderr, "free(load_refalab_source_to_memory): refalab_source_buffer=%p\n", (void *)refalab_source_buffer);
#endif
        free(refalab_source_buffer);
        refalab_source_buffer = NULL;
        flags.end_refalab_source = true;
        return;
    }
    *(refalab_source_buffer + read_bytes) = '\0';
    size_t write_index = 0;
    for (size_t read_index = 0; read_index < read_bytes; read_index++)
    {
        if (refalab_source_buffer[read_index] == '\r' && read_index + 1 < read_bytes && refalab_source_buffer[read_index + 1] == '\n')
            continue;
        refalab_source_buffer[write_index++] = refalab_source_buffer[read_index];
    }
    refalab_source_buffer[write_index] = '\0';
    refalab_source_size = write_index;
    if (refalab_source_size == 0)
    {
#if defined REFALAB_DEBUG
        fprintf(stderr, "free(load_refalab_source_to_memory): refalab_source_buffer=%p\n", (void *)refalab_source_buffer);
#endif
        free(refalab_source_buffer);
        refalab_source_buffer = NULL;
        flags.end_refalab_source = true;
    }
    else
    {
        flags.end_refalab_source = false;
        print_card_refalab_source_listing();
    }
    return;
}

// Converts a position in the source text into a line and a column (both from 1).
// A tab counts as one column, UTF-8 continuation bytes and control characters as none.
void get_location(size_t *line, size_t *column, size_t cursor)
{
    size_t current_line = 1;
    size_t current_column = 1;
    if (refalab_source_buffer == NULL || cursor > refalab_source_size)
    {
        if (line != NULL)
            *line = 0;
        if (column != NULL)
            *column = 0;
        return;
    }
    for (size_t i = 0; i < cursor; i++)
    {
        unsigned char symbol = (unsigned char)refalab_source_buffer[i];
        if (symbol == '\n')
        {
            current_line++;
            current_column = 1;
        }
        else if (symbol == '\t')
            current_column++;
        else if ((symbol & 0xC0) == 0x80)
            continue;
        else if (iscntrl(symbol) != 0)
            ;
        else
            current_column++;
    }
    if (line != NULL)
        *line = current_line;
    if (column != NULL)
        *column = current_column;
}

// Reads the key of a directive: '$' and up to 7 letters, upper-cased, into statement_key.
// With is_func a missing '$' is not an error (it is the end of a function body or a sentence).
static void get_statement_key(bool is_func)
{
    statement_key[0] = '\0';
    blanks_out();
    if (get_current_char() != '$')
    {
        if (!is_func)
        {
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(4, "Directive missing");
        }
        return;
    }
    next_char();
    char current_char = get_current_char();
    if (isalpha((unsigned char)current_char) == 0)
    {
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(5, "Directive empty");
        return;
    }
    statement_key[0] = (char)toupper((unsigned char)current_char);
    uint8_t i;
    for (i = 1; i < 7; i++)
    {
        next_char();
        current_char = get_current_char();
        if (isalpha((unsigned char)current_char) == 0)
        {
            statement_key[i] = '\0';
            return;
        }
        statement_key[i] = (char)toupper((unsigned char)current_char);
    }
    statement_key[i] = '\0';
    while (isalpha((unsigned char)get_current_char()) != 0)
        next_char();
    return;
}

// Saving and restoring of the scanner state, used for reading the right part ahead
// (the transplantation search) and then returning to the element that was current.
// A long number being scanned is saved with its macrodigits.
void save_scanner_state(T_SAVE_SCANNER_STATE *state)
{
    state->cursor = refalab_source_cursor;
    state->end_refalab_source = flags.end_refalab_source;
    state->scanner_station = flags.scanner_station;
    state->scanner_station_k = flags.scanner_station_k;
    state->scanner_big_number = flags.scanner_big_number;
    state->left_part_sentence = flags.left_part_sentence;
    state->suppress_listing = suppress_listing;
    state->element = current_sentence_element;
    if (flags.scanner_big_number && big_number_buffer != NULL && big_number_count > 0)
    {
        state->big_number_buffer_copy = (uint32_t *)malloc(big_number_count * sizeof(uint32_t));
        if (state->big_number_buffer_copy != NULL)
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "malloc(save_scanner_state): big_number_buffer_copy=%p\n", (void *)state->big_number_buffer_copy);
#endif
            memcpy(state->big_number_buffer_copy, big_number_buffer, big_number_count * sizeof(uint32_t));
            state->big_number_count = big_number_count;
            state->big_number_index = big_number_index;
        }
        else
            error_no_memory();
    }
    else
    {
        state->big_number_buffer_copy = NULL;
        state->big_number_count = 0;
        state->big_number_index = 0;
    }
}

// Returns the scanner to a saved state.
void restore_scanner_state(const T_SAVE_SCANNER_STATE *state)
{
    refalab_source_cursor = state->cursor;
    flags.end_refalab_source = state->end_refalab_source;
    flags.scanner_station = state->scanner_station;
    flags.scanner_station_k = state->scanner_station_k;
    flags.left_part_sentence = state->left_part_sentence;
    suppress_listing = state->suppress_listing;
    current_sentence_element = state->element;
    if (state->big_number_buffer_copy != NULL && state->big_number_count > 0)
    {
        if (big_number_digits != NULL)
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "free(restore_scanner_state): big_number_digits=%p\n", (void *)big_number_digits);
#endif
            free(big_number_digits);
            big_number_digits = NULL;
        }
        if (big_number_buffer != NULL)
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "free(restore_scanner_state): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
            free(big_number_buffer);
            big_number_buffer = NULL;
        }
        flags.scanner_big_number = true;
        big_number_count = state->big_number_count;
        big_number_index = state->big_number_index;
        big_number_buffer_capacity = big_number_count;
        big_number_buffer = (uint32_t *)malloc(big_number_count * sizeof(uint32_t));
        if (big_number_buffer != NULL)
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "malloc(restore_scanner_state): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
            memcpy(big_number_buffer, state->big_number_buffer_copy, big_number_count * sizeof(uint32_t));
        }
        else
            error_no_memory();
    }
    else
    {
        flags.scanner_big_number = state->scanner_big_number;
        if (!flags.scanner_big_number)
        {
            if (big_number_digits != NULL)
            {
#if defined REFALAB_DEBUG
                fprintf(stderr, "free(restore_scanner_state): big_number_digits=%p\n", (void *)big_number_digits);
#endif
                free(big_number_digits);
                big_number_digits = NULL;
            }
            if (big_number_buffer != NULL)
            {
#if defined REFALAB_DEBUG
                fprintf(stderr, "free(restore_scanner_state): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
                free(big_number_buffer);
                big_number_buffer = NULL;
            }
            big_number_count = 0;
            big_number_index = 0;
            big_number_buffer_capacity = 0;
            big_number_digits_capacity = 0;
        }
    }
}

// Releases the memory of a saved state.
void free_scanner_state(T_SAVE_SCANNER_STATE *state)
{
    if (state->big_number_buffer_copy != NULL)
    {
#if defined REFALAB_DEBUG
        fprintf(stderr, "free(free_scanner_state): big_number_buffer_copy=%p\n", (void *)state->big_number_buffer_copy);
#endif
        free(state->big_number_buffer_copy);
        state->big_number_buffer_copy = NULL;
    }
    state->big_number_count = 0;
    state->big_number_index = 0;
}

// The scanner of the sentence elements. It reads the next element of a sentence into
// current_sentence_element: a symbol (identifier, number, long number #..., character),
// a bracket, a variable (s, w, v, e with an index; in the left part also a type specifier
// after ':'), a call bracket '<' or '>', '=' or ';'.
// The scanner keeps its mode in flags: inside a chain of characters ('...'), after '<'
// (a function name follows) and inside a long number (macrodigits are returned one by one).
// An error gives the element NONE.
void scan_sentence_element(void)
{
    char identifier[MAX_IDENTIFIER_LENGTH];
    uint8_t identifier_length;
    uint8_t specifier_code = 0;
    current_sentence_element.code.tag = TAGO;
    current_sentence_element.code.info.codef = NULL;
    current_sentence_element.v_variable = false;
    current_sentence_element.specifier.tag = TAGO;
    current_sentence_element.specifier.info.codef = NULL;
    T_SCANNER_STATES scanner_state = STATE0;
    if (flags.scanner_station)
        scanner_state = STATE1;
    if (flags.scanner_station_k)
        scanner_state = STATE2;
    if (flags.scanner_big_number)
        scanner_state = STATE3;
    char current_char = get_current_char();
    while (true)
        switch (scanner_state)
        {
        // Between the elements: the first character selects the kind of the element.
        case STATE0:
            // among elements
            blanks_out();
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_char = get_current_char();
            switch (current_char)
            {
            case '_':
            case 'A':
            case 'B':
            case 'C':
            case 'D':
            case 'E':
            case 'F':
            case 'G':
            case 'H':
            case 'I':
            case 'J':
            case 'K':
            case 'L':
            case 'M':
            case 'N':
            case 'O':
            case 'P':
            case 'Q':
            case 'R':
            case 'S':
            case 'T':
            case 'U':
            case 'V':
            case 'W':
            case 'X':
            case 'Y':
            case 'Z':
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                scanner_state = SCNSC;
                break;
            case '#':
                scanner_state = SCNBN;
                break;
            case '(':
                scanner_state = SCNL;
                break;
            case ')':
                scanner_state = SCNR;
                break;
            case 's':
                scanner_state = SCNS;
                break;
            case 'w':
                scanner_state = SCNW;
                break;
            case 'v':
                scanner_state = SCNVV;
                break;
            case 'e':
                scanner_state = SCNE;
                break;
            case '<':
                scanner_state = SCNKK;
                break;
            case '>':
                scanner_state = SCNP;
                break;
            case '=':
                scanner_state = SCNEOL;
                break;
            case ';':
                scanner_state = SCNEOS;
                break;
            case '\'':
                scanner_state = SCNA;
                break;
            case 'f':
                scanner_state = FSCN;
                break;
            case 'n':
                scanner_state = NSCN;
                break;
            case 'r':
                scanner_state = RSCN;
                break;
            case 'o':
                scanner_state = OSCN;
                break;
            case 'd':
                scanner_state = DSCN;
                break;
            case 'l':
                scanner_state = LSCN;
                break;
            default:
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_100(current_char);
                scanner_state = SCNERR;
            }
            break;
        case SCNERR:
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_sentence_element.type = NONE;
            scanner_state = SCNRET;
            break;
        // A symbol: an identifier, a number or a function name.
        case SCNSC:
            if (get_multiple_symbol(&current_sentence_element.code, identifier, &identifier_length))
                scanner_state = EGO;
            else
                scanner_state = SCNERR;
            break;
        case EGO:
            current_sentence_element.type = SC;
            scanner_state = SCNRET;
            break;
        // A long number '#...': digits are collected and converted to macrodigits.
        case SCNBN:
            next_char();
            current_char = get_current_char();
            big_number_digits_capacity = 64;
            big_number_digits = malloc(big_number_digits_capacity);
            if (big_number_digits == NULL)
                error_no_memory();
#if defined REFALAB_DEBUG
            fprintf(stderr, "malloc(scan_sentence_element): big_number_digits=%p\n", (void *)big_number_digits);
#endif
            size_t buffer_size = 0;
            while (isdigit((unsigned char)current_char) != 0)
            {
                if (buffer_size == big_number_digits_capacity)
                {
                    big_number_digits_capacity *= 2;
                    char *new_buffer = realloc(big_number_digits, big_number_digits_capacity);
                    if (new_buffer == NULL)
                        error_no_memory();
                    big_number_digits = new_buffer;
#if defined REFALAB_DEBUG
                    fprintf(stderr, "realloc(scan_sentence_element): big_number_digits=%p\n", (void *)big_number_digits);
#endif
                }
                big_number_digits[buffer_size++] = current_char;
                next_char();
                current_char = get_current_char();
            }
            if (buffer_size == 0)
            {
#if defined REFALAB_DEBUG
                fprintf(stderr, "free(scan_sentence_element): big_number_digits=%p\n", (void *)big_number_digits);
#endif
                free(big_number_digits);
                big_number_digits = NULL;
                scanner_state = OSH115;
                break;
            }
            big_number_buffer_capacity = (buffer_size / 9) + 2;
            big_number_buffer = malloc(big_number_buffer_capacity * sizeof(uint32_t));
            if (big_number_buffer == NULL)
                error_no_memory();
#if defined REFALAB_DEBUG
            fprintf(stderr, "malloc(scan_sentence_element): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
            big_number_count = 0;
            while (buffer_size > 0)
            {
                uint64_t remainder = 0;
                size_t quotient_size = 0;
                for (size_t i = 0; i < buffer_size; i++)
                {
                    uint64_t current = remainder * 10 + (uint64_t)(big_number_digits[i] - '0');
                    uint64_t quotient_digit = current >> 32;
                    remainder = current & 0xFFFFFFFF;
                    if (quotient_size > 0 || quotient_digit > 0)
                        big_number_digits[quotient_size++] = (char)('0' + quotient_digit);
                }
                big_number_buffer[big_number_count++] = (uint32_t)remainder;
                buffer_size = quotient_size;
            }
#if defined REFALAB_DEBUG
            fprintf(stderr, "free(scan_sentence_element): big_number_digits=%p\n", (void *)big_number_digits);
#endif
            free(big_number_digits);
            big_number_digits = NULL;
            for (size_t i = 0; i < big_number_count / 2; i++)
            {
                uint32_t temp = big_number_buffer[i];
                big_number_buffer[i] = big_number_buffer[big_number_count - 1 - i];
                big_number_buffer[big_number_count - 1 - i] = temp;
            }
            big_number_index = 0;
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_sentence_element.code.tag = TAGN;
            current_sentence_element.code.info.codef = NULL;
            current_sentence_element.code.info.coden = big_number_buffer[big_number_index++];
            current_sentence_element.type = SC;
            if (big_number_index < big_number_count)
                flags.scanner_big_number = true;
            else
            {
#if defined REFALAB_DEBUG
                fprintf(stderr, "free(scan_sentence_element): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
                free(big_number_buffer);
                big_number_buffer = NULL;
            }
            scanner_state = SCNRET;
            break;
        case SCNL:
            current_sentence_element.type = LB;
            scanner_state = SCNGCR;
            break;
        case SCNR:
            current_sentence_element.type = RB;
            scanner_state = SCNGCR;
            break;
        case SCNS:
            current_sentence_element.type = S_V;
            scanner_state = SCNV;
            break;
        case SCNW:
            current_sentence_element.type = W_V;
            scanner_state = SCNV;
            break;
        case SCNVV:
            current_sentence_element.v_variable = true;
            scanner_state = SCNE;
            break;
        case SCNE:
            current_sentence_element.type = E_V;
            scanner_state = SCNV;
            break;
        // A variable: the type letter and the '.' and the index follow; in the left part a type
        // specifier may follow after ':' (a name or a specifier in brackets).
        case SCNV:
            next_char();
            current_char = get_current_char();
            if (current_char == '(')
            {
                next_char();
                if (flags.left_part_sentence)
                    specifier_buffer_begin();
                if (compile_specifer(')'))
                {
                    if (flags.left_part_sentence)
                        current_sentence_element.specifier.info.codef = specifier_pool_find_or_create(current_sentence_element.type == S_V);
                    next_char();
                }
                else if (flags.left_part_sentence)
                    specifier_buffer_abort();
            }
            else if (current_char == ':')
            {
                next_char();
                const size_t cursor_number = refalab_source_cursor;
                if (!get_identifier(identifier, &identifier_length))
                {
                    scanner_state = SOSH203;
                    break;
                }
                if (flags.left_part_sentence)
                    current_sentence_element.specifier.info.codef = specifier_reference(identifier, identifier_length, cursor_number, ')');
                if (get_current_char() == ':')
                    next_char();
            }
            scanner_state = SCNVD;
            break;
        case SCNVD:
            if (get_current_char() != '.')
            {
                scanner_state = OSH103;
                break;
            }
            next_char();
            scanner_state = SCNVI;
            break;
        case SCNVI:
            if (!get_identifier(identifier, &identifier_length))
            {
                scanner_state = OSH102;
                break;
            }
            strncpy(current_sentence_element.identifier, identifier, identifier_length);
            current_sentence_element.identifier_length = identifier_length;
            scanner_state = SCNRET;
            break;
        // The sign '<': a function name may follow it directly.
        case SCNKK:
            current_sentence_element.type = K;
            next_char();
            if (isspace((unsigned char)get_current_char()) == 0)
                flags.scanner_station_k = true;
            scanner_state = SCNRET;
            break;
        case SCNP:
            current_sentence_element.type = DOT;
            scanner_state = SCNGCR;
            break;
        // The sign '=' ends the left part.
        case SCNEOL:
            current_sentence_element.type = EQ;
            flags.left_part_sentence = false;
            scanner_state = SCNGCR;
            break;
        // The sign ';' ends the sentence.
        case SCNEOS:
            current_sentence_element.type = END;
            scanner_state = SCNRET;
            break;
        // A left apostrophe starts a chain of characters.
        case SCNA:
            next_char();
            current_char = get_current_char();
            if (current_char == '\n' || current_char == '\0')
            {
                scanner_state = OSH101;
                break;
            }
            if (current_char == '\'')
            {
                scanner_state = SCNCHR;
                break;
            }
            flags.scanner_station = true;
            scanner_state = SCNCHR;
            break;
        // Inside a chain of characters; a doubled apostrophe is one character.
        case STATE1: // within letter chain
            if (current_char == '\n' || current_char == '\0')
            {
                scanner_state = OSH101;
                break;
            }
            if (current_char != '\'')
            {
                scanner_state = SCNCHR;
                break;
            }
            next_char();
            if (get_current_char() == '\'')
            {
                scanner_state = SCNCHR;
                break;
            }
            flags.scanner_station = false;
            scanner_state = STATE0;
            break;
        case SCNCHR:
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_sentence_element.code.tag = TAGO;
            current_sentence_element.code.info.codef = NULL;
            current_sentence_element.code.info.infoc = get_char_object();
            current_sentence_element.type = SC;
            scanner_state = SCNGCR;
            break;
        // After '<': the function name (an identifier) is read, if any.
        case STATE2:
            flags.scanner_station_k = false;
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_sentence_element.code.tag = TAGO;
            current_sentence_element.code.info.codef = NULL;
            const size_t cursor_number = refalab_source_cursor;
            if (get_identifier(identifier, &identifier_length))
            {
                current_sentence_element.code.info.codef = function_reference(identifier, identifier_length, cursor_number);
                current_sentence_element.code.tag = TAGF;
                scanner_state = EGO;
                break;
            }
            scanner.last_error_cursor = refalab_source_cursor;
            PRINT_ERROR_100(get_current_char());
            scanner_state = SCNERR;
            break;
        // Inside a long number: the next macrodigit.
        case STATE3:
            current_sentence_element.cursor_number = refalab_source_cursor;
            current_sentence_element.code.tag = TAGN;
            current_sentence_element.code.info.codef = NULL;
            current_sentence_element.code.info.coden = big_number_buffer[big_number_index++];
            current_sentence_element.type = SC;
            if (big_number_index == big_number_count)
            {
                flags.scanner_big_number = false;
#if defined REFALAB_DEBUG
                fprintf(stderr, "free(scan_sentence_element): big_number_buffer=%p\n", (void *)big_number_buffer);
#endif
                free(big_number_buffer);
                big_number_buffer = NULL;
            }
            scanner_state = SCNRET;
            break;
        case FSCN:
            specifier_code = 0;
            scanner_state = SABBR;
            break;
        case NSCN:
            specifier_code = 1;
            scanner_state = SABBR;
            break;
        case RSCN:
            specifier_code = 2;
            scanner_state = SABBR;
            break;
        case OSCN:
            specifier_code = 3;
            scanner_state = SABBR;
            break;
        case DSCN:
            specifier_code = 4;
            scanner_state = SABBR;
            break;
        case LSCN:
            specifier_code = 5;
            scanner_state = SABBR;
            break;
        // The abbreviations f, n, r, o, d, l: an s-variable with the specifier of the class
        // (function, number, reference, character, digit, letter).
        case SABBR:
            current_sentence_element.type = S_V;
            if (flags.left_part_sentence)
            {
                specifier_buffer_begin();
                specifier_buffer_append_byte(specifier_code + 7);
                specifier_buffer_append_byte(ns_ngw);
                current_sentence_element.specifier.info.codef = specifier_pool_find_or_create(true);
            };
            next_char();
            scanner_state = SCNVD;
            break;
        case OSH101:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(101, "Default of left apostroph");
            scanner_state = SCNERR;
            break;
        case OSH102:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(102, "Sign '.' followed by no upper letter or underscore");
            scanner_state = SCNERR;
            break;
        case OSH103:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(103, "Sign '.' expected");
            scanner_state = SCNERR;
            break;
        case OSH115:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(115, "No digits after #");
            scanner_state = SCNERR;
            break;
        case SOSH203:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(203, "Sign ':' followed by no upper letter or underscore");
            scanner_state = SCNERR;
            break;
        case SOSH204:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(204, "Default last ':' within specifier");
            scanner_state = SCNERR;
            break;
        case SCNGCR:
            next_char();
            scanner_state = SCNRET;
            break;
        // Return from the scanner.
        case SCNRET:
            return;
        }
}

// Outputs a code of a specifier term: into the specifier buffer while a specifier is being
// collected, otherwise straight into the module image. Nothing is generated
// in the right part.
static inline void generate_specifier(uint8_t n)
{
#if defined REFALAB_DEBUG
    fprintf(stderr, "generate_specifier: n=0x%02X left_part=%d collecting=%d\n", n, flags.left_part_sentence, specifier_pool_is_collecting());
#endif
    if (flags.left_part_sentence)
    {
        if (specifier_pool_is_collecting())
            specifier_buffer_append_byte(n);
        else
            macrocode_byte(n);
    }
    return;
}

// Compiles a specifier: a sequence of terms (classes of symbols, given symbols,
// ranges, calls of other specifiers) up to the closing character tail. Terms: the classes s, b, w, f, n, r, o, l, d, a given symbol (an identifier, a number or a quoted
// character), a call of a named specifier ':Name:' and a range '[..]'; a group in parentheses
// is a negation (the next segment of the specifier). Returns false on an error (the codes 2xx).
static bool compile_specifer(char tail)
{ // specifier compiler
    bool negative = false;
    char identifier[MAX_IDENTIFIER_LENGTH];
    uint8_t identifier_length;
    T_LINKTI code;
    T_SPECIFIER_STATES specifier_state = SPCBLO;
    char current_char = get_current_char();
    while (true)
        switch (specifier_state)
        {
        case SPCBLO:
            blanks_out();
            specifier_state = SPCPRC;
            break;
        case SPCPRC:
            current_char = get_current_char();
            switch (current_char)
            {
            case ';':
                specifier_state = SPCFF;
                break;
            case '(':
                specifier_state = SPCL;
                break;
            case ')':
                specifier_state = SPCR;
                break;
            case '[':
                specifier_state = SPCRG;
                break;
            case '_':
            case 'A':
            case 'B':
            case 'C':
            case 'D':
            case 'E':
            case 'F':
            case 'G':
            case 'H':
            case 'I':
            case 'J':
            case 'K':
            case 'L':
            case 'M':
            case 'N':
            case 'O':
            case 'P':
            case 'Q':
            case 'R':
            case 'S':
            case 'T':
            case 'U':
            case 'V':
            case 'W':
            case 'X':
            case 'Y':
            case 'Z':
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                specifier_state = SPCESC;
                break;
            case ':':
                specifier_state = SPCSP;
                break;
            case '\'':
                specifier_state = SPCA;
                break;
            case 's':
                specifier_state = SPCES;
                break;
            case 'b':
                specifier_state = SPCEB;
                break;
            case 'w':
                specifier_state = SPCEW;
                break;
            case 'f':
                specifier_state = SPCEF;
                break;
            case 'n':
                specifier_state = SPCEN;
                break;
            case 'r':
                specifier_state = SPCER;
                break;
            case 'o':
                specifier_state = SPCEO;
                break;
            case 'l':
                specifier_state = SPCEL;
                break;
            case 'd':
                specifier_state = SPCED;
                break;
            default:
                scanner.last_error_cursor = refalab_source_cursor;
                print_error_string_symbol(201, "Within specifier invalid symbol", current_char);
                specifier_state = OSH200;
            }
            break;
        case SPCFF:
            generate_specifier(ns_ngw);
            if (negative)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                print_error_string(207, "Within specifier default ')' ");
            }
            if (tail == ')')
            {
                specifier_state = OSH206;
                break;
            }
            return true;
        case SPCL:
            if (negative)
            {
                specifier_state = OSH202;
                break;
            }
            negative = true;
            generate_specifier(ns_ng);
            specifier_state = SPCGC;
            break;
        case SPCR:
            if (!negative)
            {
                specifier_state = SPCR1;
                break;
            }
            next_char();
            blanks_out();
            current_char = get_current_char();
            if (current_char == '(')
            {
                specifier_state = SPCGC;
                break;
            }
            if (current_char == ')')
            {
                specifier_state = SPCR1;
                break;
            }
            if (current_char == ';')
            {
                specifier_state = SPCR2;
                break;
            }
            negative = false;
            generate_specifier(ns_ng);
            specifier_state = SPCPRC;
            break;
        case SPCR1:
            if (tail == ')')
            {
                specifier_state = SPCR3;
                break;
            }
            specifier_state = OSH208;
            break;
        case SPCR2:
            if (tail != ')')
            {
                specifier_state = SPCR3;
                break;
            }
            specifier_state = OSH206;
            break;
        case SPCR3:
            generate_specifier(ns_ngw);
            return true;
        case SPCESC:
            if (!get_multiple_symbol(&code, identifier, &identifier_length))
            {
                specifier_state = OSH200;
                break;
            }
            generate_specifier(ns_sc);
            if (flags.left_part_sentence)
            {
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_symbol(&code);
                else
                    generate_symbol(&code);
            }
            specifier_state = SPCBLO;
            break;
        case SPCSP:
            next_char();
            const size_t cursor_number = refalab_source_cursor;
            if (!get_identifier(identifier, &identifier_length))
            {
                specifier_state = OSH203;
                break;
            }
            if (tail != ')')
                if (strncmp(scanner.label_name, identifier, identifier_length) == 0 && (identifier_length == MAX_IDENTIFIER_LENGTH || scanner.label_name[identifier_length] == ' '))
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    print_error_string(209, "Specifier is defined through itself");
                }
            T_LABEL *identifier_specifier = specifier_reference(identifier, identifier_length, cursor_number, tail);
            generate_specifier(ns_cll);
            if (flags.left_part_sentence)
            {
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_address(identifier_specifier);
                else
                    macrocode_address(identifier_specifier);
            }
            if (get_current_char() == ':')
            {
                specifier_state = SPCGC;
                break;
            }
            specifier_state = OSH204;
            break;
        case SPCA:
            next_char();
            current_char = get_current_char();
            if (current_char == '\n' || current_char == '\0')
            {
                specifier_state = OSH205;
                break;
            }
            if (current_char != '\'')
            {
                specifier_state = SPCA1;
                break;
            }
            generate_specifier(ns_sc);
            if (flags.left_part_sentence)
            {
                code.tag = TAGO;
                code.info.codef = NULL;
                code.info.infoc = '\'';
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_symbol(&code);
                else
                    generate_symbol(&code);
            }
            specifier_state = SPCGC;
            break;
        case SPCA1:
            generate_specifier(ns_sc);
            if (flags.left_part_sentence)
            {
                code.tag = TAGO;
                code.info.codef = NULL;
                code.info.infoc = get_char_object();
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_symbol(&code);
                else
                    generate_symbol(&code);
            }
            next_char();
            current_char = get_current_char();
            if (current_char == '\n' || current_char == '\0')
            {
                specifier_state = OSH205;
                break;
            }
            if (current_char != '\'')
                break;
            next_char();
            if (get_current_char() == '\'')
                break;
            specifier_state = SPCBLO;
            break;
        case SPCRG:
            if (!compile_range())
                specifier_state = OSH200;
            else
                specifier_state = SPCGC;
            break;
        case SPCES:
            generate_specifier(ns_s);
            specifier_state = SPCGC;
            break;
        case SPCEB:
            generate_specifier(ns_b);
            specifier_state = SPCGC;
            break;
        case SPCEW:
            generate_specifier(ns_w);
            specifier_state = SPCGC;
            break;
        case SPCEF:
            generate_specifier(ns_f);
            specifier_state = SPCGC;
            break;
        case SPCEN:
            generate_specifier(ns_n);
            specifier_state = SPCGC;
            break;
        case SPCER:
            generate_specifier(ns_r);
            specifier_state = SPCGC;
            break;
        case SPCEO:
            generate_specifier(ns_o);
            specifier_state = SPCGC;
            break;
        case SPCEL:
            generate_specifier(ns_l);
            specifier_state = SPCGC;
            break;
        case SPCED:
            generate_specifier(ns_d);
            specifier_state = SPCGC;
            break;
        case SPCGC:
            next_char();
            specifier_state = SPCBLO;
            break;
        case OSH200:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(200, "Specifier is't scaned");
            return false;
        case OSH202:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(202, "Specifier has too many '(' ");
            specifier_state = OSH200;
            break;
        case OSH203:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(203, "Sign ':' followed by no upper letter or underscore within specifier ");
            specifier_state = OSH200;
            break;
        case OSH204:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(204, "Within specifier default last :");
            specifier_state = OSH200;
            break;
        case OSH205:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(205, "Within specifier default last apostroph");
            specifier_state = OSH200;
            break;
        case OSH206:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(206, "Default ')'in the specifier end ");
            specifier_state = OSH200;
            break;
        case OSH208:
            scanner.last_error_cursor = refalab_source_cursor;
            print_error_string(208, "Within specifier too many )");
            specifier_state = OSH200;
        }
}

// Compiles a range of characters or of numbers [first..second]; error 211 if the first
// value is greater than the second.
static bool compile_range(void)
{
    next_char();
    blanks_out();
    bool is_char_range = false;
    bool has_first = false;
    bool has_second = false;
    bool has_dots = false;
    uint32_t first_value = 0;
    uint32_t second_value = 0;
    char current_char = get_current_char();
    // first_value
    if (current_char == '\'')
    {
        is_char_range = true;
        next_char();
        current_char = get_current_char();
        if (current_char == '\'')
        {
            // '' — '
            first_value = '\'';
            next_char();
        }
        else if (current_char == '\n' || current_char == '\0')
        {
            scanner.last_error_cursor = refalab_source_cursor;
            PRINT_ERROR_210;
            return false;
        }
        else
        {
            first_value = (uint8_t)get_char_object();
            next_char();
            if (get_current_char() != '\'')
            {
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_210;
                return false;
            }
            next_char();
        }
        has_first = true;
    }
    else if (isdigit((unsigned char)current_char) != 0)
    {
        T_LINKTI code;
        if (!get_macrodigit(&code))
            return false;
        first_value = code.info.coden;
        has_first = true;
    }
    blanks_out();
    if (get_current_char() == '.' && refalab_source_cursor + 1 < refalab_source_size &&
        *(refalab_source_buffer + refalab_source_cursor + 1) == '.')
    {
        has_dots = true;
        next_char();
        next_char();
        blanks_out();
        current_char = get_current_char();
        // second_value
        if (current_char == '\'')
        {
            if (!is_char_range && has_first)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_212;
                return false;
            }
            is_char_range = true;
            next_char();
            current_char = get_current_char();
            if (current_char == '\'')
            {
                // '' — '
                second_value = '\'';
                next_char();
            }
            else if (current_char == '\n' || current_char == '\0')
            {
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_210;
                return false;
            }
            else
            {
                second_value = (uint8_t)get_char_object();
                next_char();
                if (get_current_char() != '\'')
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    PRINT_ERROR_210;
                    return false;
                }
                next_char();
            }
            has_second = true;
        }
        else if (isdigit((unsigned char)current_char) != 0)
        {
            if (is_char_range && has_first)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                PRINT_ERROR_212;
                return false;
            }
            T_LINKTI code;
            if (!get_macrodigit(&code))
                return false;
            second_value = code.info.coden;
            has_second = true;
        }
    }
    if (!has_dots)
    {
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(215, "Range: '..' expected");
        return false;
    }
    blanks_out();
    if (get_current_char() != ']')
    {
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(213, "Range: expected ']'");
        return false;
    }
    if (!has_first && !has_second)
    {
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(214, "Range: empty range");
        return false;
    }
    if (!has_first)
        first_value = 0;
    if (!has_second)
        second_value = is_char_range ? 255 : MAX_NUMBER;
    if (first_value > second_value)
    {
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(211, "Range: start > end");
        return false;
    }
    if (is_char_range)
    {
        generate_specifier(ns_rc);
        if (flags.left_part_sentence)
        {
            if (specifier_pool_is_collecting())
            {
                specifier_buffer_append_byte((uint8_t)first_value);
                specifier_buffer_append_byte((uint8_t)second_value);
            }
            else
            {
                macrocode_byte((uint8_t)first_value);
                macrocode_byte((uint8_t)second_value);
            }
        }
    }
    else
    {
        generate_specifier(ns_rn);
        if (flags.left_part_sentence)
        {
            const uint8_t *bytes = (const uint8_t *)&first_value;
            for (uint8_t i = 0; i < ZBLL; i++)
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_byte(bytes[i]);
                else
                    macrocode_byte(bytes[i]);
            bytes = (const uint8_t *)&second_value;
            for (uint8_t i = 0; i < ZBLL; i++)
                if (specifier_pool_is_collecting())
                    specifier_buffer_append_byte(bytes[i]);
                else
                    macrocode_byte(bytes[i]);
        }
    }
    return true;
}

// Prints the current source line with its line number to the listing.
static void print_card_refalab_source_listing(void)
{ // writing of card into refalab source listing
    if (refalab_source_listing == NULL || refalab_source_buffer == NULL || suppress_listing)
        return;
    size_t line;
    get_location(&line, NULL, refalab_source_cursor);
    fprintf(refalab_source_listing, "%5zu | ", line);
    size_t start_position = refalab_source_cursor;
    while (start_position > 0 && refalab_source_buffer[start_position - 1] != '\n')
        start_position--;
    size_t current_position = start_position;
    while (current_position < refalab_source_size && refalab_source_buffer[current_position] != '\n' && refalab_source_buffer[current_position] != '\0')
    {
        fputc(refalab_source_buffer[current_position], refalab_source_listing);
        current_position++;
    }
    fputc('\n', refalab_source_listing);
}

// Prints the line with the last error and a caret under the position of the error.
static void print_card_error(FILE *file)
{ // card writing if error
    if (file == NULL || refalab_source_buffer == NULL)
        return;
    size_t start_position = scanner.last_error_cursor;
    while (start_position > 0 && refalab_source_buffer[start_position - 1] != '\n')
        start_position--;
    size_t line;
    get_location(&line, NULL, scanner.last_error_cursor);
    fprintf(file, "%5zu | ", line);
    size_t current_position = start_position;
    while (current_position < refalab_source_size && refalab_source_buffer[current_position] != '\n' && refalab_source_buffer[current_position] != '\0')
    {
        unsigned char symbol = (unsigned char)refalab_source_buffer[current_position];
        if (symbol != '\t' && iscntrl(symbol) != 0)
        {
            current_position++;
            continue;
        }
        fputc(symbol, file);
        current_position++;
    }
    fputc('\n', file);
    fprintf(file, "      | ");
    for (current_position = start_position; current_position < scanner.last_error_cursor; current_position++)
    {
        unsigned char symbol = (unsigned char)refalab_source_buffer[current_position];
        if (symbol == '\t')
            fputc('\t', file);
        else if ((symbol & 0xC0) == 0x80)
            continue;
        else if (iscntrl(symbol) != 0)
            ;
        else
            fputc(' ', file);
    }
    fprintf(file, "^\n");
}

// Directives EMPTY and SWAP: a list of identifiers separated by commas up to ';',
// the handler is called for each of them.
static void handle_identifiers(void (*handler)(const char *, uint8_t, size_t)) // treatment of directives having 'EMPTY' and 'SWAP' type
{
    blanks_out();
    while (true)
    {
        char identifier[MAX_IDENTIFIER_LENGTH];
        uint8_t identifier_length;
        const size_t cursor_number = refalab_source_cursor;
        if (!get_identifier(identifier, &identifier_length))
            break;
        (*handler)(identifier, identifier_length, cursor_number);
        blanks_out();
        const char current_char = get_current_char();
        if (current_char == ';')
        {
            next_char();
            return;
        }
        if (current_char == ',')
        {
            next_char();
            if (isspace((unsigned char)get_current_char()) != 0)
                blanks_out();
            continue;
        }
        break;
    }
    scanner.last_error_cursor = refalab_source_cursor;
    PRINT_ERROR_130;
    seek_char(';');
    if (get_current_char() == ';')
        next_char();
    return;
}

// Directives ENTRY and EXTERN: identifiers separated by commas, each optionally followed
// by an external name in parentheses (the identifier itself is the default).
static void handle_identifiers_extern(void (*handler)(const char *, uint8_t, size_t, const char *, uint8_t, size_t)) // treatment of directives having 'ENTRY' and 'EXTRN' type
{
    blanks_out();
    while (true)
    {
        char identifier[MAX_IDENTIFIER_LENGTH];
        uint8_t identifier_length;
        const size_t cursor_number = refalab_source_cursor;
        if (!get_identifier(identifier, &identifier_length))
            break;
        char identifier_extern[MAX_IDENTIFIER_EXTERN_LENGTH];
        uint8_t identifier_extern_length;
        if (get_current_char() == '(')
        {
            next_char();
            const size_t identifier_extern_cursor_number = refalab_source_cursor;
            if (!get_identifier_extern(identifier_extern, &identifier_extern_length))
                break;
            (*handler)(identifier, identifier_length, cursor_number, identifier_extern, identifier_extern_length, identifier_extern_cursor_number);
            if (get_current_char() != ')')
                break;
            next_char();
        }
        else
        {
            identifier_extern_length = identifier_length > MAX_IDENTIFIER_EXTERN_LENGTH ? MAX_IDENTIFIER_EXTERN_LENGTH : identifier_length;
            memcpy(identifier_extern, identifier, identifier_extern_length);
            (*handler)(identifier, identifier_length, cursor_number, identifier_extern, identifier_extern_length, cursor_number);
        }
        blanks_out();
        const char current_char = get_current_char();
        if (current_char == ';')
        {
            next_char();
            return;
        }
        if (current_char == ',')
        {
            next_char();
            if (isspace((unsigned char)get_current_char()) != 0)
                blanks_out();
            continue;
        }
        break;
    }
    scanner.last_error_cursor = refalab_source_cursor;
    PRINT_ERROR_130;
    seek_char(';');
    if (get_current_char() == ';')
        next_char();
    return;
}

// Directive EQU: pairs of identifiers that are given the same meaning.
static void equ(void)
{ // treatement of directives having 'EQU' type
    do
    {
        blanks_out();
        char identifier1[MAX_IDENTIFIER_LENGTH];
        uint8_t identifier_length1;
        const size_t cursor_number1 = refalab_source_cursor;
        if (!get_identifier(identifier1, &identifier_length1))
            break;
        blanks_out();
        char identifier2[MAX_IDENTIFIER_LENGTH];
        uint8_t identifier_length2;
        const size_t cursor_number2 = refalab_source_cursor;
        if (!get_identifier(identifier2, &identifier_length2))
            break;
        set_equ(identifier1, identifier_length1, cursor_number1, identifier2, identifier_length2, cursor_number2);
        blanks_out();
        if (get_current_char() == ';')
        {
            next_char();
            return;
        }
    } while (false);
    scanner.last_error_cursor = refalab_source_cursor;
    PRINT_ERROR_130;
    seek_char(';');
    if (get_current_char() == ';')
        next_char();
    return;
}

// Directive FUNC: the sentences of the function body up to '}'. A sentence may be preceded by
// $LEFT (matching from left to right, the default) or $RIGHT (from right to left).
static void func(void)
{ // treatement of directives having 'FUNC' type
    while (true)
    {
        get_statement_key(true);
        flags.scanner_station = false;
        flags.scanner_station_k = false;
        flags.scanner_big_number = false;
        flags.left_part_sentence = true;
        if (strcmp(statement_key, "LEFT") == 0)
        {
            compile_sentence(true);
#if defined REFALAB_DEBUG
            fprintf(stderr, "func: sentence compiled ($LEFT), errors=%d\n", errors_count);
#endif
        }
        else if (strcmp(statement_key, "RIGHT") == 0)
        {
            compile_sentence(false);
#if defined REFALAB_DEBUG
            fprintf(stderr, "func: sentence compiled ($RIGHT), errors=%d\n", errors_count);
#endif
        }
        else
        {
            if (strlen(statement_key) != 0)
            {
                scanner.last_error_cursor = refalab_source_cursor;
                print_error_string(9, "Unknown directive");
            }
            blanks_out();
            const char current_char = get_current_char();
            if (current_char == '}')
            {
#if defined REFALAB_DEBUG
                fprintf(stderr, "func: end of function\n");
#endif
                function_end();
                next_char();
                return;
            }
            else if (current_char == '\0')
            {
                function_end();
                break;
            }
            else
            {
                compile_sentence(true);
#if defined REFALAB_DEBUG
                fprintf(stderr, "func: sentence compiled, errors=%d\n", errors_count);
#endif
            }
        }
        seek_char(';');
        if (get_current_char() == ';')
            next_char();
    }
    scanner.last_error_cursor = refalab_source_cursor;
    PRINT_ERROR_130;
    return;
}

// Directive SPEC: the definition of a named specifier: a name followed by the text
// of the specifier, up to ';'.
static void specifier(void)
{ // treatement of directives having 'SPEC' type
#if defined REFALAB_DEBUG
    fprintf(stderr, "specifier: begin\n");
#endif
    do
    {
        blanks_out();
        scanner.label_cursor_number = refalab_source_cursor;
        if (!get_identifier(scanner.label_name, &scanner.label_name_length))
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "specifier: get_identifier FAILED\n");
#endif
            break;
        }
#if defined REFALAB_DEBUG
        fprintf(stderr, "specifier: identifier=%.*s, setting left_part=true\n", scanner.label_name_length, scanner.label_name);
#endif
        flags.left_part_sentence = true;
        T_LABEL *specifier_label = specifier_definition();
#if defined REFALAB_DEBUG
        fprintf(stderr, "specifier: after specifier_definition\n");
#endif
        specifier_buffer_begin();
        if (compile_specifer(';'))
        {
#if defined REFALAB_DEBUG
            fprintf(stderr, "specifier: compile_specifer OK\n");
#endif
            specifier_pool_add_named(specifier_label);
            next_char();
            return;
        }
        specifier_buffer_abort();
#if defined REFALAB_DEBUG
        fprintf(stderr, "specifier: compile_specifer FAILED\n");
#endif
    } while (false);
    scanner.last_error_cursor = refalab_source_cursor;
    PRINT_ERROR_130;
    seek_char(';');
    if (get_current_char() == ';')
        next_char();
#if defined REFALAB_DEBUG
    fprintf(stderr, "specifier: end with error\n");
#endif
    return;
}

// Reads one character of a chain: a plain character or an escape sequence
// (\\, \n, \t, \v, \r, \f, \b, an octal code \ooo or a hexadecimal code \xhh).
static char get_char_object(void)
{
    char symbol = get_current_char();
    if (symbol == '\\')
    // control symbols
    {
        next_char();
        char temp_symbol = get_current_char();
        switch (temp_symbol)
        {
        case '\\':
            break;
        case 'n':
            symbol = '\012';
            break;
        case 't':
            symbol = '\011';
            break;
        case 'v':
            symbol = '\013';
            break;
        case 'r':
            symbol = '\015';
            break;
        case 'f':
            symbol = '\014';
            break;
        case 'b':
            symbol = '\010';
            break;
        case '0':
            next_char();
            temp_symbol = get_current_char();
            if (temp_symbol >= '0' && temp_symbol <= '7')
            {
                uint32_t octal = (uint32_t)temp_symbol - '0';
                next_char();
                temp_symbol = get_current_char();
                if (temp_symbol >= '0' && temp_symbol <= '7')
                    octal = octal * 8 + (uint32_t)temp_symbol - '0';
                else
                    previous_char();
                symbol = (char)(octal & 255);
            }
            else
            {
                previous_char();
                symbol = '\0';
            }
            break;
        case '1':
        case '2':
        case '3':
        case '4':
        case '5':
        case '6':
        case '7':
        {
            uint32_t octal = (uint32_t)temp_symbol - '0';
            for (uint8_t i = 1; i < 3; i++)
            {
                next_char();
                temp_symbol = get_current_char();
                if (temp_symbol >= '0' && temp_symbol <= '7')
                    octal = octal * 8 + (uint32_t)temp_symbol - '0';
                else
                    previous_char();
            }
            symbol = (char)(octal & 255);
        }
        break;
        case 'x':
            next_char();
            temp_symbol = get_current_char();
            if ((temp_symbol >= '0' && temp_symbol <= '9') || (temp_symbol >= 'a' && temp_symbol <= 'f') || (temp_symbol >= 'A' && temp_symbol <= 'F'))
            {
                uint32_t hex = 0;
                if (temp_symbol >= '0' && temp_symbol <= '9')
                    hex = (uint32_t)temp_symbol - '0';
                else if (temp_symbol >= 'a' && temp_symbol <= 'f')
                    hex = (uint32_t)temp_symbol - 'a' + 10;
                else
                    hex = (uint32_t)temp_symbol - 'A' + 10;
                next_char();
                temp_symbol = get_current_char();
                if ((temp_symbol >= '0' && temp_symbol <= '9') || (temp_symbol >= 'a' && temp_symbol <= 'f') || (temp_symbol >= 'A' && temp_symbol <= 'F'))
                {
                    hex = hex * 16;
                    if (temp_symbol >= '0' && temp_symbol <= '9')
                        hex += (uint32_t)temp_symbol - '0';
                    else if (temp_symbol >= 'a' && temp_symbol <= 'f')
                        hex += (uint32_t)temp_symbol - 'a' + 10;
                    else
                        hex += (uint32_t)temp_symbol - 'A' + 10;
                }
                else
                    previous_char();
                symbol = (char)(hex & 255);
            }
            else
            {
                previous_char();
                symbol = 'x';
            }
            break;
        case '\n':
        case '\0':
            previous_char();
            break;
        default:
            symbol = temp_symbol;
        }
    }
    return symbol;
}

// Reads a multiple symbol: an identifier or a macrodigit (a number).
static bool get_multiple_symbol(T_LINKTI *code, char *identifier, uint8_t *identifier_length) // procedure read multiple symbol
{
    code->tag = TAGO;
    code->info.codef = NULL;
    if (isdigit((unsigned char)get_current_char()) != 0)
    {
        if (get_macrodigit(code))
            return true;
        return false;
    }
    const size_t cursor_number = refalab_source_cursor;
    if (!get_identifier(identifier, identifier_length))
        return false;
    code->info.codef = function_reference(identifier, *identifier_length, cursor_number);
    code->tag = TAGF;
    return true;
}

// Reads a number into a macrodigit: decimal, hexadecimal (0x...) or octal (a leading 0).
// A value above MAX_NUMBER is error 111, a bad hexadecimal number is error 112.
static bool get_macrodigit(T_LINKTI *code)
{
    char current_char = get_current_char();
    if (isdigit((unsigned char)current_char) != 0)
    {
        code->tag = TAGN;
        code->info.codef = NULL;
        uint64_t number = 0;
        uint8_t base = 10;
        if (current_char == '0')
        {
            next_char();
            current_char = get_current_char();
            if (current_char == 'x')
            {
                base = 16;
                next_char();
                current_char = get_current_char();
                if ((current_char >= '0' && current_char <= '9') ||
                    (current_char >= 'a' && current_char <= 'f') ||
                    (current_char >= 'A' && current_char <= 'F'))
                {
                    if (current_char >= '0' && current_char <= '9')
                        number = (uint64_t)(current_char - '0');
                    else if (current_char >= 'a' && current_char <= 'f')
                        number = (uint64_t)(current_char - 'a' + 10);
                    else
                        number = (uint64_t)(current_char - 'A' + 10);
                }
                else
                {
                    scanner.last_error_cursor = refalab_source_cursor;
                    char error_112[64];
                    sprintf(error_112, "Invalid hex number: 0x%c", current_char);
                    print_error_string(112, error_112);
                    return false;
                }
            }
            else if (current_char >= '0' && current_char <= '7')
            {
                base = 8;
                number = (uint64_t)(current_char - '0');
            }
            else
                return true;
        }
        else
            number = (uint64_t)(current_char - '0');
        bool macrodigit_end = false;
        while (true)
        {
            next_char();
            current_char = get_current_char();
            bool is_valid_digit = false;
            uint64_t digit_value = 0;
            if (current_char >= '0' && current_char <= '9')
            {
                digit_value = (uint64_t)(current_char - '0');
                if (base == 10 || base == 16 || (base == 8 && digit_value <= 7))
                    is_valid_digit = true;
            }
            else if (base == 16)
            {
                if (current_char >= 'a' && current_char <= 'f')
                {
                    is_valid_digit = true;
                    digit_value = (uint64_t)(current_char - 'a' + 10);
                }
                else if (current_char >= 'A' && current_char <= 'F')
                {
                    is_valid_digit = true;
                    digit_value = (uint64_t)(current_char - 'A' + 10);
                }
            }
            if (!is_valid_digit)
            {
                code->info.coden = (uint32_t)number;
                macrodigit_end = true;
                break;
            }
            number = number * base + digit_value;
            if (number > MAX_NUMBER)
                break;
        }
        if (macrodigit_end)
            return true;
        while (true)
        {
            next_char();
            current_char = get_current_char();
            bool is_digit = false;
            if (current_char >= '0' && current_char <= '9')
            {
                if (base == 10 || base == 16 || (base == 8 && current_char <= '7'))
                    is_digit = true;
            }
            else if (base == 16)
            {
                if ((current_char >= 'a' && current_char <= 'f') ||
                    (current_char >= 'A' && current_char <= 'F'))
                    is_digit = true;
            }
            if (!is_digit)
                break;
        }
        char error_111[64];
        sprintf(error_111, "Symbol-number > %" PRIu32, MAX_NUMBER);
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(111, error_111);
    }
    return false;
}

// Reads an identifier: an upper case letter or '_' followed by letters, digits and '_'
// (letters are made upper case). Returns false if there is none or it is too long (113).
static bool get_identifier(char *identifier, uint8_t *identifier_length)
{ // read identifier
    memset(identifier, ' ', MAX_IDENTIFIER_LENGTH);
    char current_char = get_current_char();
    if (isupper((unsigned char)current_char) == 0 && current_char != '_')
        return false;
    identifier[0] = (char)toupper((unsigned char)current_char);
    for (*identifier_length = 1; *identifier_length < MAX_IDENTIFIER_LENGTH; (*identifier_length)++)
    {
        next_char();
        current_char = get_current_char();
        if (isalpha((unsigned char)current_char) == 0 && current_char != '_' && isdigit((unsigned char)current_char) == 0)
            return true;
        identifier[*identifier_length] = (char)toupper((unsigned char)current_char);
    }
    size_t i = 0;
    while (isalpha((unsigned char)current_char) != 0 || isdigit((unsigned char)current_char) != 0 || current_char == '_')
    {
        next_char();
        current_char = get_current_char();
        i++;
    }
    if (i > 1)
    {
        char error_113[64];
        sprintf(error_113, "Identifier length > %d", MAX_IDENTIFIER_LENGTH);
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(113, error_113);
        return false;
    }
    return true;
}

// read external identifier
// Reads an external identifier (the name of an exported or imported label), too long is 114.
static bool get_identifier_extern(char *identifier, uint8_t *identifier_length)
{
    char current_char = get_current_char();
    if (isupper((unsigned char)current_char) == 0 && current_char != '_')
        return false;
    identifier[0] = (char)toupper((unsigned char)current_char);
    for (*identifier_length = 1; *identifier_length < MAX_IDENTIFIER_EXTERN_LENGTH; (*identifier_length)++)
    {
        next_char();
        current_char = get_current_char();
        if (isalpha((unsigned char)current_char) == 0 && current_char != '_' && isdigit((unsigned char)current_char) == 0)
            return true;
        identifier[*identifier_length] = (char)toupper((unsigned char)current_char);
    }
    size_t i = 0;
    while (isalpha((unsigned char)current_char) != 0 || isdigit((unsigned char)current_char) != 0 || current_char == '_')
    {
        next_char();
        current_char = get_current_char();
        i++;
    }
    if (i > 1)
    {
        char error_114[64];
        sprintf(error_114, "External identifier length > %d", MAX_IDENTIFIER_EXTERN_LENGTH);
        scanner.last_error_cursor = refalab_source_cursor;
        print_error_string(114, error_114);
        return false;
    }
    return true;
}

// Skips blanks and comments (// to the end of the line and /* ... */; an unterminated
// comment is error 10).
static void blanks_out(void)
{
    while (flags.end_refalab_source == false)
    {
        const char symbol = get_current_char();
        if (symbol == '/')
        {
            next_char();
            if (flags.end_refalab_source == false)
            {
                const char next_symbol = get_current_char();
                if (next_symbol == '/')
                    while (flags.end_refalab_source == false && get_current_char() != '\n')
                        next_char();
                else if (next_symbol == '*')
                {
                    const size_t begin_comment_cursor = refalab_source_cursor;
                    next_char();
                    bool comment_closed = false;
                    while (flags.end_refalab_source == false)
                    {
                        if (get_current_char() == '*')
                        {
                            const size_t next_pos = refalab_source_cursor + 1;
                            if (next_pos < refalab_source_size && *(refalab_source_buffer + next_pos) == '/')
                            {
                                next_char();
                                next_char();
                                comment_closed = true;
                                break;
                            }
                        }
                        next_char();
                    }
                    if (!comment_closed)
                    {
                        scanner.last_error_cursor = begin_comment_cursor;
                        print_error_string(10, "Unterminated comment");
                    }
                }
                else
                {
                    previous_char();
                    break;
                }
            }
            else
            {
                previous_char();
                break;
            }
        }
        else if (isspace((unsigned char)symbol) != 0)
            next_char();
        else
            break;
    }
    return;
}

// Prints the summary of the module: its name, the number of lines, the number of errors,
// the size of the object code and the elapsed time.
static void print_conclusion(void)
{ // print conclusion
    char print_line[180];
    size_t line;
    get_location(&line, NULL, refalab_source_size);
    sprintf(print_line,
            "module_name = %-40s    module_length(lines) = %zu\n", scanner.module_name, line);
    if (refalab_source_listing != NULL)
        fputs(print_line, refalab_source_listing);
    fputs(print_line, terminal);
    if (errors_count != 0)
        sprintf(print_line,
                "errors   = %-3d         module_obj_length(bytes) = %zu\n", errors_count, module_length);
    else
        sprintf(print_line,
                "                       module_obj_length(bytes) = %zu\n", module_length);
    if (refalab_source_listing != NULL)
        fputs(print_line, refalab_source_listing);
    fputs(print_line, terminal);
    GET_time();
    return;
}

// Registers an error: prints the source line with a caret under the error position
// to the listing and to the terminal, and counts the error.
void processing_error(void)
{
#if defined REFALAB_DEBUG
    {
        size_t line, column;
        get_location(&line, &column, scanner.last_error_cursor);
        fprintf(stderr, "processing_error: error #%d at line=%zu column=%zu\n", errors_count + 1, line, column);
    }
#endif
    print_card_error(refalab_source_listing);
    print_card_error(terminal);
    errors_count++;
    return;
}

//----------  end of file compiler.c  ----------
