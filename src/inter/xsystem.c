// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-30
// https://github.com/Aleksandr3Bocharov/refalab

//----------  file xsystem.c  ---------
//       MO: Arg, System, System_Parallel, Exit, Get_env, Get_arch, Get_bitness, Get_clang_target,
//           Change_dir, Get_current_dir, Real_Path, List_Dir, Step,
//           X86, X86_64, ARM, ARM64 (empty functions)
//-------------------------------------

// Windows: GetFinalPathNameByHandle (Real_Path) needs Windows Vista or later. The headers of MinGW for a 32-bit target
// may be for an older Windows by default, so the version is set before the first header (and raised if it is lower).
#if !defined _WIN32_WINNT || _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#if !defined REFALAB_POSIX && !defined REFALAB_APPLE
#include <process.h>
#include <windows.h>
#else
#include <dirent.h>
#include <sys/wait.h>
#endif
#include "refalab.h"
#include "interface.h"

extern uint8_t refalab_null;

// Arg: <Arg s.N> - the command line argument number N as characters; 0 is the name of the program.
// The result is the symbol NULL when there is no such argument, and it is empty when the argument is empty
// (as in "" on the command line). FAIL unless the argument is one macrodigit.
static void arg_(void)
{
    T_LINKCB *symbol_number = refal.previous_argument->next;
    if (symbol_number->next != refal.next_argument || symbol_number->tag != TAGN)
    {
        refal.upshot = 2;
        return;
    }
    const size_t arg_number = gcoden(symbol_number);
    if (arg_number >= refal.arg.argc)
    {
        refal.previous_argument->info.codef = &refalab_null;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    }
    if (*refal.arg.argv[arg_number] == '\0')
        return;
    const size_t arg_length = strlen(refal.arg.argv[arg_number]);
    if (arg_length > 2)
        if (!extended_insert_from_free_memory(refal.next_result, arg_length - 2))
            return;
    T_LINKCB *last_arg_argument = set_string_expression(refal.arg.argv[arg_number], refal.next_result);
    transplantation(refal.previous_result, refal.next_result, last_arg_argument->next);
    return;
}
char arg_0[] = {Z3 'A', 'R', 'G', (char)3};
G_L_B uint8_t refalab_arg = '\122';
void (*arg_1)(void) = arg_;

// System: <System e.Command> - runs the command by the C function system() and returns its
// status as a macrodigit, with a sign '-' when it is negative. POSIX and Apple: the exit code of the process,
// 128 + the number of the signal for a killed process, otherwise -1. The command is limited to
// 8191 characters.
static void system_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    char command[8192];
    current_argument = get_string_expression(command, 8191, current_argument, refal.next_argument);
    if (current_argument != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    fflush(stdout); // keep the order of the output of the program and of the command
    int system_result = system(command);
#if defined REFALAB_POSIX || defined REFALAB_APPLE
    if (WIFEXITED(system_result) != 0)
        system_result = WEXITSTATUS(system_result);
    else if (WIFSIGNALED(system_result) != 0)
        system_result = 128 + WTERMSIG(system_result);
    else
        system_result = -1;
#endif
    int64_t system_result_x64 = system_result;
    T_LINKCB *number_argument = refal.previous_argument;
    if (system_result_x64 < 0)
    {
        if (number_argument->next == refal.next_argument)
            if (!extended_insert_from_free_memory(number_argument, 1))
                return;
        number_argument->tag = TAGO;
        number_argument->info.code = NULL;
        number_argument->info.infoc = '-';
        number_argument = number_argument->next;
        system_result_x64 = -system_result_x64;
    }
    number_argument->tag = TAGN;
    number_argument->info.code = NULL;
    pcoden(number_argument, (uint32_t)system_result_x64);
    transplantation(refal.previous_result, refal.next_result, number_argument->next);
    return;
}
char system_0[] = {Z6 'S', 'Y', 'S', 'T', 'E', 'M', (char)6};
G_L_B uint8_t refalab_system = '\122';
void (*system_1)(void) = system_;

#define MAX_JOBS 64     // the limit of WaitForMultipleObjects
#define MAX_COMMAND 8191 // the same limit as of System

static uint32_t processors(void)
{
#if !defined REFALAB_POSIX && !defined REFALAB_APPLE
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const long count = (long)info.dwNumberOfProcessors;
#else
    const long count = sysconf(_SC_NPROCESSORS_ONLN);
#endif
    return count < 1 ? 1 : (uint32_t)count;
}

#if !defined REFALAB_POSIX && !defined REFALAB_APPLE
static unsigned __stdcall command_thread(void *command)
{
    return (unsigned)system((const char *)command);
}

// Runs the commands, at most jobs at the same time, each one by system() in its own thread; the status of a command
// that could not be started is -1.
static void run_commands(char **commands, int64_t *statuses, size_t count, size_t jobs)
{
    HANDLE running[MAX_JOBS];
    size_t command_of[MAX_JOBS];
    size_t next = 0, active = 0;
    while (next < count || active > 0)
    {
        while (next < count && active < jobs)
        {
            HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, command_thread, commands[next], 0, NULL);
            if (thread == NULL)
                statuses[next++] = -1;
            else
            {
                running[active] = thread;
                command_of[active++] = next++;
            }
        }
        if (active == 0)
            continue;
        const DWORD ended = WaitForMultipleObjects((DWORD)active, running, FALSE, INFINITE);
        if (ended >= WAIT_OBJECT_0 + (DWORD)active)
            refal_abort_end("System_Parallel: cannot wait for a command");
        const size_t i = ended - WAIT_OBJECT_0;
        DWORD code = (DWORD)-1;
        GetExitCodeThread(running[i], &code);
        CloseHandle(running[i]);
        statuses[command_of[i]] = (int32_t)code;
        running[i] = running[--active];
        command_of[i] = command_of[active];
    }
}
#else
// Runs the commands, at most jobs at the same time, each one by sh in its own process (as system() does). The status is
// that of System: the exit code, 128 + the number of the signal, -1 when the command could not be started.
static void run_commands(char **commands, int64_t *statuses, size_t count, size_t jobs)
{
    pid_t running[MAX_JOBS];
    size_t command_of[MAX_JOBS];
    size_t next = 0, active = 0;
    while (next < count || active > 0)
    {
        while (next < count && active < jobs)
        {
            const pid_t pid = fork();
            if (pid == 0)
            {
                execl("/bin/sh", "sh", "-c", commands[next], (char *)NULL);
                _exit(127);
            }
            if (pid < 0)
                statuses[next++] = -1;
            else
            {
                running[active] = pid;
                command_of[active++] = next++;
            }
        }
        if (active == 0)
            continue;
        int status = 0;
        const pid_t pid = waitpid(-1, &status, 0);
        if (pid < 0)
        {
            if (errno == EINTR)
                continue;
            refal_abort_end("System_Parallel: cannot wait for a command");
        }
        for (size_t i = 0; i < active; i++)
            if (running[i] == pid)
            {
                statuses[command_of[i]] = WIFEXITED(status) ? WEXITSTATUS(status)
                                          : WIFSIGNALED(status) ? 128 + WTERMSIG(status)
                                                                : -1;
                running[i] = running[--active];
                command_of[i] = command_of[active];
                break;
            }
    }
}
#endif

// System_Parallel: <System_Parallel s.Jobs (e.Command1) (e.Command2) ...> - runs the commands as System does, at most s.Jobs at
// the same time (0 - the number of processors, at most 64); all of them are run, a failure of one does not stop the
// others. The result is the status of each command in structure brackets, in the order of the commands.
// FAIL for another argument or for a command longer than 8191 characters.
static void system_parallel_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    if (current_argument == refal.next_argument || current_argument->tag != TAGN)
    {
        refal.upshot = 2;
        return;
    }
    size_t jobs = gcoden(current_argument);
    T_LINKCB *first_command = current_argument->next;
    size_t count = 0;
    for (current_argument = first_command; current_argument != refal.next_argument; count++)
    {
        if (current_argument->tag != TAGLB)
        {
            refal.upshot = 2;
            return;
        }
        current_argument = current_argument->info.codep->next;
    }
    if (count == 0)
        return;
    char **commands = calloc(count, sizeof *commands);
    int64_t *statuses = calloc(count, sizeof *statuses);
    if (commands == NULL || statuses == NULL)
        refal_abort_end("System_Parallel: malloc error");
    current_argument = first_command;
    bool valid = true;
    for (size_t i = 0; valid && i < count; i++)
    {
        char command[MAX_COMMAND + 1];
        const T_LINKCB *right_bracket = current_argument->info.codep;
        if (get_string_expression(command, MAX_COMMAND, current_argument->next, right_bracket) != right_bracket)
        {
            refal.upshot = 2;
            valid = false;
        }
        else
        {
            commands[i] = malloc(strlen(command) + 1);
            if (commands[i] == NULL)
                refal_abort_end("System_Parallel: malloc error");
            strcpy(commands[i], command);
            current_argument = right_bracket->next;
        }
    }
    // A status takes at most 4 cells: ( - N ). The cells that the argument lacks are taken from the free memory into
    // the result (section 3.20 of the documentation), and only after that the cells of the argument are used. When there
    // are no free cells, the argument is not changed and no command is run.
    size_t available = 0;
    T_LINKCB *last_taken = refal.previous_argument;
    while (last_taken->next != refal.next_argument && available < 4 * count)
    {
        last_taken = last_taken->next;
        available++;
    }
    if (valid && extended_insert_from_free_memory(refal.previous_result, 4 * count - available))
    {
        if (jobs == 0)
            jobs = processors();
        if (jobs > MAX_JOBS)
            jobs = MAX_JOBS;
        fflush(stdout); // keep the order of the output of the program and of the commands
        run_commands(commands, statuses, count, jobs);
        transplantation(refal.next_result->previous, refal.previous_argument, last_taken->next);
        T_LINKCB *last = refal.previous_result;
        for (size_t i = 0; i < count; i++)
        {
            T_LINKCB *left_bracket = last->next;
            T_LINKCB *cell = left_bracket->next;
            int64_t status = statuses[i];
            if (status < 0)
            {
                cell->tag = TAGO;
                cell->info.code = NULL;
                cell->info.infoc = '-';
                cell = cell->next;
                status = -status;
            }
            cell->tag = TAGN;
            cell->info.code = NULL;
            pcoden(cell, (uint32_t)status);
            T_LINKCB *right_bracket = cell->next;
            left_bracket->tag = TAGLB;
            left_bracket->info.codep = right_bracket;
            right_bracket->tag = TAGRB;
            right_bracket->info.codep = left_bracket;
            last = right_bracket;
        }
        // the cells that are not needed leave the result
        transplantation(refal.previous_argument, last, refal.next_result);
    }
    for (size_t i = 0; i < count; i++)
        free(commands[i]);
    free(commands);
    free(statuses);
    return;
}
char system_parallel_0[] = {Z7 'S', 'Y', 'S', 'T', 'E', 'M', '_', 'P', 'A', 'R', 'A', 'L', 'L', 'E', 'L', (char)15};
G_L_B uint8_t refalab_system_parallel = '\122';
void (*system_parallel_1)(void) = system_parallel_;

// Exit: <Exit v.N> - ends the program with the exit code N (a macrodigit, maybe with a sign).
// FAIL for any other argument.
static void exit_(void)
{
    do
    {
        const T_LINKCB *current_argument = refal.previous_argument->next;
        const char sign = current_argument->info.infoc;
        int64_t sign_digit = 1;
        if (current_argument->tag == TAGO && (sign == '-' || sign == '+'))
        {
            current_argument = current_argument->next;
            if (sign == '-')
                sign_digit = -1;
        }
        if (current_argument->next != refal.next_argument || current_argument->tag != TAGN)
            break;
        const int64_t exit_code = sign_digit * gcoden(current_argument);
        exit((int)exit_code);
        return;
    } while (false);
    refal.upshot = 2;
    return;
}
char exit_0[] = {Z4 'E', 'X', 'I', 'T', (char)4};
G_L_B uint8_t refalab_exit = '\122';
void (*exit_1)(void) = exit_;

// Get_env: <Get_env e.Name> - the value of the environment variable as characters;
// the symbol NULL when it is not set. The extra cells are counted with the cells of the name.
static void get_env_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    char environment_name[32768];
    current_argument = get_string_expression(environment_name, 32767, current_argument, refal.next_argument);
    if (current_argument != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    const char *environment_value = getenv(environment_name);
    if (environment_value == NULL)
    {
        refal.previous_argument->info.codef = &refalab_null;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    }
    const int32_t need_yet_result = (int32_t)strlen(environment_value) - ((int32_t)strlen(environment_name) + 1);
    if (need_yet_result > 0)
        if (!extended_insert_from_free_memory(refal.next_result, (size_t)need_yet_result))
            return;
    T_LINKCB *last_environment_value_argument = set_string_expression(environment_value, refal.next_result);
    if (last_environment_value_argument != NULL)
        transplantation(refal.previous_result, refal.next_result, last_environment_value_argument->next);
    return;
}
char get_env_0[] = {Z7 'G', 'E', 'T', '_', 'E', 'N', 'V', (char)7};
G_L_B uint8_t refalab_get_env = '\122';
void (*get_env_1)(void) = get_env_;

// Get_bitness: <Get_bitness> - 32 or 64, the size of a pointer in bits. FAIL if there is an argument.
static void get_bitness_(void)
{
    if (refal.previous_argument->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    refal.previous_argument->tag = TAGN;
    refal.previous_argument->info.code = NULL;
    pcoden(refal.previous_argument, (uint32_t)(LBLL * 8));
    transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
}
char get_bitness_0[] = {Z3 'G', 'E', 'T', '_', 'B', 'I', 'T', 'N', 'E', 'S', 'S', (char)11};
G_L_B uint8_t refalab_get_bitness = '\122';
void (*get_bitness_1)(void) = get_bitness_;

// The labels of the empty functions X86, X86_64, ARM and ARM64, which Get_arch returns as symbols.
char x86_0[] = {Z3 'X', '8', '6', (char)3};
G_L_B uint8_t refalab_x86 = '\002';

char x86_64_0[] = {Z6 'X', '8', '6', '_', '6', '4', (char)6};
G_L_B uint8_t refalab_x86_64 = '\002';

char arm_0[] = {Z3 'A', 'R', 'M', (char)3};
G_L_B uint8_t refalab_arm = '\002';

char arm64_0[] = {Z5 'A', 'R', 'M', '6', '4', (char)5};
G_L_B uint8_t refalab_arm64 = '\002';

// Get_arch: <Get_arch> - the label X86, X86_64, ARM, ARM64 or NULL (another one), the processor architecture for which
// the library is compiled. FAIL if there is an argument.
static void get_arch_(void)
{
    if (refal.previous_argument->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
#if defined(__aarch64__) || defined(__arm64ec__)
    refal.previous_argument->info.codef = &refalab_arm64;
#elif defined(__x86_64__)
    refal.previous_argument->info.codef = &refalab_x86_64;
#elif defined(__i386__)
    refal.previous_argument->info.codef = &refalab_x86;
#elif defined(__arm__)
    refal.previous_argument->info.codef = &refalab_arm;
#else
    refal.previous_argument->info.codef = &refalab_null;
#endif
    transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
}
char get_arch_0[] = {Z0 'G', 'E', 'T', '_', 'A', 'R', 'C', 'H', (char)8};
G_L_B uint8_t refalab_get_arch = '\122';
void (*get_arch_1)(void) = get_arch_;

// Get_clang_target: <Get_clang_target> - the target of clang with which the library is compiled, as "clang -v" shows
// it; build_refalab.c gives it by -DCLANG_TARGET_TRIPLE. FAIL if there is an argument.
#ifndef CLANG_TARGET_TRIPLE
#define CLANG_TARGET_TRIPLE "unknown-target"
#endif
static void get_clang_target_(void)
{
    if (refal.previous_argument->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    static const char triple[] = CLANG_TARGET_TRIPLE; // never empty, its length is known at the compilation
    if (!extended_insert_from_free_memory(refal.next_result, sizeof triple - 1))
        return;
    transplantation(refal.previous_result, refal.next_result, set_string_expression(triple, refal.next_result)->next);
}
char get_clang_target_0[] = {Z0 'G', 'E', 'T', '_', 'C', 'L', 'A', 'N', 'G', '_', 'T', 'A', 'R', 'G', 'E', 'T', (char)16};
G_L_B uint8_t refalab_get_clang_target = '\122';
void (*get_clang_target_1)(void) = get_clang_target_;

// Change_dir: <Change_dir e.Dir> - changes the current directory. The result is empty on
// success and the text of the system error message otherwise.
static void change_dir_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_argument = get_string_expression(directory_name, MAX_PATHFILENAME, current_argument, refal.next_argument);
    if (current_argument != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    const int change_directory_result = chdir(directory_name);
    if (change_directory_result == -1)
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
char change_dir_0[] = {Z2 'C', 'H', 'A', 'N', 'G', 'E', '_', 'D', 'I', 'R', (char)10};
G_L_B uint8_t refalab_change_dir = '\122';
void (*change_dir_1)(void) = change_dir_;

// Get_current_dir: <Get_current_dir> - the current directory as characters; empty when
// it is unknown. FAIL when there is an argument.
static void get_current_dir_(void)
{
    if (refal.previous_argument->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    char *get_current_directory_result = getcwd(NULL, 0);
    if (get_current_directory_result == NULL)
        return;
    if (extended_insert_from_free_memory(refal.next_result, strlen(get_current_directory_result) - 1))
    {
        set_string_expression(get_current_directory_result, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, refal.next_argument);
    }
    free(get_current_directory_result);
    return;
}
char get_current_dir_0[] = {Z7 'G', 'E', 'T', '_', 'C', 'U', 'R', 'R', 'E', 'N', 'T', '_', 'D', 'I', 'R', (char)15};
G_L_B uint8_t refalab_get_current_dir = '\122';
void (*get_current_dir_1)(void) = get_current_dir_;

// The absolute path of the file or directory with all symbolic links, "." and ".." resolved, in a new string
// (free() it); NULL when it cannot be resolved (there is no such file).
static char *resolve_path(const char *file_name)
{
#if defined REFALAB_POSIX || defined REFALAB_APPLE
    return realpath(file_name, NULL);
#else
    // Windows: the final path of the opened file. FILE_FLAG_BACKUP_SEMANTICS lets a directory be opened, access 0 only
    // asks for the information about the file. The path has the prefix \\?\ (\\?\UNC\ for a network path).
    HANDLE file = CreateFileA(file_name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return NULL;
    const DWORD flags = FILE_NAME_NORMALIZED | VOLUME_NAME_DOS;
    const DWORD size = GetFinalPathNameByHandleA(file, NULL, 0, flags);
    char *final_path = size == 0 ? NULL : malloc((size_t)size + 1);
    if (final_path != NULL)
    {
        const DWORD length = GetFinalPathNameByHandleA(file, final_path, size + 1, flags);
        if (length == 0 || length > size)
        {
            free(final_path);
            final_path = NULL;
        }
    }
    CloseHandle(file);
    if (final_path == NULL)
        return NULL;
    if (strncmp(final_path, "\\\\?\\UNC\\", 8) == 0)
    {
        final_path[6] = '\\'; // \\?\UNC\server\share -> \\server\share
        memmove(final_path + 2, final_path + 8, strlen(final_path + 8) + 1);
    }
    else if (strncmp(final_path, "\\\\?\\", 4) == 0)
        memmove(final_path, final_path + 4, strlen(final_path + 4) + 1);
    return final_path;
#endif
}

// Real_Path: <Real_Path e.FileName> - the absolute path of the file or directory with all symbolic links (also
// junctions on Windows), "." and ".." resolved; the symbol NULL when it cannot be resolved (there is no such file).
// POSIX and Apple: realpath(). Windows: GetFinalPathNameByHandle(); the letters are of the real case, '\' separates.
static void real_path_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    char file_name[MAX_PATHFILENAME + 1];
    current_argument = get_string_expression(file_name, MAX_PATHFILENAME, current_argument, refal.next_argument);
    if (current_argument != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    char *real_path_result = resolve_path(file_name);
    if (real_path_result == NULL)
    {
        refal.previous_argument->info.codef = &refalab_null;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
        return;
    }
    // The cells of the function and of the argument are free for the result, the others are inserted
    const int32_t need_yet_result = (int32_t)strlen(real_path_result) - ((int32_t)strlen(file_name) + 1);
    if (need_yet_result <= 0 || extended_insert_from_free_memory(refal.next_result, (size_t)need_yet_result))
    {
        T_LINKCB *last_result_argument = set_string_expression(real_path_result, refal.next_result);
        transplantation(refal.previous_result, refal.next_result, last_result_argument->next);
    }
    free(real_path_result);
    return;
}
char real_path_0[] = {Z1 'R', 'E', 'A', 'L', '_', 'P', 'A', 'T', 'H', (char)9};
G_L_B uint8_t refalab_real_path = '\122';
void (*real_path_1)(void) = real_path_;

// Adds the name to the growing array of names; 0 when there is no memory.
static int add_name(char ***names, size_t *count, size_t *capacity, const char *name)
{
    if (*count == *capacity)
    {
        const size_t new_capacity = *capacity == 0 ? 16 : *capacity * 2;
        char **new_names = realloc(*names, new_capacity * sizeof(char *));
        if (new_names == NULL)
            return 0;
        *names = new_names;
        *capacity = new_capacity;
    }
    char *copy = malloc(strlen(name) + 1);
    if (copy == NULL)
        return 0;
    strcpy(copy, name);
    (*names)[(*count)++] = copy;
    return 1;
}

static int compare_names(const void *first, const void *second)
{
    return strcmp(*(char *const *)first, *(char *const *)second);
}

// The names of the files (not of the directories) of the directory: 1 on success, 0 when there is no memory,
// -1 when the name is empty, is not of a directory or the directory cannot be read.
static int read_directory(const char *directory_name, char ***names, size_t *count)
{
    size_t capacity = 0;
    int ok = 1;
    // On Windows the pattern of an empty name is the root of the disk, so it is checked on every platform.
    if (*directory_name == '\0')
        return -1;
#if defined REFALAB_POSIX || defined REFALAB_APPLE
    DIR *directory = opendir(directory_name);
    if (directory == NULL)
        return -1;
    const struct dirent *entry;
    // readdir returns NULL both at the end and on an error, only an error sets errno
    while (ok == 1 && (errno = 0, entry = readdir(directory)) != NULL)
    {
        char file_name[2 * MAX_PATHFILENAME + 2];
        struct stat info;
        snprintf(file_name, sizeof(file_name), "%s/%s", directory_name, entry->d_name);
        // A removed file and a broken link are not files; another failure must not lose the file silently
        if (stat(file_name, &info) != 0)
            ok = errno == ENOENT || errno == ELOOP ? 1 : -1;
        else if (S_ISREG(info.st_mode))
            ok = add_name(names, count, &capacity, entry->d_name);
    }
    if (ok == 1 && errno != 0)
        ok = -1;
    closedir(directory);
#else
    char pattern[MAX_PATHFILENAME + 3];
    snprintf(pattern, sizeof(pattern), "%s\\*", directory_name);
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA(pattern, &data);
    // the root of an empty disk has no entries at all, even "." and ".."
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? 1 : -1;
    do
    {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            ok = add_name(names, count, &capacity, data.cFileName);
    } while (ok == 1 && FindNextFileA(find, &data));
    if (ok == 1 && GetLastError() != ERROR_NO_MORE_FILES)
        ok = -1;
    FindClose(find);
#endif
    return ok;
}

// List_Dir: <List_Dir e.DirName> - the names of the files of the directory, each one in structure brackets, sorted by
// the codes of the characters; empty when there are no files; the symbol NULL when the name is empty, is not of a
// directory or the directory cannot be read.
static void list_dir_(void)
{
    T_LINKCB *current_argument = refal.previous_argument->next;
    char directory_name[MAX_PATHFILENAME + 1];
    current_argument = get_string_expression(directory_name, MAX_PATHFILENAME, current_argument, refal.next_argument);
    if (current_argument != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    char **names = NULL;
    size_t count = 0;
    const int read_result = read_directory(directory_name, &names, &count);
    // upshot 3 is only for a lack of free cells (the step is repeated), not of the memory of the system
    if (read_result == 0)
        refal_abort_end("List_Dir: malloc or realloc error");
    else if (read_result < 0)
    {
        refal.previous_argument->info.codef = &refalab_null;
        transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
    }
    else if (count != 0)
    {
        qsort(names, count, sizeof(char *), compare_names);
        size_t cells = 0;
        for (size_t i = 0; i < count; i++)
            cells += strlen(names[i]) + 2;
        // The cells of the function and of the argument are free for the result, the others are inserted
        const size_t argument_cells = strlen(directory_name) + 1;
        if (cells <= argument_cells || extended_insert_from_free_memory(refal.next_result, cells - argument_cells))
        {
            T_LINKCB *last = refal.next_result;
            for (size_t i = 0; i < count; i++)
            {
                T_LINKCB *left_bracket = last->next;
                T_LINKCB *right_bracket = set_string_expression(names[i], left_bracket)->next;
                left_bracket->tag = TAGLB;
                left_bracket->info.codep = right_bracket;
                right_bracket->tag = TAGRB;
                right_bracket->info.codep = left_bracket;
                last = right_bracket;
            }
            transplantation(refal.previous_result, refal.next_result, last->next);
        }
    }
    for (size_t i = 0; i < count; i++)
        free(names[i]);
    free(names);
    return;
}
char list_dir_0[] = {Z0 'L', 'I', 'S', 'T', '_', 'D', 'I', 'R', (char)8};
G_L_B uint8_t refalab_list_dir = '\122';
void (*list_dir_1)(void) = list_dir_;

// Step: <Step> - the number of the finished steps of the current process (the field step
// of the status table). FAIL when there is an argument.
static void step_(void)
{
    if (refal.previous_argument->next != refal.next_argument)
    {
        refal.upshot = 2;
        return;
    }
    refal.previous_argument->tag = TAGN;
    refal.previous_argument->info.code = NULL;
    pcoden(refal.previous_argument, refal.current_status_table->step);
    transplantation(refal.previous_result, refal.previous_argument->previous, refal.previous_argument->next);
    return;
}
char step_0[] = {Z4 'S', 'T', 'E', 'P', (char)4};
G_L_B uint8_t refalab_step = '\122';
void (*step_1)(void) = step_;

//---------  end of file xsystem.c  -----------
