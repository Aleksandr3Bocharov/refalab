// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-20
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file xfileio.c  ----------
//      MO: file input/output
//      MO: file/dir create/remove/rename/exist/time
//--------------------------------------

#define _POSIX_C_SOURCE 200809L
#if defined REFALAB_APPLE
#define _DARWIN_C_SOURCE // Apple: with only _POSIX_C_SOURCE struct stat has no st_mtimespec
#endif
#define _FILE_OFFSET_BITS 64

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/types.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#if !defined REFALAB_POSIX && !defined REFALAB_APPLE
#define WIN32_LEAN_AND_MEAN // Windows: GetFileAttributesEx for the time of a file with more than a second of precision
#include <windows.h>
#endif
#include "refalab.h"
#include "interface.h"

// number of hex digits to print an address (info field, reference): 8 on x32, 16 on x64
#define PTR_HEX_WIDTH ((int)(2 * sizeof(uintptr_t)))

extern uint8_t refalab_true, refalab_false;
extern uint8_t refalab_null;
extern uint8_t refalab_begin, refalab_end, refalab_current;

// The path of the file or the directory that could not be removed (reported by Clear_dir).
static char remove_error_path[MAX_PATHFILENAME + 1];

// The labels of the empty functions FEOF, FError, StdIn, StdOut and StdErr, which this module returns
// or accepts as symbols (see Chartof about this layout of a label).
char feof_0[] = {Z4 'F', 'E', 'O', 'F', (char)4};
G_L_B uint8_t refalab_feof = '\002';

char ferror_0[] = {Z6 'F', 'E', 'R', 'R', 'O', 'R', (char)6};
G_L_B uint8_t refalab_ferror = '\002';

char stdin_0[] = {Z5 'S', 'T', 'D', 'I', 'N', (char)5};
G_L_B uint8_t refalab_stdin = '\002';

char stdout_0[] = {Z6 'S', 'T', 'D', 'O', 'U', 'T', (char)6};
G_L_B uint8_t refalab_stdout = '\002';

char stderr_0[] = {Z6 'S', 'T', 'D', 'E', 'R', 'R', (char)6};
G_L_B uint8_t refalab_stderr = '\002';

// Fopen: <Fopen s.M [s.B] s.N e.F> - opens the file e.F under the number N. M is 'R', 'W' or 'A' (in any case):
// reading, writing (an existing file is overwritten) or appending (a missing file is created); the optional
// s.B is 'B' for a binary file. The result is empty on success, NULL when the number is already used and
// the text of the system error (as characters) when the file cannot be opened. FAIL for a wrong argument.
static void fopen_(void)
{
    do
    {
        T_LINKCB *current_argument = refal.previous_argument->next;
        if (current_argument->tag != TAGO)
            break;
        char symbol = current_argument->info.infoc;
        char file_mode[3];
        file_mode[1] = '\0';
        file_mode[2] = '\0';
        if (symbol == 'R' || symbol == 'r')
            file_mode[0] = 'r';
        else if (symbol == 'W' || symbol == 'w')
            file_mode[0] = 'w';
        else if (symbol == 'A' || symbol == 'a')
            file_mode[0] = 'a';
        else
            break;
        current_argument = current_argument->next;
        if (current_argument->tag == TAGO)
        {
            symbol = current_argument->info.infoc;
            if (symbol == 'B' || symbol == 'b')
                file_mode[1] = 'b';
            else
                break;
            current_argument = current_argument->next;
        }
        if (current_argument->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(current_argument);
        current_argument = current_argument->next;
        char file_name[MAX_PATHFILENAME + 1];
        current_argument = get_string_expression(file_name, MAX_PATHFILENAME, current_argument, refal.next_argument);
        if (current_argument != refal.next_argument)
            break;
        if (file_get(file_number) != NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        FILE *file = fopen(file_name, file_mode);
        if (file == NULL)
        {
            const int error_number = errno;
            const char *string_error = strerror(error_number);
            const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(file_mode) + (int32_t)strlen(file_name) + 2);
            if (result_yet_need > 0)
                if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                    return;
            T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
        }
        else if (!file_add(file_number, file))
        {
            fclose(file);
            refal_abort_end("Fopen: file_add error");
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fopen_0[] = {Z5 'F', 'O', 'P', 'E', 'N', (char)5};
G_L_B uint8_t refalab_fopen = '\122';
void (*fopen_1)(void) = fopen_;

// Fclose: <Fclose s.N> - closes the file with the number N and frees the number. The result is empty
// on success, NULL when the file is not open and the text of the system error when closing fails.
static void fclose_(void)
{
    do
    {
        const T_LINKCB *symbol_number = refal.previous_argument->next;
        if (symbol_number->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(symbol_number);
        if (symbol_number->next != refal.next_argument)
            break;
        FILE *file = file_get(file_number);
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        file_remove(file_number);
        const int close_result = fclose(file);
        if (close_result == EOF)
        {
            const int error_number = errno;
            const char *string_error = strerror(error_number);
            const size_t string_error_length = strlen(string_error);
            if (string_error_length > 2)
                if (!extended_insert_from_free_memory(refal.next_result, string_error_length - 2))
                    return;
            set_string_expression(string_error, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, refal.next_argument);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fclose_0[] = {Z6 'F', 'C', 'L', 'O', 'S', 'E', (char)6};
G_L_B uint8_t refalab_fclose = '\122';
void (*fclose_1)(void) = fclose_;

// Fgets: <Fgets s.N> - reads the next line of the file (the label StdIn can be used instead of the number)
// and returns it as characters, without the line feed. At the end of the file or on a read error the
// characters read so far are followed by the label FEOF or FError. NULL when the file is not open.
static void fgets_(void)
{
    do
    {
        const T_LINKCB *argument = refal.previous_argument->next;
        FILE *file;
        if (argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(argument);
            file = file_get(file_number);
        }
        else if (argument->tag == TAGF)
        {
            if (argument->info.codef != &refalab_stdin)
                break;
            file = stdin;
        }
        else
            break;
        if (argument->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        T_LINKCB *current_result = refal.previous_result;
        int get_result = getc(file);
        while (get_result != '\n')
        {
            if (!extended_insert_from_free_memory(current_result, 1))
                return;
            current_result = current_result->next;
            current_result->info.code = NULL;
            if (set_eof_linkcb(get_result, file, current_result))
                return;
            current_result->tag = TAGO;
            current_result->info.infoc = (char)get_result;
            get_result = getc(file);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fgets_0[] = {Z5 'F', 'G', 'E', 'T', 'S', (char)5};
G_L_B uint8_t refalab_fgets = '\122';
void (*fgets_1)(void) = fgets_;

// Fputs: <Fputs s.N e.E> - writes the characters e.E to the file (the labels StdOut and StdErr can be used
// instead of the number) without a line feed. The result is empty on success, NULL when the file is not open
// and the label FEOF or FError when the writing fails.
static void fputs_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        FILE *file;
        if (current_argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(current_argument);
            file = file_get(file_number);
        }
        else if (current_argument->tag == TAGF)
        {
            if (current_argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (current_argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        const T_LINKCB *temp_argument = current_argument->next;
        bool impossible = false;
        while (temp_argument != refal.next_argument)
        {
            if (temp_argument->tag != TAGO)
            {
                impossible = true;
                break;
            }
            temp_argument = temp_argument->next;
        }
        if (impossible)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        current_argument = current_argument->next;
        while (current_argument != refal.next_argument)
        {
            const int symbol = current_argument->info.infoc;
            const int put_result = putc(symbol, file);
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
            {
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
                return;
            }
            current_argument = current_argument->next;
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fputs_0[] = {Z5 'F', 'P', 'U', 'T', 'S', (char)5};
G_L_B uint8_t refalab_fputs = '\122';
void (*fputs_1)(void) = fputs_;

// Fprint: <Fprint s.N e.E> - writes the expression e.E to the file in the form of Print, without a line feed;
// the result is as for Fputs.
static void fprint_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        FILE *file;
        if (current_argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(current_argument);
            file = file_get(file_number);
        }
        else if (current_argument->tag == TAGF)
        {
            if (current_argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (current_argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        current_argument = current_argument->next;
        while (current_argument != refal.next_argument)
        {
            int put_result = 0;
            char string[512];
            if (current_argument->tag == TAGO)
                put_result = putc(current_argument->info.infoc, file);
            else if (current_argument->tag == TAGLB)
                put_result = putc('(', file);
            else if (current_argument->tag == TAGRB)
                put_result = putc(')', file);
            else if (current_argument->tag == TAGN)
            {
                sprintf(string, "'%" PRIu32 "'", gcoden(current_argument));
                put_result = fputs(string, file);
            }
            else if (current_argument->tag == TAGF)
            {
                sprintf(string, "'");
                const uint8_t *label_length = current_argument->info.codef - 1;
                const char *label = (char *)label_length - *label_length;
                char symbol[2];
                symbol[1] = '\0';
                for (uint8_t i = 0; i < *label_length; i++, label++)
                {
                    symbol[0] = (char)toupper((unsigned char)*label);
                    strcat(string, symbol);
                }
                strcat(string, "'");
                put_result = fputs(string, file);
            }
            else if (current_argument->tag == TAGR)
            {
                sprintf(string, "'%%%0*" PRIxPTR "'", PTR_HEX_WIDTH, (uintptr_t)current_argument->info.codep);
                put_result = fputs(string, file);
            }
            else if (BRACKET(current_argument))
                refal_abort_end("Fprint: unknown bracket type");
            else
            {
                sprintf(string, "'%" PRIx32 ",%0*" PRIxPTR "'", current_argument->tag, PTR_HEX_WIDTH, (uintptr_t)current_argument->info.code);
                put_result = fputs(string, file);
            }
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
            {
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
                return;
            }
            current_argument = current_argument->next;
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fprint_0[] = {Z6 'F', 'P', 'R', 'I', 'N', 'T', (char)6};
G_L_B uint8_t refalab_fprint = '\122';
void (*fprint_1)(void) = fprint_;

// Fprints: like Fprint, but characters are not put into apostrophes.
static void fprints_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        FILE *file;
        if (current_argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(current_argument);
            file = file_get(file_number);
        }
        else if (current_argument->tag == TAGF)
        {
            if (current_argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (current_argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        current_argument = current_argument->next;
        while (current_argument != refal.next_argument)
        {
            int put_result = 0;
            char string[512];
            if (current_argument->tag == TAGO)
                put_result = putc(current_argument->info.infoc, file);
            else if (current_argument->tag == TAGLB)
                put_result = putc('(', file);
            else if (current_argument->tag == TAGRB)
                put_result = putc(')', file);
            else if (current_argument->tag == TAGN)
            {
                sprintf(string, "%" PRIu32, gcoden(current_argument));
                put_result = fputs(string, file);
            }
            else if (current_argument->tag == TAGF)
            {
                string[0] = '\0';
                const uint8_t *label_length = current_argument->info.codef - 1;
                const char *label = (char *)label_length - *label_length;
                char symbol[2];
                symbol[1] = '\0';
                for (uint8_t i = 0; i < *label_length; i++, label++)
                {
                    symbol[0] = (char)toupper((unsigned char)*label);
                    strcat(string, symbol);
                }
                put_result = fputs(string, file);
            }
            else if (current_argument->tag == TAGR)
            {
                sprintf(string, "%%%0*" PRIxPTR, PTR_HEX_WIDTH, (uintptr_t)current_argument->info.codep);
                put_result = fputs(string, file);
            }
            else if (BRACKET(current_argument))
                refal_abort_end("Fprints: unknown bracket type");
            else
            {
                sprintf(string, "%" PRIx32 ",%0*" PRIxPTR, current_argument->tag, PTR_HEX_WIDTH, (uintptr_t)current_argument->info.code);
                put_result = fputs(string, file);
            }
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
            {
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
                return;
            }
            current_argument = current_argument->next;
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fprints_0[] = {Z7 'F', 'P', 'R', 'I', 'N', 'T', 'S', (char)7};
G_L_B uint8_t refalab_fprints = '\122';
void (*fprints_1)(void) = fprints_;

// Fprintm: like Fprint, but the expression is written in the form of a source program.
static void fprintm_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        FILE *file;
        if (current_argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(current_argument);
            file = file_get(file_number);
        }
        else if (current_argument->tag == TAGF)
        {
            if (current_argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (current_argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        current_argument = current_argument->next;
        bool tago = false;
        while (current_argument != refal.next_argument)
        {
            int put_result = 0;
            char string[512];
            if (current_argument->tag == TAGO)
            {
                if (!tago)
                {
                    tago = true;
                    sprintf(string, "'%c", current_argument->info.infoc);
                    put_result = fputs(string, file);
                }
                else
                    put_result = putc(current_argument->info.infoc, file);
            }
            else
            {
                if (tago)
                {
                    tago = false;
                    sprintf(string, "'");
                }
                else
                    string[0] = '\0';
                if (current_argument->tag == TAGLB)
                    strcat(string, "(");
                else if (current_argument->tag == TAGRB)
                    strcat(string, ")");
                else if (current_argument->tag == TAGN)
                {
                    char string_number[512];
                    sprintf(string_number, "%" PRIu32, gcoden(current_argument));
                    strcat(string, string_number);
                    if (current_argument->next->tag == TAGN)
                        strcat(string, " ");
                }
                else if (current_argument->tag == TAGF)
                {
                    const uint8_t *label_length = current_argument->info.codef - 1;
                    const char *label = (char *)label_length - *label_length;
                    char symbol[2];
                    symbol[1] = '\0';
                    for (uint8_t i = 0; i < *label_length; i++, label++)
                    {
                        symbol[0] = (char)toupper((unsigned char)*label);
                        strcat(string, symbol);
                    }
                    if (current_argument->next->tag == TAGN || current_argument->next->tag == TAGF)
                        strcat(string, " ");
                }
                else if (current_argument->tag == TAGR)
                {
                    char string_reference[512];
                    sprintf(string_reference, "/%%%0*" PRIxPTR "/", PTR_HEX_WIDTH, (uintptr_t)current_argument->info.codep);
                    strcat(string, string_reference);
                }
                else if (BRACKET(current_argument))
                    refal_abort_end("Fprintm: unknown bracket type");
                else
                {
                    char string_symbol[512];
                    sprintf(string_symbol, "/%" PRIx32 ",%0*" PRIxPTR "/", current_argument->tag, PTR_HEX_WIDTH, (uintptr_t)current_argument->info.code);
                    strcat(string, string_symbol);
                }
                put_result = fputs(string, file);
            }
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
            {
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
                return;
            }
            current_argument = current_argument->next;
        }
        if (tago)
        {
            const int put_result = putc('\'', file);
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fprintm_0[] = {Z7 'F', 'P', 'R', 'I', 'N', 'T', 'M', (char)7};
G_L_B uint8_t refalab_fprintm = '\122';
void (*fprintm_1)(void) = fprintm_;

// Fread: <Fread s.N s.C> - reads C bytes from the file as macrodigits. If the end of the file or an error
// comes first, the bytes read so far are followed by the label FEOF or FError. NULL when the file is not open.
static void fread_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        if (current_argument->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(current_argument);
        FILE *file = file_get(file_number);
        current_argument = current_argument->next;
        if (current_argument->tag != TAGN)
            break;
        uint32_t symbols_count = gcoden(current_argument);
        if (current_argument->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        T_LINKCB *current_result = refal.previous_result;
        if (!extended_insert_from_free_memory(current_result, symbols_count))
            return;
        for (; symbols_count > 0; symbols_count--)
        {
            current_result = current_result->next;
            current_result->info.code = NULL;
            const int get_result = getc(file);
            if (set_eof_linkcb(get_result, file, current_result))
            {
                insert_to_free_memory(current_result, refal.next_result);
                return;
            }
            current_result->tag = TAGN;
            pcoden(current_result, (uint8_t)get_result);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fread_0[] = {Z5 'F', 'R', 'E', 'A', 'D', (char)5};
G_L_B uint8_t refalab_fread = '\122';
void (*fread_1)(void) = fread_;

// Fwrite: <Fwrite s.N e.B> - writes the bytes e.B to the file: a character is written as its 8-bit code,
// a macrodigit modulo 256. The result is as for Fputs.
static void fwrite_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        if (current_argument->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(current_argument);
        FILE *file = file_get(file_number);
        const T_LINKCB *temp_argument = current_argument->next;
        bool impossible = false;
        while (temp_argument != refal.next_argument)
        {
            if (temp_argument->tag != TAGO && temp_argument->tag != TAGN)
            {
                impossible = true;
                break;
            }
            temp_argument = temp_argument->next;
        }
        if (impossible)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        current_argument = current_argument->next;
        while (current_argument != refal.next_argument)
        {
            int symbol;
            if (current_argument->tag == TAGO)
                symbol = current_argument->info.infoc;
            else
                symbol = (uint8_t)gcoden(current_argument);
            const int put_result = putc(symbol, file);
            if (set_eof_linkcb(put_result, file, refal.previous_argument))
            {
                transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
                return;
            }
            current_argument = current_argument->next;
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fwrite_0[] = {Z6 'F', 'W', 'R', 'I', 'T', 'E', (char)6};
G_L_B uint8_t refalab_fwrite = '\122';
void (*fwrite_1)(void) = fwrite_;

// Fseek: <Fseek s.N [s.Sign] s.O [s.O2] s.Origin> - moves the file pointer. The offset is an optional sign
// '+' or '-' and then one macrodigit or two (the high digit first, the value must fit 64 bits with a sign);
// Origin is the label Begin, Current or End. The result is empty on success, NULL when the file is not open
// and the text of the system error on a failure.
static void fseek_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        size_t argument_length = 4;
        if (current_argument->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(current_argument);
        FILE *file = file_get(file_number);
        current_argument = current_argument->next;
        const char sign = current_argument->info.infoc;
        off_t sign_digit = 1;
        if (current_argument->tag == TAGO && (sign == '-' || sign == '+'))
        {
            current_argument = current_argument->next;
            argument_length++;
            if (sign == '-')
                sign_digit = -1;
        }
        if (current_argument->tag != TAGN)
            break;
        off_t offset_absolute = gcoden(current_argument);
        current_argument = current_argument->next;
        if (current_argument->tag == TAGN)
        {
            if (sign_digit == 1 ? offset_absolute > INT32_MAX : offset_absolute > (off_t)INT32_MAX + 1)
                break;
            if (offset_absolute == (off_t)INT32_MAX + 1 && gcoden(current_argument) > 0)
                break;
            offset_absolute = offset_absolute << 32 | gcoden(current_argument);
            argument_length++;
            current_argument = current_argument->next;
        }
        const off_t offset = sign_digit * offset_absolute;
        if (current_argument->tag != TAGF || current_argument->next != refal.next_argument)
            break;
        int origin;
        if (current_argument->info.codef == &refalab_begin)
            origin = SEEK_SET;
        else if (current_argument->info.codef == &refalab_end)
            origin = SEEK_END;
        else if (current_argument->info.codef == &refalab_current)
            origin = SEEK_CUR;
        else
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        const int seek_result = fseeko(file, offset, origin);
        if (seek_result == -1)
        {
            const int error_number = errno;
            const char *string_error = strerror(error_number);
            const size_t string_error_length = strlen(string_error);
            if (string_error_length > argument_length)
                if (!extended_insert_from_free_memory(refal.next_result, string_error_length - argument_length))
                    return;
            set_string_expression(string_error, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, refal.next_argument);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char fseek_0[] = {Z5 'F', 'S', 'E', 'E', 'K', (char)5};
G_L_B uint8_t refalab_fseek = '\122';
void (*fseek_1)(void) = fseek_;

// Ftell: <Ftell s.N> - the position of the file pointer as one macrodigit, or as two macrodigits
// (the high digit first) when it is above 4294967295. NULL when the file is not open, the text of the
// system error on a failure.
static void ftell_(void)
{
    do
    {
        T_LINKCB *symbol_number = refal.previous_argument->next;
        if (symbol_number->tag != TAGN)
            break;
        const uint32_t file_number = gcoden(symbol_number);
        FILE *file = file_get(file_number);
        if (symbol_number->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        off_t tell_result = ftello(file);
        if (tell_result == -1)
        {
            const int error_number = errno;
            const char *string_error = strerror(error_number);
            const size_t string_error_length = strlen(string_error);
            if (string_error_length > 2)
                if (!extended_insert_from_free_memory(refal.next_result, string_error_length - 2))
                    return;
            set_string_expression(string_error, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, refal.next_argument);
            return;
        }
        pcoden(symbol_number, (uint32_t)tell_result);
        if (tell_result > MAX_NUMBER)
        {
            T_LINKCB *second_symbol_number = symbol_number->previous;
            second_symbol_number->tag = TAGN;
            second_symbol_number->info.code = NULL;
            pcoden(second_symbol_number, (uint32_t)(tell_result >> 32));
            transplantation(refal.previous_result, second_symbol_number->previous, symbol_number->next);
        }
        else
            transplantation(refal.previous_result, symbol_number->previous, symbol_number->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char ftell_0[] = {Z5 'F', 'T', 'E', 'L', 'L', (char)5};
G_L_B uint8_t refalab_ftell = '\122';
void (*ftell_1)(void) = ftell_;

// Is_eof: <Is_eof s.N> - True when the end-of-file flag or the error flag of the file is set, otherwise False;
// NULL when the file is not open. The labels StdIn, StdOut and StdErr can be used instead of the number
// (also in Is_feof and Is_ferror).
static void is_eof_(void)
{
    do
    {
        const T_LINKCB *argument = refal.previous_argument->next;
        FILE *file;
        if (argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(argument);
            file = file_get(file_number);
        }
        else if (argument->tag == TAGF)
        {
            if (argument->info.codef == &refalab_stdin)
                file = stdin;
            else if (argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (argument->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        if (feof(file) != 0 || ferror(file) != 0)
            refal.previous_argument->info.codef = &refalab_true;
        else
            refal.previous_argument->info.codef = &refalab_false;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char is_eof_0[] = {Z6 'I', 'S', '_', 'E', 'O', 'F', (char)6};
G_L_B uint8_t refalab_is_eof = '\122';
void (*is_eof_1)(void) = is_eof_;

// Is_feof: <Is_feof s.N> - True when the end-of-file flag of the file is set, otherwise False;
// NULL when the file is not open.
static void is_feof_(void)
{
    do
    {
        const T_LINKCB *argument = refal.previous_argument->next;
        FILE *file;
        if (argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(argument);
            file = file_get(file_number);
        }
        else if (argument->tag == TAGF)
        {
            if (argument->info.codef == &refalab_stdin)
                file = stdin;
            else if (argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (argument->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        if (feof(file) != 0)
            refal.previous_argument->info.codef = &refalab_true;
        else
            refal.previous_argument->info.codef = &refalab_false;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char is_feof_0[] = {Z7 'I', 'S', '_', 'F', 'E', 'O', 'F', (char)7};
G_L_B uint8_t refalab_is_feof = '\122';
void (*is_feof_1)(void) = is_feof_;

// Is_ferror: <Is_ferror s.N> - True when the error flag of the file is set, otherwise False;
// NULL when the file is not open.
static void is_ferror_(void)
{
    do
    {
        const T_LINKCB *argument = refal.previous_argument->next;
        FILE *file;
        if (argument->tag == TAGN)
        {
            const uint32_t file_number = gcoden(argument);
            file = file_get(file_number);
        }
        else if (argument->tag == TAGF)
        {
            if (argument->info.codef == &refalab_stdin)
                file = stdin;
            else if (argument->info.codef == &refalab_stdout)
                file = stdout;
            else if (argument->info.codef == &refalab_stderr)
                file = stderr;
            else
                break;
        }
        else
            break;
        if (argument->next != refal.next_argument)
            break;
        if (file == NULL)
        {
            refal.previous_argument->info.codef = &refalab_null;
            transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
            return;
        }
        if (ferror(file) != 0)
            refal.previous_argument->info.codef = &refalab_true;
        else
            refal.previous_argument->info.codef = &refalab_false;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char is_ferror_0[] = {Z1 'I', 'S', '_', 'F', 'E', 'R', 'R', 'O', 'R', (char)9};
G_L_B uint8_t refalab_is_ferror = '\122';
void (*is_ferror_1)(void) = is_ferror_;

// Make_dir: <Make_dir e.Dir> - creates the directory (mode 0755 on POSIX and Apple). The result is empty on success and
// the description of the error otherwise.
static void make_dir_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(directory_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
#if defined REFALAB_POSIX || defined REFALAB_APPLE
    const int make_result = mkdir(directory_name, 0755);
#else
    const int make_result = mkdir(directory_name);
#endif
    if (make_result == -1)
    {
        const int error_number = errno;
        const char *string_error = strerror(error_number);
        const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(directory_name) + 1);
        if (result_yet_need > 0)
            if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                return;
        T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
    }
    return;
}
char make_dir_0[] = {Z0 'M', 'A', 'K', 'E', '_', 'D', 'I', 'R', (char)8};
G_L_B uint8_t refalab_make_dir = '\122';
void (*make_dir_1)(void) = make_dir_;

// Remove_file: <Remove_file e.File> - deletes the file. The result is empty on success and
// the description of the error otherwise.
static void remove_file_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char file_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(file_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    const int remove_result = unlink(file_name);
    if (remove_result == -1)
    {
        const int error_number = errno;
        const char *string_error = strerror(error_number);
        const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(file_name) + 1);
        if (result_yet_need > 0)
            if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                return;
        T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
    }
    return;
}
char remove_file_0[] = {Z3 'R', 'E', 'M', 'O', 'V', 'E', '_', 'F', 'I', 'L', 'E', (char)11};
G_L_B uint8_t refalab_remove_file = '\122';
void (*remove_file_1)(void) = remove_file_;

// Remove_dir: <Remove_dir e.Dir> - deletes an empty directory (rmdir). The result is empty on success
// and the text of the system error otherwise.
static void remove_dir_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(directory_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    const int remove_result = rmdir(directory_name);
    if (remove_result == -1)
    {
        const int error_number = errno;
        const char *string_error = strerror(error_number);
        const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(directory_name) + 1);
        if (result_yet_need > 0)
            if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                return;
        T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
    }
    return;
}
char remove_dir_0[] = {Z2 'R', 'E', 'M', 'O', 'V', 'E', '_', 'D', 'I', 'R', (char)10};
G_L_B uint8_t refalab_remove_dir = '\122';
void (*remove_dir_1)(void) = remove_dir_;

// Deletes the contents of a directory recursively (the directory itself too when remove_self is set).
// On POSIX and Apple the entries are examined with lstat, so a symbolic link is removed and never followed;
// on Windows stat is used. Paths are joined with '/'.
// Returns 0 on success, otherwise -1 with the error number in errno; the path of the failure is then
// in remove_error_path.
static int remove_directory_recursive(const char *path, bool remove_self)
{
    DIR *directory = opendir(path);
    if (directory == NULL)
    {
        strncpy(remove_error_path, path, sizeof(remove_error_path) - 1);
        remove_error_path[sizeof(remove_error_path) - 1] = '\0';
        return -1;
    }
    struct dirent *entry;
    char fullpath[MAX_PATHFILENAME + 1];
    for (;;)
    {
        errno = 0;
        entry = readdir(directory);
        if (entry == NULL)
        {
            if (errno != 0)
            {
                int error = errno;
                strncpy(remove_error_path, path, sizeof(remove_error_path) - 1);
                remove_error_path[sizeof(remove_error_path) - 1] = '\0';
                closedir(directory);
                errno = error;
                return -1;
            }
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        int snprintf_result = snprintf(fullpath, sizeof(fullpath), "%s/%s", path, entry->d_name);
        if (snprintf_result < 0 || (size_t)snprintf_result >= sizeof(fullpath))
        {
            snprintf_result = snprintf(remove_error_path, sizeof(remove_error_path), "%s/%s", path, entry->d_name);
            if (snprintf_result < 0)
                remove_error_path[0] = '\0';
            closedir(directory);
            errno = ENAMETOOLONG;
            return -1;
        }
        struct stat state_directory_buffer;
#if defined REFALAB_POSIX || defined REFALAB_APPLE
        if (lstat(fullpath, &state_directory_buffer) == -1)
#else
        if (stat(fullpath, &state_directory_buffer) == -1)
#endif
        {
            const int error = errno;
            strncpy(remove_error_path, fullpath, sizeof(remove_error_path) - 1);
            remove_error_path[sizeof(remove_error_path) - 1] = '\0';
            closedir(directory);
            errno = error;
            return -1;
        }
        if (S_ISDIR(state_directory_buffer.st_mode))
        {
            if (remove_directory_recursive(fullpath, true) == -1)
            {
                const int error = errno;
                closedir(directory);
                errno = error;
                return -1;
            }
        }
        else
        {
            if (remove(fullpath) == -1)
            {
                const int error = errno;
                strncpy(remove_error_path, fullpath, sizeof(remove_error_path) - 1);
                remove_error_path[sizeof(remove_error_path) - 1] = '\0';
                closedir(directory);
                errno = error;
                return -1;
            }
        }
    }
    if (closedir(directory) == -1)
    {
        strncpy(remove_error_path, path, sizeof(remove_error_path) - 1);
        remove_error_path[sizeof(remove_error_path) - 1] = '\0';
        return -1;
    }
    if (remove_self)
        if (rmdir(path) == -1)
        {
            strncpy(remove_error_path, path, sizeof(remove_error_path) - 1);
            remove_error_path[sizeof(remove_error_path) - 1] = '\0';
            return -1;
        }
    return 0;
}

// Clear_dir: <Clear_dir e.Dir> - deletes everything inside the directory (recursively) and keeps the directory
// itself. The result is empty on success; on a failure it is the text "<path>: <system error>", where
// the path is the file or the directory that could not be removed.
static void clear_dir_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(directory_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    remove_error_path[0] = '\0';
    if (remove_directory_recursive(directory_name, false) == -1)
    {
        const int error_number = errno;
        char string_error[MAX_PATHFILENAME + 256];
        snprintf(string_error, sizeof(string_error), "%s: %s", remove_error_path, strerror(error_number));
        const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(directory_name) + 1);
        if (result_yet_need > 0)
            if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                return;
        T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
    }
    return;
}
char clear_dir_0[] = {Z1 'C', 'L', 'E', 'A', 'R', '_', 'D', 'I', 'R', (char)9};
G_L_B uint8_t refalab_clear_dir = '\122';
void (*clear_dir_1)(void) = clear_dir_;

// Rename: <Rename v.F> - v.F is two names separated by the macrodigit 0. The first file or
// directory is renamed (moved) to the second name, replacing it. The result is empty on success
// and the description of the error otherwise.
static void rename_(void)
{
    do
    {
        T_LINKCB *current_argument = refal.previous_argument->next;
        char file_name_old[MAX_PATHFILENAME + 1];
        current_argument = get_string_expression(file_name_old, MAX_PATHFILENAME, current_argument, refal.next_argument);
        if (current_argument->tag != TAGN || gcoden(current_argument) != 0)
            break;
        current_argument = current_argument->next;
        char file_name_new[MAX_PATHFILENAME + 1];
        current_argument = get_string_expression(file_name_new, MAX_PATHFILENAME, current_argument, refal.next_argument);
        if (current_argument != refal.next_argument)
            break;
        const int rename_result = rename(file_name_old, file_name_new);
        if (rename_result == -1)
        {
            const int error_number = errno;
            const char *string_error = strerror(error_number);
            const int32_t result_yet_need = (int32_t)strlen(string_error) - ((int32_t)strlen(file_name_old) + (int32_t)strlen(file_name_new) + 2);
            if (result_yet_need > 0)
                if (!extended_insert_from_free_memory(refal.next_result, (size_t)result_yet_need))
                    return;
            T_LINKCB *last_error_argument = set_string_expression(string_error, refal.next_result);
            transplantation(refal.previous_result, refal.next_result, last_error_argument->next);
        }
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char rename_0[] = {Z6 'R', 'E', 'N', 'A', 'M', 'E', (char)6};
G_L_B uint8_t refalab_rename = '\122';
void (*rename_1)(void) = rename_;

// Exist_file: <Exist_file e.File> - True when the path exists and is a regular file, otherwise False.
static void exist_file_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char file_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(file_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    struct stat state_file_buffer;
    if (stat(file_name, &state_file_buffer) == 0 && S_ISREG(state_file_buffer.st_mode))
        refal.previous_argument->info.codef = &refalab_true;
    else
        refal.previous_argument->info.codef = &refalab_false;
    transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
    return;
}
char exist_file_0[] = {Z2 'E', 'X', 'I', 'S', 'T', '_', 'F', 'I', 'L', 'E', (char)10};
G_L_B uint8_t refalab_exist_file = '\122';
void (*exist_file_1)(void) = exist_file_;

// Exist_dir: <Exist_dir e.Dir> - True when the directory exists, otherwise False.
static void exist_dir_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(directory_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    struct stat state_directory_buffer;
    if (stat(directory_name, &state_directory_buffer) == 0 && S_ISDIR(state_directory_buffer.st_mode))
        refal.previous_argument->info.codef = &refalab_true;
    else
        refal.previous_argument->info.codef = &refalab_false;
    transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
    return;
}
char exist_dir_0[] = {Z1 'E', 'X', 'I', 'S', 'T', '_', 'D', 'I', 'R', (char)9};
G_L_B uint8_t refalab_exist_dir = '\122';
void (*exist_dir_1)(void) = exist_dir_;

// File_MTime: <File_MTime e.File> - the time of the last modification of the regular file as two macrodigits:
// the seconds since 1970-01-01 00:00:00 UTC and the nanoseconds (on Windows the time has the unit of 100 ns, and
// stat gives only seconds, so the function takes the time of the file from GetFileAttributesEx). Two times are
// compared by the seconds, then by the nanoseconds. NULL when the path does not exist
// or is not a regular file.
static void file_mtime_(void)
{
    T_LINKCB *current_symbol_char = refal.previous_argument->next;
    char file_name[MAX_PATHFILENAME + 1];
    current_symbol_char = get_string_expression(file_name, MAX_PATHFILENAME, current_symbol_char, refal.next_argument);
    if (current_symbol_char != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    struct stat state_file_buffer;
    if (file_name[0] == '\0' || stat(file_name, &state_file_buffer) != 0 || !S_ISREG(state_file_buffer.st_mode))
    {
        refal.previous_argument->info.codef = &refalab_null;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    }
    uint32_t seconds = (uint32_t)state_file_buffer.st_mtime;
    uint32_t nanoseconds = 0;
#if defined REFALAB_POSIX
    nanoseconds = (uint32_t)state_file_buffer.st_mtim.tv_nsec;
#elif defined REFALAB_APPLE
    nanoseconds = (uint32_t)state_file_buffer.st_mtimespec.tv_nsec; // Apple has no st_mtim
#else
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (GetFileAttributesExA(file_name, GetFileExInfoStandard, &attributes))
    {
        // 100 ns since 1601-01-01 00:00:00 UTC; 116444736000000000 of them are before 1970-01-01
        uint64_t ticks = ((uint64_t)attributes.ftLastWriteTime.dwHighDateTime << 32) |
                         attributes.ftLastWriteTime.dwLowDateTime;
        if (ticks >= 116444736000000000ULL)
        {
            ticks -= 116444736000000000ULL;
            seconds = (uint32_t)(ticks / 10000000ULL);
            nanoseconds = (uint32_t)(ticks % 10000000ULL) * 100U;
        }
    }
#endif
    // The result takes two cells: the cell of the function and the first cell of the file name (not empty here).
    T_LINKCB *function_cell = refal.previous_argument;
    T_LINKCB *nanoseconds_cell = function_cell->next;
    function_cell->tag = TAGN;
    function_cell->info.code = NULL;
    pcoden(function_cell, seconds);
    nanoseconds_cell->tag = TAGN;
    nanoseconds_cell->info.code = NULL;
    pcoden(nanoseconds_cell, nanoseconds);
    transplantation(refal.previous_result, function_cell->previous, nanoseconds_cell->next);
    return;
}
char file_mtime_0[] = {Z2 'F', 'I', 'L', 'E', '_', 'M', 'T', 'I', 'M', 'E', (char)10};
G_L_B uint8_t refalab_file_mtime = '\122';
void (*file_mtime_1)(void) = file_mtime_;

//----------  end of file xfileio.c  -----------
