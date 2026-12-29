// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-29
// https://github.com/Aleksandr3Bocharov/refalab

//////////////////////////////////////////////////////////////////////////////
// build_refalab.c - builds and installs the RefalAB system. It needs only clang and ar, no scripts.
//
// Compile it on the system that it is for:
//     Windows:     clang build_refalab.c -o build_refalab_windows.exe
//     POSIX:       clang build_refalab.c -o build_refalab_posix
//     Apple:       clang build_refalab.c -o build_refalab_apple
// The environment is chosen by the macros of the compiler: _WIN32, __APPLE__ or __unix__.
//
// Commands (run from the root of RefalAB):
//     (none)         build the release variant
//     all            build the release and the debug variants
//     rebuild [all]  remove all that was built for the target, then build
//     install [all]  install the release variant (all: both variants); nothing is built
//     uninstall      remove the installation
//     test [all]     run the tests of tests/ with the installed refalabb (all: both variants)
//     clean          remove build/, bin/, lib/ and include/, and build/ and bin/ of the tests
//     help           print the usage (also: -h, --help)
// The option -j N sets the number of modules compiled at the same time (default: the number of processors, at most 64:
// a greater value is reduced to 64). It acts
// only on the build (no command, all, rebuild [all]); the other commands accept it and ignore it.
//
// Parallel build. The modules that are out of date are queued and compiled together before the step that needs them
// (a library or an executable file). Windows runs each command in its own thread, POSIX and Apple in its own process,
// so no library of threads is needed to compile this program. The output of a command is printed when it ends. After
// a failed command no other command is started, those that are running are finished.
//
// Directories. <target> is <os>-<architecture> of the code that clang builds, for example posix-x86_64; each target
// has its own files. <os> is windows, apple or posix; <architecture> is x86, x86_64, arm, arm64, unknown32 or unknown64.
//     build/<variant>/<target>/   intermediate files and stamps, <variant> is release or debug
//     bin/<target>/               refalabc, refalabb; on Windows also refalabdll.dll
//     lib/<target>/               librefalab.a and the dynamic library (on Windows its import library)
//     lib/<target>/obj/           the objects of the initiator and of the debugger
//     include/<target>/           refalab.h, a copy of src/include/refalab.h
// The files of the debug variant have the suffix _dbg.
//
// Incremental build. A step is done again if
//     - its output is missing or is not newer than one of its inputs (for C: the headers found by clang -MMD);
//     - its output is newer than its stamp, that is, something else wrote it;
//     - the stamp differs: the command, the version, target or thread model of clang, or the text of a source or header.
// The stamp is removed before a step and written after its success, so a failed or interrupted step is repeated.
//
// Installation. The built files are only staged: RefalAB works from its installation, where bin/, lib/ and
// include/ have no <target> directories. There is one installation:
//     Windows:      %LOCALAPPDATA%\Programs\RefalAB; its bin can be added to the PATH of the user
//     POSIX, Apple: /opt/refalab with symbolic links in /usr/local/bin; needs sudo
// The new installation is copied to <dir>.new and replaces the old one by a rename, so a failure leaves the old
// installation as it was. If the directory cannot be renamed (on Windows a running program or a terminal that watches
// the directories of PATH holds it), the files are replaced one by one, the files in use are put aside as *.old. Only a directory that is an
// installation of RefalAB is replaced or removed: it has the file .refalab (written first by install and removed
// last) or bin/refalabc. Another directory is never touched. install warns if the build is out of date.
//
// Tests. Each folder of tests/ with refalab.prj is a RefalAB program. test builds and runs it with the installed
// refalabb (in the debug variant: refalabb --debug), gives it tests/<name>/input.txt (if there is no such file, the
// program has no input) and compares its output (stdout) with tests/<name>/expected.txt. Nothing else is compared: the
// exit code is always 0 and the trace of the debug variant (stderr) has the addresses. What is not compared:
//     - the lines of the builder (refalabc, clang, link, up to date) at the beginning;
//     - the lines Elapsed time = ...;
//     - the number of bytes in the lines List memory count = N (M bytes): it depends on the size of a pointer (32 or 64 bits),
//       so it is replaced by ? (the number of the links, N, is compared);
//     - in the debug variant, the report of the debugger (from the text Concretization is executed to the end).
// The filtered output of the run is in build/test/<variant>/<target>/<name>.actual: after a check by eye it can be copied
// to tests/<name>/expected.txt. test warns if the build or the installation is out of date.
//
// Files and directories are handled by C code, because cmd.exe has no mkdir -p, cp and rm.
//////////////////////////////////////////////////////////////////////////////

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

// REFALAB_POSIX and REFALAB_APPLE are set here by the system; -D of them in the command of the compilation is ignored.
#undef REFALAB_POSIX
#undef REFALAB_APPLE
#if defined(_WIN32)
// Windows: none of them
#elif defined(__APPLE__)
#define REFALAB_APPLE
#elif defined(__unix__)
#define REFALAB_POSIX
#else
#error "unsupported operating system"
#endif

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
#include <direct.h>
#include <process.h>
#include <windows.h>
#define popen _popen
#define pclose _pclose
#define MKDIR(path) _mkdir(path)
#define GETCWD(buf, size) _getcwd(buf, size)
#define RMDIR(path) _rmdir(path)
#define LSTAT(path, st) stat(path, st) // no symbolic links to care about on Windows
#define EXE ".exe"                      // the suffix of the executables
#define PLATFORM_CFLAGS ""              // no -DREFALAB_POSIX and no -DREFALAB_APPLE on Windows
#define PLATFORM_LFLAGS "-pthread -static " // the linker flags of the compiler
#define SELF "build_refalab_windows"      // the name of this program in the messages
#define PLATFORM_SRC "xplatform_windows"    // the platform module built as xplatform.o
#define OTHER_PLATFORM_SRC1 "xplatform_posix" // the platform modules of the other platforms are not built
#define OTHER_PLATFORM_SRC2 "xplatform_apple"
#elif defined(REFALAB_APPLE)
#include <sys/wait.h>
#include <unistd.h>
#define MKDIR(path) mkdir(path, 0755)
#define GETCWD(buf, size) getcwd(buf, size)
#define RMDIR(path) rmdir(path)
#define LSTAT(path, st) lstat(path, st) // a symbolic link is removed, never followed
#define EXE ""
#define PLATFORM_CFLAGS " -DREFALAB_APPLE"
#define PLATFORM_LFLAGS ""
#define SELF "build_refalab_apple"
#define PLATFORM_SRC "xplatform_apple"
#define OTHER_PLATFORM_SRC1 "xplatform_windows"
#define OTHER_PLATFORM_SRC2 "xplatform_posix"
#else
#include <sys/wait.h>
#include <unistd.h>
#define MKDIR(path) mkdir(path, 0755)
#define GETCWD(buf, size) getcwd(buf, size)
#define RMDIR(path) rmdir(path)
#define LSTAT(path, st) lstat(path, st) // a symbolic link is removed, never followed
#define EXE ""
#define PLATFORM_CFLAGS " -DREFALAB_POSIX"
#define PLATFORM_LFLAGS ""
#define SELF "build_refalab_posix"
#define PLATFORM_SRC "xplatform_posix"
#define OTHER_PLATFORM_SRC1 "xplatform_windows"
#define OTHER_PLATFORM_SRC2 "xplatform_apple"
#endif

// Is the source file the platform module of another platform
#define IS_OTHER_PLATFORM(name) \
    (strcmp(name, OTHER_PLATFORM_SRC1 ".ref") == 0 || strcmp(name, OTHER_PLATFORM_SRC2 ".ref") == 0)

#define CMD_SIZE 8192
#define MAX_FILES 256

// The build variant: release or debug
typedef struct
{
    const char *name;    // "release" / "debug"
    const char *suffix;  // "" / "_dbg"
    const char *cflags;  // flags of the C compiler (the platform flags are added)
    const char *llflags; // flags of clang for the LLVM IR of a RefalAB module
} variant_t;

static const variant_t variants[] = {
    {"release", "", "-pipe -Wall -O2", "-O2 -Wno-override-module"},
    {"debug", "_dbg", "-pipe -Wall -O0 -g -DREFALAB_DEBUG", "-O0 -g -Wno-override-module"}};

// The defines with the version, the target and the thread model of clang
static char clang_defs[512];

// The target of RefalAB, <os>-<architecture>: the name of its directories
static char target_dir[32];

static void fail(const char *what, const char *path)
{
    fprintf(stderr, "build: %s: %s\n", what, path);
    exit(1);
}

// Print and execute a command; stop the build if it fails.
// On Windows the command goes to cmd.exe, which takes '/' for an option
// delimiter, so the slashes of the paths are replaced with backslashes.
static void native_command(char *cmd, size_t size, const char *command)
{
    snprintf(cmd, size, "%s", command);
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    for (char *p = cmd; *p != '\0'; p++)
        if (*p == '/')
            *p = '\\';
#endif
}

static void print_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return;
    char line[1024];
    while (fgets(line, sizeof line, f) != NULL)
        fputs(line, stderr);
    fclose(f);
}

static void run(const char *command)
{
    char cmd[CMD_SIZE];
    native_command(cmd, sizeof cmd, command);
    printf("%s\n", cmd);
    fflush(stdout);
    if (system(cmd) != 0)
        fail("command failed", cmd);
}

// Copy the token (up to a white space) from s to dst
static void copy_token(char *dst, size_t size, const char *s)
{
    size_t n = 0;
    while (s[n] != '\0' && !isspace((unsigned char)s[n]) && n + 1 < size)
    {
        dst[n] = s[n];
        n++;
    }
    dst[n] = '\0';
}

// Set target_dir by the macros that clang predefines. The order of the architectures is that of get_arch_ in xsystem.c.
static void detect_target(void)
{
#if defined(REFALAB_POSIX) || defined(REFALAB_APPLE)
    const char *command = "clang -dM -E -x c /dev/null";
#else
    const char *command = "clang -dM -E -x c NUL";
#endif
    static const char *const names[] = {"_WIN32", "__APPLE__", "__aarch64__", "__arm64ec__", "__x86_64__", "__i386__",
                                        "__arm__", "__unix__"};
    int defined[8] = {0};
    int pointer = 0;
    char line[512], name[128], value[128];
    FILE *p = popen(command, "r");
    if (p == NULL)
        fail("cannot run", command);
    while (fgets(line, sizeof line, p) != NULL)
    {
        if (sscanf(line, "#define %127s %127s", name, value) != 2)
            continue;
        for (int i = 0; i < 8; i++)
            if (strcmp(name, names[i]) == 0)
                defined[i] = 1;
        if (strcmp(name, "__SIZEOF_POINTER__") == 0)
            pointer = atoi(value);
    }
    if (pclose(p) != 0 || (pointer != 4 && pointer != 8))
        fail("cannot get the macros of clang", command);
    if (!defined[0] && !defined[1] && !defined[7])
        fail("unsupported operating system of clang", command);
    const char *os = defined[0] ? "windows" : defined[1] ? "apple"
                                                         : "posix";
    const char *arch = defined[2] || defined[3] ? "arm64" : defined[4] ? "x86_64"
                                                        : defined[5]   ? "x86"
                                                        : defined[6]   ? "arm"
                                                        : pointer == 4 ? "unknown32"
                                                                       : "unknown64";
    // the flags of this program are for its own system, so clang must build for the same one
#if defined(REFALAB_APPLE)
    const char *own_os = "apple";
#elif defined(REFALAB_POSIX)
    const char *own_os = "posix";
#else
    const char *own_os = "windows";
#endif
    if (strcmp(os, own_os) != 0)
        fail("build_refalab is for another system than clang builds for", os);
    snprintf(target_dir, sizeof target_dir, "%s-%s", os, arch);
}

// Get the version, the target and the thread model from the output of "clang -v", and the target of RefalAB
static void detect_clang(void)
{
    char line[512], version[128] = "", target[128] = "", thread_model[128] = "";
    FILE *p = popen("clang -v 2>&1", "r");
    if (p == NULL)
        fail("cannot run", "clang -v");
    while (fgets(line, sizeof line, p) != NULL)
    {
        const char *s = strstr(line, "clang version ");
        if (s != NULL && version[0] == '\0')
            copy_token(version, sizeof version, s + strlen("clang version "));
        else if (strncmp(line, "Target: ", 8) == 0)
            copy_token(target, sizeof target, line + 8);
        else if (strncmp(line, "Thread model: ", 14) == 0)
            copy_token(thread_model, sizeof thread_model, line + 14);
    }
    pclose(p);
    if (version[0] == '\0')
        fail("clang is not found", "clang -v");
    if (target[0] == '\0')
        fail("cannot get the target of clang", "clang -v");
    if (strcmp(thread_model, "posix") != 0)
        fail("RefalAB needs clang with the thread model posix, but it is", thread_model);
    detect_target();
    // -DNAME="\"value\"" is understood by sh and by cmd.exe alike
    snprintf(clang_defs, sizeof clang_defs,
             "-DCLANG_VERSION=\"\\\"%s\\\"\" -DCLANG_TARGET_TRIPLE=\"\\\"%s\\\"\" -DCLANG_THREAD_MODEL=\"\\\"%s\\\"\"",
             version, target, thread_model);
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// Collect the names of the files of a directory with the given extension (sorted)
static int list_files(const char *dir, const char *ext, char *names[])
{
    int n = 0;
    size_t el = strlen(ext);
    DIR *d = opendir(dir);
    if (d == NULL)
        fail("cannot open the directory (run it from the root of RefalAB)", dir);
    for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
    {
        size_t l = strlen(e->d_name);
        if (l > el && strcmp(e->d_name + l - el, ext) == 0 && n < MAX_FILES)
            names[n++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(char *), cmp_names);
    return n;
}

static void free_names(char *names[], int n)
{
    for (int i = 0; i < n; i++)
        free(names[i]);
}

// The modification time of a file in the units of the platform, 0 if there is no file.
// The times are compared only with each other. Seconds are too coarse: a change within a second would be missed.
static uint64_t mtime(const char *path)
{
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data))
        return 0;
    return (uint64_t)data.ftLastWriteTime.dwHighDateTime << 32 | data.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
#if defined(REFALAB_APPLE)
    return (uint64_t)st.st_mtimespec.tv_sec * 1000000000u + (uint64_t)st.st_mtimespec.tv_nsec;
#else
    return (uint64_t)st.st_mtim.tv_sec * 1000000000u + (uint64_t)st.st_mtim.tv_nsec;
#endif
#endif
}

// The contents of a file in a new string with the length in *size; NULL if the file cannot be read
static char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    size_t cap = 8192, n = 0;
    char *text = malloc(cap);
    while (text != NULL)
    {
        n += fread(text + n, 1, cap - 1 - n, f);
        if (n < cap - 1)
            break;
        cap *= 2;
        text = realloc(text, cap);
    }
    if (text == NULL)
        fail("out of memory", path);
    if (ferror(f))
        fail("cannot read the file", path);
    fclose(f);
    text[n] = '\0';
    if (size != NULL)
        *size = n;
    return text;
}

// Create a directory with all its parents (like mkdir -p)
static int dry = 0; // the check before install: nothing is created, written or removed (see the steps of the build)

static void make_dir(const char *path)
{
    if (dry)
        return;
    char buf[512];
    strncpy(buf, path, sizeof buf - 1);
    buf[sizeof buf - 1] = '\0';
    char *p = buf + 1;
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    // a drive is not a directory to create: _mkdir("C:") fails, but not with EEXIST
    if (isalpha((unsigned char)buf[0]) && buf[1] == ':' && buf[2] == '/' && buf[3] != '\0')
        p = buf + 3;
#endif
    for (;; p++)
    {
        if (*p == '/' || *p == '\0')
        {
            char c = *p;
            *p = '\0';
            struct stat st;
            // an existing directory is not an error, whatever errno says (a drive, a share)
            if (MKDIR(buf) != 0 && errno != EEXIST && !(stat(buf, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR))
                fail("cannot create the directory", buf);
            *p = c;
            if (c == '\0')
                break;
        }
    }
}

// Copy a file (like cp)
static void copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (in == NULL)
        fail("cannot open the file", from);
    FILE *out = fopen(to, "wb");
    if (out == NULL)
        fail("cannot create the file", to);
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            fail("cannot write the file", to);
    fclose(in);
    fclose(out);
}

// Remove a file or a directory with its contents (like rm -rf); a missing path is not an error
static void remove_tree(const char *path)
{
    struct stat st;
    if (LSTAT(path, &st) != 0)
        return;
    if (S_ISDIR(st.st_mode))
    {
        DIR *d = opendir(path);
        if (d == NULL)
            fail("cannot open the directory", path);
        for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
        {
            char sub[1024];
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
            remove_tree(sub);
        }
        closedir(d);
        if (RMDIR(path) != 0)
            fail("cannot remove the directory", path);
    }
    else if (remove(path) != 0)
        fail("cannot remove the file", path);
}

//////////////////////////////////////////////////////////////////////////////
// The steps of the incremental build
//////////////////////////////////////////////////////////////////////////////

// The path build/<variant>/<target>/<sub>
static void build_path(char *path, size_t size, const variant_t *v, const char *sub)
{
    snprintf(path, size, "build/%s/%s/%s", v->name, target_dir, sub);
}

// The number of the steps done by this run
static int done_steps = 0;

// The check before install: the same steps as the build, but nothing is done, the steps that are out of date are counted
static int dry_count = 0;
static char dry_first[512];

#define MAX_INPUTS (MAX_FILES + 8)

// A step of the build: it makes the output from the inputs by the command
typedef struct
{
    char output[512];
    char output2[512];              // the second file made by the step, or empty
    char stamp[640];                // build/<variant>/<target>/stamp/<output>.stamp
    char command[CMD_SIZE];         // the command (or a description of the step) for the stamp
    char source[512];               // the source whose text goes to the stamp, or empty
    char deps[640];                 // the file of the dependencies written by clang -MMD -MF, or empty
    char inputs[MAX_INPUTS][512];   // the files the output depends on
    int ninputs;
} step_t;

static step_t step; // the steps are done one by one, one buffer is enough

// Start the description of a step
static void new_step(const variant_t *v, const char *output, const char *command)
{
    char name[512], dir[512], prefix[512];
    memset(&step, 0, sizeof step);
    snprintf(step.output, sizeof step.output, "%s", output);
    snprintf(step.command, sizeof step.command, "%s", command);
    // the name of the stamp is the output without the prefix of the build directory
    build_path(prefix, sizeof prefix, v, "");
    snprintf(name, sizeof name, "%s", strncmp(output, prefix, strlen(prefix)) == 0 ? output + strlen(prefix) : output);
    for (char *p = name; *p != '\0'; p++)
        if (*p == '/')
            *p = '_';
    build_path(dir, sizeof dir, v, "stamp");
    make_dir(dir);
    snprintf(step.stamp, sizeof step.stamp, "%s/%s.stamp", dir, name);
}

static void add_input(const char *path)
{
    if (step.ninputs >= MAX_INPUTS)
        fail("too many files", path);
    snprintf(step.inputs[step.ninputs++], sizeof step.inputs[0], "%s", path);
}

// The FNV-1a hash of the contents of a file (and its length) added to the hash h
static uint64_t hash_file(const char *path, uint64_t h)
{
    size_t n = 0;
    char *text = read_file(path, &n);
    if (text == NULL)
        return (h ^ 0xffu) * 1099511628211u; // a missing file also changes the hash
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)text[i]) * 1099511628211u;
    for (size_t i = 0; i < sizeof n; i++)
        h = (h ^ ((n >> (8 * i)) & 0xffu)) * 1099511628211u;
    free(text);
    return h;
}

// Call visit for every file of the list of dependencies in the format of make: "target: file file \" and the
// continuation lines; "\ " and "\#" are a space and '#', "$$" is '$', another backslash is a part of the name.
static void each_dep(const char *deps, void (*visit)(const char *path, void *arg), void *arg)
{
    char *text = read_file(deps, NULL);
    if (text == NULL)
        return;
    char word[1024];
    size_t n = 0;
    int target = 1; // the words up to the one that ends with ':' are the target
    for (char *p = text;; p++)
    {
        if (*p == '\\' && (p[1] == ' ' || p[1] == '#'))
            p++;
        else if (*p == '$' && p[1] == '$')
            p++;
        else if (*p == '\\' && (p[1] == '\n' || p[1] == '\r'))
            continue;
        else if (*p == '\0' || isspace((unsigned char)*p))
        {
            if (n > 0)
            {
                word[n] = '\0';
                if (!target)
                    visit(word, arg);
                else if (word[n - 1] == ':')
                    target = 0;
                n = 0;
            }
            if (*p == '\0')
                break;
            continue;
        }
        if (n + 1 < sizeof word)
            word[n++] = *p;
    }
    free(text);
}

static void hash_dep(const char *path, void *arg)
{
    uint64_t *h = arg;
    *h = hash_file(path, *h);
}

static void newer_dep(const char *path, void *arg)
{
    uint64_t *newest = arg;
    uint64_t t = mtime(path);
    if (t == 0)
        t = UINT64_MAX; // a header has disappeared: the step must be done again
    if (t > *newest)
        *newest = t;
}

// The current stamp of the step
static void make_stamp(char *stamp, size_t size)
{
    uint64_t h = 14695981039346656037u;
    if (step.source[0] != '\0')
        h = hash_file(step.source, h);
    if (step.deps[0] != '\0')
        each_dep(step.deps, hash_dep, &h);
    snprintf(stamp, size, "%s\n%s\n%016llx\n", step.command, clang_defs, (unsigned long long)h);
}

// Is the step to be done
static int stale(void)
{
    uint64_t out = mtime(step.output), newest = 0;
    if (out == 0 || (step.output2[0] != '\0' && mtime(step.output2) == 0))
        return 1;
    for (int i = 0; i < step.ninputs; i++)
    {
        uint64_t t = mtime(step.inputs[i]);
        if (t == 0)
            return 1;
        if (t > newest)
            newest = t;
    }
    if (step.deps[0] != '\0')
    {
        if (mtime(step.deps) == 0)
            return 1;
        each_dep(step.deps, newer_dep, &newest);
    }
    // "not older" and not "newer": a change in the same tick of the clock of the file system is not missed
    if (newest >= out || out > mtime(step.stamp))
        return 1;
    char now[CMD_SIZE + 1024];
    make_stamp(now, sizeof now);
    char *old = read_file(step.stamp, NULL);
    int differs = old == NULL || strcmp(old, now) != 0;
    free(old);
    return differs;
}

// Returns 1 if the step must be done; then its stamp and outputs are removed, so that a failed or an
// interrupted step is done again (and ar makes a library without the removed modules)
static int begin_step(void)
{
    if (!stale())
        return 0;
    if (dry)
    {
        if (dry_count++ == 0)
            snprintf(dry_first, sizeof dry_first, "%s", step.output);
        return 0;
    }
    remove(step.stamp);
    remove(step.output);
    if (step.output2[0] != '\0')
        remove(step.output2);
    return 1;
}

// The step has been done: write its stamp
static void end_step(void)
{
    char now[CMD_SIZE + 1024];
    make_stamp(now, sizeof now);
    FILE *f = fopen(step.stamp, "wb");
    if (f == NULL || fputs(now, f) == EOF || fclose(f) != 0)
        fail("cannot write the file", step.stamp);
    done_steps++;
}

//////////////////////////////////////////////////////////////////////////////
// The queue of the compilations
//////////////////////////////////////////////////////////////////////////////

#define MAX_JOBS 64 // the limit of WaitForMultipleObjects
#define MAX_QUEUE (2 * MAX_FILES)

// The number of the commands run at the same time: the option -j
static int njobs = 0;

typedef struct
{
    step_t step;
    char log[512]; // the log of the compiler of RefalAB, printed after a failure; empty for clang
    char out[700]; // the output of the command, printed when it ends
} job_t;

static job_t *queue[MAX_QUEUE];
static int nqueue = 0;

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
typedef HANDLE process_t;

static unsigned __stdcall job_thread(void *command)
{
    return (unsigned)system((const char *)command);
}
#else
typedef pid_t process_t;
#endif

static int processors(void)
{
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    long n = (long)info.dwNumberOfProcessors;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
#endif
    return n < 1 ? 1 : n > MAX_JOBS ? MAX_JOBS : (int)n;
}

// Add the current step (begin_step has returned 1) to the queue
static void queue_step(const char *log)
{
    if (nqueue >= MAX_QUEUE)
        fail("too many files", step.output);
    job_t *job = calloc(1, sizeof *job);
    if (job == NULL)
        fail("out of memory", step.output);
    job->step = step;
    snprintf(job->log, sizeof job->log, "%s", log);
    snprintf(job->out, sizeof job->out, "%s.out", step.stamp);
    queue[nqueue++] = job;
}

// Start the command of a job; command must stay until the job ends
static process_t start_job(const job_t *job, char *command, size_t size)
{
    char cmd[CMD_SIZE], out[700];
    native_command(cmd, sizeof cmd, job->step.command);
    native_command(out, sizeof out, job->out);
    printf("%s\n", cmd);
    fflush(stdout);
    // the stdout of the compiler of RefalAB already goes to its log, here only stderr is taken
    snprintf(command, size, "%s %s %s%s", cmd, job->log[0] != '\0' ? "2>" : ">", out, job->log[0] != '\0' ? "" : " 2>&1");
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, job_thread, command, 0, NULL);
    if (thread == NULL)
        fail("cannot start a thread", cmd);
    return thread;
#else
    pid_t pid = fork();
    if (pid < 0)
        fail("cannot start a process", cmd);
    if (pid == 0)
    {
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    return pid;
#endif
}

// Wait for the end of one of the running commands: returns its index, *success is 1 if it has succeeded
static int wait_job(const process_t *running, int n, int *success)
{
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    DWORD w = WaitForMultipleObjects((DWORD)n, running, FALSE, INFINITE);
    if (w >= WAIT_OBJECT_0 + (DWORD)n)
        fail("cannot wait for a command", SELF);
    int i = (int)(w - WAIT_OBJECT_0);
    DWORD code = 1;
    GetExitCodeThread(running[i], &code);
    CloseHandle(running[i]);
    *success = code == 0;
    return i;
#else
    for (;;)
    {
        int status = 0;
        pid_t pid = waitpid(-1, &status, 0);
        if (pid < 0)
        {
            if (errno == EINTR)
                continue;
            fail("cannot wait for a command", SELF);
        }
        for (int i = 0; i < n; i++)
            if (running[i] == pid)
            {
                *success = WIFEXITED(status) && WEXITSTATUS(status) == 0;
                return i;
            }
    }
#endif
}

// Compile all the queued modules, at most njobs at the same time; stop the build if a command fails
static void flush_queue(void)
{
    static char commands[MAX_JOBS][CMD_SIZE + 1024];
    static step_t current; // the step that is being described now is kept
    process_t running[MAX_JOBS];
    int job_of[MAX_JOBS], slot_of[MAX_JOBS], used[MAX_JOBS] = {0};
    int next = 0, n = 0, failed = 0;

    if (nqueue == 0)
        return;
    current = step;
    while (n > 0 || (next < nqueue && !failed))
    {
        while (n < njobs && next < nqueue && !failed)
        {
            int slot = 0;
            while (used[slot])
                slot++;
            used[slot] = 1;
            running[n] = start_job(queue[next], commands[slot], sizeof commands[slot]);
            job_of[n] = next++;
            slot_of[n++] = slot;
        }
        int success = 0;
        int i = wait_job(running, n, &success);
        job_t *job = queue[job_of[i]];
        print_file(job->out);
        remove(job->out);
        if (success)
        {
            step = job->step;
            end_step();
        }
        else
        {
            if (job->log[0] != '\0')
                print_file(job->log);
            fprintf(stderr, "build: command failed: %s\n", job->step.command);
            failed = 1;
        }
        used[slot_of[i]] = 0;
        n--;
        running[i] = running[n];
        job_of[i] = job_of[n];
        slot_of[i] = slot_of[n];
    }
    if (failed)
        exit(1);
    for (int i = 0; i < nqueue; i++)
        free(queue[i]);
    nqueue = 0;
    step = current;
}

// Do the step by one command, after all the queued compilations
static void do_step(void)
{
    flush_queue();
    if (begin_step())
    {
        run(step.command);
        end_step();
    }
}

// Compile a module in C: src -> obj with the headers found by clang
static void compile_c(const variant_t *v, const char *flags, const char *src, const char *obj)
{
    char cmd[CMD_SIZE], deps[640];
    new_step(v, obj, ""); // gives the name of the stamp, the file of the dependencies lies beside it
    snprintf(deps, sizeof deps, "%.*s.d", (int)(strlen(step.stamp) - strlen(".stamp")), step.stamp);
    snprintf(cmd, sizeof cmd, "clang %s%s" PLATFORM_CFLAGS " %s -MMD -MF %s -c %s -o %s", v->cflags, flags,
             clang_defs, deps, src, obj);
    new_step(v, obj, cmd);
    snprintf(step.source, sizeof step.source, "%s", src);
    snprintf(step.deps, sizeof step.deps, "%s", deps);
    add_input(src);
    if (begin_step())
        queue_step("");
}

// Copy the header for developers to include/<target>/, only if it differs: the programs of the users are not
// recompiled when nothing has changed in it
static void build_include(void)
{
    const char *from = "src/include/refalab.h";
    char to[256], dir[192];
    snprintf(to, sizeof to, "include/%s/refalab.h", target_dir);
    size_t fn = 0, tn = 0;
    char *f = read_file(from, &fn), *t = read_file(to, &tn);
    if (f == NULL)
        fail("cannot open the file (run it from the root of RefalAB)", from);
    if (dry)
    {
        if ((t == NULL || fn != tn || memcmp(f, t, fn) != 0) && dry_count++ == 0)
            snprintf(dry_first, sizeof dry_first, "%s", to);
    }
    else if (t == NULL || fn != tn || memcmp(f, t, fn) != 0)
    {
        printf("=== Copying the header for developers ===\n");
        snprintf(dir, sizeof dir, "include/%s", target_dir);
        make_dir(dir);
        copy_file(from, to);
        printf("%s -> %s\n", from, to);
        done_steps++;
    }
    free(f);
    free(t);
}

// The objects of the release compiler, filled by build_comp
static char compiler_objs[MAX_FILES][512];
static int ncompiler = 0;

// The command rebuild: remove all that was built for the target of clang in both variants, so that nothing old is
// left (for example the debug variant of an earlier "all"). The files of the other targets stay.
static void remove_artifacts(void)
{
    static const char *const out[] = {"bin", "lib", "include"};
    char path[512];
    printf("=== Removing the old build artifacts ===\n");
    for (int i = 0; i < 2; i++)
    {
        build_path(path, sizeof path, &variants[i], "");
        path[strlen(path) - 1] = '\0'; // drop the last '/'
        remove_tree(path);
        snprintf(path, sizeof path, "build/%s", variants[i].name);
        (void)RMDIR(path); // only if it is empty
        snprintf(path, sizeof path, "build/test/%s/%s", variants[i].name, target_dir); // the results of the command test
        remove_tree(path);
        snprintf(path, sizeof path, "build/test/%s", variants[i].name);
        (void)RMDIR(path);
    }
    (void)RMDIR("build/test");
    for (int i = 0; i < 3; i++)
    {
        snprintf(path, sizeof path, "%s/%s", out[i], target_dir);
        remove_tree(path);
        (void)RMDIR(out[i]);
    }
}

// Build the compiler of RefalAB: bin/<target>/refalabc[_dbg]
static void build_comp(const variant_t *v)
{
    char *names[MAX_FILES];
    char objdir[128], obj[512], src[512], exe[256], link[CMD_SIZE];
    static char objs[MAX_FILES][512];
    int n = list_files("src/comp", ".c", names);

    if (!dry)
        printf("=== Building compiler (%s) ===\n", v->name);
    build_path(objdir, sizeof objdir, v, "comp");
    make_dir(objdir);
    snprintf(exe, sizeof exe, "bin/%s", target_dir);
    make_dir(exe);
    snprintf(exe, sizeof exe, "bin/%s/refalabc%s" EXE, target_dir, v->suffix);
    snprintf(link, sizeof link, "clang %s-o %s", PLATFORM_LFLAGS, exe);
    for (int i = 0; i < n; i++)
    {
        names[i][strlen(names[i]) - 2] = '\0'; // drop ".c"
        snprintf(src, sizeof src, "src/comp/%s.c", names[i]);
        snprintf(obj, sizeof obj, "%s/%s.o", objdir, names[i]);
        compile_c(v, "", src, obj);
        snprintf(objs[i], sizeof objs[i], "%s", obj);
        strncat(link, " ", sizeof link - strlen(link) - 1);
        strncat(link, obj, sizeof link - strlen(link) - 1);
    }
    // The release compiler translates the RefalAB modules of both variants: they depend on its objects
    if (v == &variants[0])
    {
        ncompiler = n;
        for (int i = 0; i < n; i++)
            snprintf(compiler_objs[i], sizeof compiler_objs[i], "%s", objs[i]);
    }
    new_step(v, exe, link);
    for (int i = 0; i < n; i++)
        add_input(objs[i]);
    do_step();
    free_names(names, n);
}

// Compile one RefalAB module <dir>/<name>.ref into the object file obj.
// This is where the RefalAB modules are compiled:
//   1. the module is copied to build/<variant>/<target>/tmp, because the compiler writes
//      its .ll and .lst files next to the source and the sources stay clean;
//   2. the release compiler bin/<target>/refalabc translates the copy into LLVM IR (.ll);
//   3. the option -l,\" ...\" makes the compiler run clang on the .ll with these
//      arguments: -o <obj> and the flags of the variant, which gives the object;
//   4. the output of the compiler goes to build/<variant>/<target>/tmp/<name>.log, it is printed if the compilation fails.
// The module is compiled again when its text, the command, clang or the compiler of RefalAB changes.
static void compile_ref(const variant_t *v, const char *dir, const char *name, const char *obj)
{
    char src[512], tmpdir[256], tmp[512], log[512], cmd[CMD_SIZE];
    snprintf(src, sizeof src, "%s/%s.ref", dir, name);
    build_path(tmpdir, sizeof tmpdir, v, "tmp");
    snprintf(tmp, sizeof tmp, "%s/%s.ref", tmpdir, name);
    snprintf(log, sizeof log, "%s/%s.log", tmpdir, name);
    snprintf(cmd, sizeof cmd, "bin/%s/refalabc" EXE " %s/%s -l,\"-o %s %s\" > %s", target_dir, tmpdir, name, obj,
             v->llflags, log);
    new_step(v, obj, cmd);
    snprintf(step.source, sizeof step.source, "%s", src);
    add_input(src);
    // The objects of the compiler, not its executable: linking the compiler again is not a change of the compiler
    for (int i = 0; i < ncompiler; i++)
        add_input(compiler_objs[i]);
    if (begin_step())
    {
        copy_file(src, tmp);
        queue_step(log);
    }
}

// Build the interpreter library and the standard initiator/debugger objects
static void build_inter(const variant_t *v)
{
    char *cnames[MAX_FILES], *rnames[MAX_FILES];
    char objdir[128], obj[512], src[512], lib[256], ar[CMD_SIZE];
    static char objs[MAX_INPUTS][512];
    int no = 0; // the number of the objects of the library
    int nc = list_files("src/inter", ".c", cnames);
    int nr = list_files("src/inter", ".ref", rnames);

    if (!dry)
        printf("=== Building interpreter (%s) ===\n", v->name);
    build_path(objdir, sizeof objdir, v, "inter");
    make_dir(objdir);
    build_path(src, sizeof src, v, "tmp"); // the temporary copies of the .ref modules
    make_dir(src);
    snprintf(lib, sizeof lib, "lib/%s/obj", target_dir);
    make_dir(lib);
    snprintf(lib, sizeof lib, "lib/%s/librefalab%s.a", target_dir, v->suffix);
    snprintf(ar, sizeof ar, "ar rcs %s", lib);

    // C modules: the initiator and the debugger go to lib/<target>/obj, the rest to the library
    for (int i = 0; i < nc; i++)
    {
        int standalone = strcmp(cnames[i], "initiator.c") == 0 || strcmp(cnames[i], "debugger.c") == 0;
        cnames[i][strlen(cnames[i]) - 2] = '\0';
        snprintf(src, sizeof src, "src/inter/%s.c", cnames[i]);
        if (standalone)
            snprintf(obj, sizeof obj, "lib/%s/obj/refalab_%s%s.o", target_dir, cnames[i], v->suffix);
        else
            snprintf(obj, sizeof obj, "%s/%s.o", objdir, cnames[i]);
        compile_c(v, "", src, obj);
        if (!standalone)
        {
            snprintf(objs[no++], sizeof objs[0], "%s", obj);
            strncat(ar, " ", sizeof ar - strlen(ar) - 1);
            strncat(ar, obj, sizeof ar - strlen(ar) - 1);
        }
    }

    // RefalAB modules (see compile_ref); the module of this platform is built as xplatform.o,
    // the other one is skipped.
    for (int i = 0; i < nr; i++)
    {
        const char *objname;
        if (IS_OTHER_PLATFORM(rnames[i]))
            continue;
        rnames[i][strlen(rnames[i]) - 4] = '\0'; // drop ".ref"
        objname = strcmp(rnames[i], PLATFORM_SRC) == 0 ? "xplatform" : rnames[i];
        snprintf(obj, sizeof obj, "%s/%s.o", objdir, objname);
        compile_ref(v, "src/inter", rnames[i], obj);
        snprintf(objs[no++], sizeof objs[0], "%s", obj);
        strncat(ar, " ", sizeof ar - strlen(ar) - 1);
        strncat(ar, obj, sizeof ar - strlen(ar) - 1);
    }
    // The library is made from scratch (see begin_step), so the removed modules disappear from it
    new_step(v, lib, ar);
    for (int i = 0; i < no; i++)
        add_input(objs[i]);
    do_step();
    free_names(cnames, nc);
    free_names(rnames, nr);
}

// The files of the dynamic library with the suffix of the variant
static void dll_names(const variant_t *v, char *dll, char *implib, size_t size)
{
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    snprintf(dll, size, "bin/%s/refalabdll%s.dll", target_dir, v->suffix);
    snprintf(implib, size, "lib/%s/librefalabdll%s.a", target_dir, v->suffix);
#elif defined(REFALAB_APPLE)
    snprintf(dll, size, "lib/%s/librefalabdll%s.dylib", target_dir, v->suffix);
    snprintf(implib, size, "%s", dll); // there is no import library on POSIX and Apple
#else
    snprintf(dll, size, "lib/%s/librefalabdll%s.so", target_dir, v->suffix);
    snprintf(implib, size, "%s", dll);
#endif
}

// Build the dynamic library from the same modules as the static one (build_inter must be called before).
// Windows: bin/<target>/refalabdll[_dbg].dll and the import library lib/<target>/librefalabdll[_dbg].a; the code of Windows
// is position independent, so the objects of the static library are linked. The data of the library
// (the labels of the functions, refal) is imported by the MinGW auto-import of the linker.
// POSIX: lib/<target>/librefalabdll[_dbg].so, Apple: the same with .dylib; they need position independent objects, which are built
// apart in build/<variant>/<target>/dll, so the static library stays as fast as before.
// The names are not librefalab.*, so that -lrefalab always means the static library.
static void build_dll(const variant_t *v)
{
    char *cnames[MAX_FILES], *rnames[MAX_FILES];
    char link[CMD_SIZE], obj[512], dll[256], implib[256], interdir[256];
    static char objs[MAX_INPUTS][512];
    int no = 0; // the number of the objects of the library
    int nc = list_files("src/inter", ".c", cnames);
    int nr = list_files("src/inter", ".ref", rnames);

    if (!dry)
        printf("=== Building dynamic library (%s) ===\n", v->name);
    build_path(interdir, sizeof interdir, v, "inter");
    dll_names(v, dll, implib, sizeof dll);
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    snprintf(link, sizeof link, "clang -shared -o %s -Wl,--export-all-symbols -Wl,--out-implib,%s", dll, implib);
#else
    char src[512], dlldir[256], tmpdir[256];
    build_path(dlldir, sizeof dlldir, v, "dll");
    build_path(tmpdir, sizeof tmpdir, v, "tmp");
    make_dir(dlldir);
#if defined(REFALAB_APPLE)
    snprintf(link, sizeof link, "clang -dynamiclib -Wl,-install_name,@rpath/librefalabdll%s.dylib -o %s", v->suffix, dll);
#else
    snprintf(link, sizeof link, "clang -shared -Wl,--no-undefined -Wl,-soname,librefalabdll%s.so -o %s", v->suffix, dll);
#endif
#endif

    for (int i = 0; i < nc; i++)
    {
        if (strcmp(cnames[i], "initiator.c") == 0 || strcmp(cnames[i], "debugger.c") == 0)
            continue; // they are linked with the program
        cnames[i][strlen(cnames[i]) - 2] = '\0';
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
        snprintf(obj, sizeof obj, "%s/%s.o", interdir, cnames[i]);
#else
        snprintf(src, sizeof src, "src/inter/%s.c", cnames[i]);
        snprintf(obj, sizeof obj, "%s/%s.o", dlldir, cnames[i]);
        compile_c(v, " -fPIC", src, obj);
#endif
        snprintf(objs[no++], sizeof objs[0], "%s", obj);
        strncat(link, " ", sizeof link - strlen(link) - 1);
        strncat(link, obj, sizeof link - strlen(link) - 1);
    }
    for (int i = 0; i < nr; i++)
    {
        const char *objname;
        if (IS_OTHER_PLATFORM(rnames[i]))
            continue;
        rnames[i][strlen(rnames[i]) - 4] = '\0';
        objname = strcmp(rnames[i], PLATFORM_SRC) == 0 ? "xplatform" : rnames[i];
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
        snprintf(obj, sizeof obj, "%s/%s.o", interdir, objname);
#else
        // the LLVM IR is left by the compilation of the module for the static library
        char cmd[CMD_SIZE];
        snprintf(src, sizeof src, "%s/%s.ll", tmpdir, rnames[i]);
        snprintf(obj, sizeof obj, "%s/%s.o", dlldir, objname);
        snprintf(cmd, sizeof cmd, "clang %s -fPIC -c %s -o %s", v->llflags, src, obj);
        new_step(v, obj, cmd);
        snprintf(step.source, sizeof step.source, "%s", src);
        add_input(src);
        if (begin_step())
            queue_step("");
#endif
        snprintf(objs[no++], sizeof objs[0], "%s", obj);
        strncat(link, " ", sizeof link - strlen(link) - 1);
        strncat(link, obj, sizeof link - strlen(link) - 1);
    }
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    // On MinGW clock_gettime is in the threads library (winpthread); it is linked into the DLL dynamically (not with
    // -Wl,-Bstatic), so the DLL needs libwinpthread-1.dll, like any program that is linked with the dynamic library.
    // On POSIX and Apple clock_gettime is in the C library, no other library is needed.
    strncat(link, " -pthread", sizeof link - strlen(link) - 1);
#endif
    new_step(v, dll, link);
    if (strcmp(dll, implib) != 0)
        snprintf(step.output2, sizeof step.output2, "%s", implib);
    for (int i = 0; i < no; i++)
        add_input(objs[i]);
    do_step();
    free_names(cnames, nc);
    free_names(rnames, nr);
}

// Build the builder of RefalAB programs bin/<target>/refalabb[_dbg]: it is a RefalAB program (the modules
// src/builder/*.ref), so it is compiled like the RefalAB modules of the interpreter and linked
// with the standard initiator and the library of the variant. The builder itself is not used
// to build the RefalAB system, only to build the programs of the users.
static void build_builder(const variant_t *v)
{
    char *rnames[MAX_FILES];
    char objdir[128], obj[512], src[512], exe[256], init[256], lib[256], link[CMD_SIZE], tail[512];
    static char objs[MAX_FILES][512];
    int nr = list_files("src/builder", ".ref", rnames);

    if (!dry)
        printf("=== Building builder (%s) ===\n", v->name);
    build_path(objdir, sizeof objdir, v, "builder");
    make_dir(objdir);
    build_path(src, sizeof src, v, "tmp"); // the temporary copies of the .ref modules
    make_dir(src);
    snprintf(exe, sizeof exe, "bin/%s", target_dir);
    make_dir(exe);
    snprintf(exe, sizeof exe, "bin/%s/refalabb%s" EXE, target_dir, v->suffix);
    snprintf(init, sizeof init, "lib/%s/obj/refalab_initiator%s.o", target_dir, v->suffix);
    snprintf(lib, sizeof lib, "lib/%s/librefalab%s.a", target_dir, v->suffix);
    snprintf(link, sizeof link, "clang %s-o %s", PLATFORM_LFLAGS, exe);
    for (int i = 0; i < nr; i++)
    {
        rnames[i][strlen(rnames[i]) - 4] = '\0'; // drop ".ref"
        snprintf(obj, sizeof obj, "%s/%s.o", objdir, rnames[i]);
        compile_ref(v, "src/builder", rnames[i], obj);
        snprintf(objs[i], sizeof objs[i], "%s", obj);
        strncat(link, " ", sizeof link - strlen(link) - 1);
        strncat(link, obj, sizeof link - strlen(link) - 1);
    }
    snprintf(tail, sizeof tail, " %s -Llib/%s -lrefalab%s", init, target_dir, v->suffix);
    strncat(link, tail, sizeof link - strlen(link) - 1);
    new_step(v, exe, link);
    for (int i = 0; i < nr; i++)
        add_input(objs[i]);
    add_input(init);
    add_input(lib);
    do_step();
    free_names(rnames, nr);
}

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)

//////////////////////////////////////////////////////////////////////////////
// The user PATH (Windows)
//////////////////////////////////////////////////////////////////////////////

enum
{
    PATH_CHECK, // is the directory in PATH?
    PATH_ADD,   // add the directory to PATH
    PATH_REMOVE // remove the directory from PATH
};

// Windows: the user variable Path in the registry (HKCU\Environment). Its type (REG_SZ or REG_EXPAND_SZ) is kept.
// Nothing else is written to the registry: the installation is always in the same place.

// The length of a path without the trailing slashes
static size_t trimmed_length(const char *p, size_t l)
{
    while (l > 0 && (p[l - 1] == '\\' || p[l - 1] == '/'))
        l--;
    return l;
}

// Copy the entries of the list old (separated by ';') to out, dropping the empty entries and
// the entry drop (a case-insensitive comparison, the trailing slashes are ignored).
// out may be NULL. Returns the number of the dropped entries.
static int path_rewrite(const char *old, const char *drop, char *out)
{
    int dropped = 0;
    size_t dl = drop != NULL ? trimmed_length(drop, strlen(drop)) : 0;
    if (out != NULL)
        out[0] = '\0';
    for (const char *p = old; *p != '\0';)
    {
        const char *end = strchr(p, ';');
        size_t l = end != NULL ? (size_t)(end - p) : strlen(p);
        size_t k = trimmed_length(p, l);
        if (l > 0)
        {
            if (drop != NULL && dl > 0 && k == dl && _strnicmp(p, drop, k) == 0)
                dropped++;
            else if (out != NULL)
            {
                if (out[0] != '\0')
                    strcat(out, ";");
                strncat(out, p, l);
            }
        }
        p += l;
        if (*p == ';')
            p++;
    }
    return dropped;
}

// Read a string value of a registry key into a new string (empty if there is no such value)
static char *reg_read(HKEY key, const char *name, DWORD *type)
{
    DWORD size = 0, t = REG_SZ;
    if (RegQueryValueExA(key, name, NULL, &t, NULL, &size) != ERROR_SUCCESS)
    {
        size = 0;
        t = REG_SZ;
    }
    char *value = calloc((size_t)size + 2, 1);
    if (value == NULL)
        fail("out of memory", name);
    if (size > 0)
    {
        DWORD got = size;
        RegQueryValueExA(key, name, NULL, NULL, (LPBYTE)value, &got);
    }
    if (type != NULL)
        *type = t;
    return value;
}

static void reg_write(HKEY key, const char *name, DWORD type, const char *value)
{
    if (RegSetValueExA(key, name, 0, type, (const BYTE *)value, (DWORD)strlen(value) + 1) != ERROR_SUCCESS)
        fprintf(stderr, "build: cannot write %s to the registry\n", name);
}

// Let the running programs (Explorer, new terminals) see the change of the environment
static void broadcast_change(void)
{
    SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM) "Environment", SMTO_ABORTIFHUNG, 5000, NULL);
}

// PATH_CHECK:  returns 1 if dir is in Path.
// PATH_ADD:    adds dir to Path unless it is there; returns 1 if it was added.
// PATH_REMOVE: removes dir from Path; returns 1 if it was there.
static int user_path(const char *dir, int op)
{
    HKEY env;
    DWORD type;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &env) != ERROR_SUCCESS)
    {
        fprintf(stderr, "build: cannot open the user environment in the registry\n");
        return 0;
    }
    char *old = reg_read(env, "Path", &type);
    if (type != REG_SZ && type != REG_EXPAND_SZ)
        type = REG_EXPAND_SZ;
    char *work = calloc(strlen(old) + strlen(dir) + 8, 1);
    if (work == NULL)
        fail("out of memory", "PATH");

    int present = path_rewrite(old, dir, work) > 0; // work is Path without dir
    int result = op == PATH_ADD ? !present : present;
    if (op == PATH_ADD && !present)
    {
        if (work[0] != '\0')
            strcat(work, ";");
        strcat(work, dir);
    }
    if (op != PATH_CHECK && result)
    {
        reg_write(env, "Path", type, work);
        broadcast_change();
    }
    RegCloseKey(env);
    free(old);
    free(work);
    return result;
}

#endif

//////////////////////////////////////////////////////////////////////////////
// The installation
//////////////////////////////////////////////////////////////////////////////

// The place and the contents of the installation are described at the beginning of the file

#define MAX_INSTALL 32
#define LINK_DIR "/usr/local/bin"

typedef struct
{
    char from[512]; // the file of the build
    char to[256];   // its place inside the installation
} item_t;

static item_t items[MAX_INSTALL];
static int nitems = 0;

static void add_item(const char *dir, const char *name)
{
    if (nitems >= MAX_INSTALL)
        fail("too many files", name);
    snprintf(items[nitems].from, sizeof items[0].from, "%s/%s/%s", dir, target_dir, name);
    snprintf(items[nitems].to, sizeof items[0].to, "%s/%s", dir, name);
    nitems++;
}

// The files of the installation: of the release variant and, for "install all", of the debug one
static void list_install(int last)
{
    char name[256], dll[256], implib[256];
    add_item("include", "refalab.h");
    for (int i = 0; i <= last; i++)
    {
        const char *x = variants[i].suffix;
        snprintf(name, sizeof name, "refalabc%s" EXE, x);
        add_item("bin", name);
        snprintf(name, sizeof name, "refalabb%s" EXE, x);
        add_item("bin", name);
        snprintf(name, sizeof name, "librefalab%s.a", x);
        add_item("lib", name);
        snprintf(name, sizeof name, "obj/refalab_initiator%s.o", x);
        add_item("lib", name);
        snprintf(name, sizeof name, "obj/refalab_debugger%s.o", x);
        add_item("lib", name);
        dll_names(&variants[i], dll, implib, sizeof dll);
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
        add_item("bin", strrchr(dll, '/') + 1);
        add_item("lib", strrchr(implib, '/') + 1);
#else
        add_item("lib", strrchr(dll, '/') + 1);
#endif
    }
}

// The directory of the installation (with '/', which Windows also accepts in the names of files)
static void install_dir(char *dir, size_t size)
{
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    const char *local = getenv("LOCALAPPDATA");
    if (local == NULL || local[0] == '\0')
        fail("the variable is not set", "LOCALAPPDATA");
    snprintf(dir, size, "%s/Programs/RefalAB", local);
    for (char *p = dir; *p != '\0'; p++)
        if (*p == '\\')
            *p = '/';
#else
    snprintf(dir, size, "/opt/refalab");
#endif
}

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)

static void windows_bin(const char *dir, char *bin, size_t size)
{
    snprintf(bin, size, "%s/bin", dir);
    for (char *p = bin; *p != '\0'; p++)
        if (*p == '/')
            *p = '\\';
}

// Offer to add the directory bin of the installation to PATH
static void offer_path(const char *dir)
{
    char bin[600], answer[16];
    windows_bin(dir, bin, sizeof bin);
    if (user_path(bin, PATH_CHECK))
    {
        printf("%s is already in PATH\n", bin);
        return;
    }
    printf("Add %s to PATH? [y/N] ", bin);
    fflush(stdout);
    if (fgets(answer, sizeof answer, stdin) == NULL)
    {
        printf("\n"); // no answer (the input is closed): do not change PATH
        return;
    }
    if (answer[0] != 'y' && answer[0] != 'Y')
        return;
    user_path(bin, PATH_ADD);
    printf("Done. Open a new terminal for the change to take effect.\n");
}

#else

static const char *const link_names[] = {"refalabc", "refalabb", "refalabc_dbg", "refalabb_dbg"};

// Is path a symbolic link into the installation dir
static int our_link(const char *path, const char *dir)
{
    char target[1024];
    ssize_t n = readlink(path, target, sizeof target - 1);
    if (n < 0)
        return 0;
    target[n] = '\0';
    return strncmp(target, dir, strlen(dir)) == 0 && target[strlen(dir)] == '/';
}

// A file in /usr/local/bin that is not a link of the installation is never touched
static void check_links(const char *dir)
{
    char path[256];
    struct stat st;
    for (size_t i = 0; i < sizeof link_names / sizeof link_names[0]; i++)
    {
        snprintf(path, sizeof path, LINK_DIR "/%s", link_names[i]);
        if (lstat(path, &st) == 0 && !our_link(path, dir))
            fail("the file is not a link of this installation, remove it by hand", path);
    }
}

// Returns the number of the removed links
static int remove_links(const char *dir)
{
    char path[256];
    int removed = 0;
    for (size_t i = 0; i < sizeof link_names / sizeof link_names[0]; i++)
    {
        snprintf(path, sizeof path, LINK_DIR "/%s", link_names[i]);
        if (our_link(path, dir))
        {
            if (remove(path) != 0)
                fail("cannot remove the file", path);
            removed++;
        }
    }
    return removed;
}

static void make_links(const char *dir, int last)
{
    char path[256], target[600];
    make_dir(LINK_DIR);
    for (int i = 0; i < 2 * (last + 1); i++)
    {
        snprintf(path, sizeof path, LINK_DIR "/%s", link_names[i]);
        snprintf(target, sizeof target, "%s/bin/%s", dir, link_names[i]);
        if (symlink(target, path) != 0)
            fail("cannot create the link", path);
        printf("%s -> %s\n", path, target);
    }
}

static void need_root(const char *command)
{
    if (geteuid() != 0)
        fail("the command needs the rights of the administrator, run it with sudo", command);
}

#endif

// The file that install creates first in the directory of the installation: an interrupted installation is also known
#define MARKER ".refalab"

// Are there files (not only directories) in the path?
static int has_files(const char *path)
{
    struct stat st;
    if (LSTAT(path, &st) != 0)
        return 0;
    if (!S_ISDIR(st.st_mode))
        return 1;
    DIR *d = opendir(path);
    if (d == NULL)
        return 1;
    int found = 0;
    for (struct dirent *e = readdir(d); e != NULL && !found; e = readdir(d))
    {
        char sub[1024];
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
        found = has_files(sub);
    }
    closedir(d);
    return found;
}

// May the directory be removed as an installation of RefalAB? Yes, if it has the marker or the compiler, or does not
// exist, or has no files at all (there is nothing to lose, for example after an interrupted replacement). Another
// directory is never removed: for uninstall the place may be wrong.
static int ours(const char *dir)
{
    char path[900];
    snprintf(path, sizeof path, "%s/" MARKER, dir);
    if (mtime(path) != 0)
        return 1;
    snprintf(path, sizeof path, "%s/bin/refalabc" EXE, dir);
    return mtime(path) != 0 || mtime(dir) == 0 || !has_files(dir);
}

// Remove a file or a directory with all it contains and do not stop at an error: returns 1 if something is left.
// The entry keep of the directory itself is left too (it is removed by the caller).
static int try_remove(const char *path, const char *keep)
{
    struct stat st;
    int bad = 0;
    if (LSTAT(path, &st) != 0)
        return 0;
    if (S_ISDIR(st.st_mode))
    {
        DIR *d = opendir(path);
        if (d == NULL)
            return 1;
        for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
        {
            char sub[1024];
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 || (keep != NULL && strcmp(e->d_name, keep) == 0))
                continue;
            snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
            bad |= try_remove(sub, NULL);
        }
        closedir(d);
        if (keep == NULL && RMDIR(path) != 0)
            bad = 1;
    }
    else if (remove(path) != 0)
        bad = 1;
    return bad;
}

// Remove an installation, the marker last: if something cannot be removed, the rest is still known as an installation
static int remove_installation(const char *dir)
{
    char marker[900];
    if (try_remove(dir, MARKER))
        return 1;
    snprintf(marker, sizeof marker, "%s/" MARKER, dir);
    return (mtime(marker) != 0 && remove(marker) != 0) || RMDIR(dir) != 0;
}

// The leftovers of an interrupted install or uninstall: <dir>.new, the new installation that was being copied, and
// <dir>.old, the old one that was being removed
static void clean_leftover(const char *dir, int must)
{
    if (mtime(dir) == 0)
        return;
    if (!ours(dir))
        fail("the directory is not an installation of RefalAB, remove it by hand", dir);
    if (remove_installation(dir))
    {
        if (must)
            fail("cannot remove the directory, close the programs that use RefalAB", dir);
        fprintf(stderr, "warning: cannot remove the directory completely, remove it by hand: %s\n", dir);
    }
}

// Remove a file; if it cannot be removed (on Windows a running program cannot be deleted, but can be renamed), put it
// aside as <file>.old, which the next install or uninstall removes. Returns 1 if the file is still in the way.
static int remove_or_aside(const char *file)
{
    char aside[1024];
    if (remove(file) == 0)
        return 0;
    for (int i = 0; i < 100; i++)
    {
        if (i == 0)
            snprintf(aside, sizeof aside, "%s.old", file);
        else
            snprintf(aside, sizeof aside, "%s.old%d", file, i);
        if (mtime(aside) == 0 && rename(file, aside) == 0)
            return 0;
    }
    return 1;
}

// Make the directory empty file by file, except the file keep of the top directory. The directories that are in use
// (a program watches them) stay. Returns 1 if some file could not be removed or put aside.
static int purge(const char *path, const char *keep)
{
    struct stat st;
    int bad = 0;
    if (LSTAT(path, &st) != 0)
        return 0;
    if (!S_ISDIR(st.st_mode))
        return remove_or_aside(path);
    DIR *d = opendir(path);
    if (d == NULL)
        return 1;
    for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
    {
        char sub[1024];
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 || (keep != NULL && strcmp(e->d_name, keep) == 0))
            continue;
        snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
        bad |= purge(sub, NULL);
        if (LSTAT(sub, &st) == 0 && S_ISDIR(st.st_mode))
            (void)RMDIR(sub);
    }
    closedir(d);
    return bad;
}

// Move the contents of from into to (which exists) file by file, replacing the files of to. Returns 1 on a failure.
static int move_into(const char *from, const char *to)
{
    DIR *d = opendir(from);
    if (d == NULL)
        return 1;
    int bad = 0;
    for (struct dirent *e = readdir(d); e != NULL && !bad; e = readdir(d))
    {
        char src[1024], dst[1024];
        struct stat st;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        snprintf(src, sizeof src, "%s/%s", from, e->d_name);
        snprintf(dst, sizeof dst, "%s/%s", to, e->d_name);
        if (LSTAT(src, &st) == 0 && S_ISDIR(st.st_mode))
        {
            make_dir(dst);
            bad = move_into(src, dst);
            (void)RMDIR(src);
        }
        else
            bad = (mtime(dst) != 0 && remove_or_aside(dst)) || rename(src, dst) != 0;
    }
    closedir(d);
    return bad;
}

// The marker file of an installation
static void write_marker(const char *dir)
{
    char path[900];
    snprintf(path, sizeof path, "%s/" MARKER, dir);
    FILE *f = fopen(path, "wb");
    if (f == NULL || fputs("RefalAB installation\n", f) == EOF || fclose(f) != 0)
        fail("cannot write the file", path);
}

// All the steps of the build: the release variant and, if last is 1, the debug one
static void build_steps(int last)
{
    build_include();
    for (int i = 0; i <= last; i++)
        build_comp(&variants[i]);
    for (int i = 0; i <= last; i++)
    {
        build_inter(&variants[i]);
        build_dll(&variants[i]);
    }
    for (int i = 0; i <= last; i++)
        build_builder(&variants[i]);
}

// Warn if the build is out of date: the steps of the build are checked as if it were started, but nothing is done.
// The installation goes on: the files of the build are what the user has built.
static void check_up_to_date(int last)
{
    dry = 1;
    build_steps(last);
    dry = 0;
    if (dry_count > 0)
        fprintf(stderr, "warning: the build is out of date (steps to do: %d, the first: %s), run %s first\n", dry_count, dry_first,
                last ? SELF " all" : SELF);
}

// install [all]: nothing is built here, all the files must be already built; then the old installation is removed
static void install(int last)
{
    char dir[512], newdir[520], olddir[520], to[900], parent[900];
    int missing = 0;
    detect_clang();
    list_install(last);
    for (int i = 0; i < nitems; i++)
        if (mtime(items[i].from) == 0)
        {
            fprintf(stderr, "not built: %s\n", items[i].from);
            missing = 1;
        }
    if (missing)
        fail("nothing is installed, first run", last ? SELF " all" : SELF);
    check_up_to_date(last);
    install_dir(dir, sizeof dir);
    snprintf(newdir, sizeof newdir, "%s.new", dir);
    snprintf(olddir, sizeof olddir, "%s.old", dir);
#if defined(REFALAB_POSIX) || defined(REFALAB_APPLE)
    need_root("install");
    check_links(dir);
    umask(022);
#endif
    if (!ours(dir))
        fail("the directory is not an installation of RefalAB, remove it by hand", dir);
    clean_leftover(newdir, 1);
    clean_leftover(olddir, 0);

    // The new installation is copied aside; the old one is replaced by it only when it is ready. The files are
    // created anew, never overwritten (that matters for the signed files of macOS).
    printf("=== Installing to %s ===\n", dir);
    make_dir(newdir);
    write_marker(newdir);
    for (int i = 0; i < nitems; i++)
    {
        snprintf(to, sizeof to, "%s/%s", newdir, items[i].to);
        snprintf(parent, sizeof parent, "%s", to);
        *strrchr(parent, '/') = '\0';
        make_dir(parent);
        copy_file(items[i].from, to);
#if defined(REFALAB_POSIX) || defined(REFALAB_APPLE)
        if (strncmp(items[i].to, "bin/", 4) == 0 && chmod(to, 0755) != 0)
            fail("cannot set the rights of the file", to);
#endif
        printf("%s\n", items[i].to);
    }
    int had_old = mtime(dir) != 0;
    if (had_old && rename(dir, olddir) != 0)
    {
        // The directory is in use: on Windows a running program, or a terminal that watches the directories of PATH,
        // does not let it be renamed. Then the files are replaced one by one: the files in use are put aside.
        printf("The installation is in use, its files are replaced one by one.\n");
        if (purge(dir, MARKER) || move_into(newdir, dir))
            fail("cannot replace the files of the installation, close the programs that use RefalAB and run it again", dir);
        (void)try_remove(newdir, NULL);
    }
    else
    {
        if (rename(newdir, dir) != 0)
        {
            if (had_old)
                rename(olddir, dir);
            fail("cannot put the new installation in place", dir);
        }
        if (had_old && remove_installation(olddir))
            fprintf(stderr, "warning: cannot remove the old installation completely, remove it by hand: %s\n", olddir);
    }
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    offer_path(dir);
#else
    remove_links(dir); // the links of the debug variant must not stay after "install" that follows "install all"
    make_links(dir, last);
#endif
    printf("RefalAB is installed.\n");
}

static void uninstall(void)
{
    char dir[600], newdir[620], olddir[620];
    struct stat st;
    int found = 0;
    install_dir(dir, sizeof dir);
    snprintf(newdir, sizeof newdir, "%s.new", dir);
    snprintf(olddir, sizeof olddir, "%s.old", dir);
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    int exists = stat(dir, &st) == 0;
#else
    int exists = lstat(dir, &st) == 0;
    need_root("uninstall");
#endif
    // The directory goes first: if it cannot be removed, nothing else is changed
    if (!ours(dir))
        printf("The directory %s is not an installation of RefalAB, it is left as it is.\n", dir);
    else
    {
        clean_leftover(newdir, 1);
        clean_leftover(olddir, 0);
        if (exists)
        {
            if (rename(dir, olddir) != 0)
            {
                // The directory is in use (see install): its files are removed one by one, the marker last
                if (purge(dir, MARKER))
                    fail("cannot remove the files of the installation, close the programs that use RefalAB", dir);
                if (remove_installation(dir))
                {
                    write_marker(dir); // the directory stays known as an installation of RefalAB
                    fprintf(stderr, "warning: the directory is in use and is not removed, remove it by hand: %s\n", dir);
                }
            }
            else if (remove_installation(olddir))
                fprintf(stderr, "warning: cannot remove the installation completely, remove it by hand: %s\n", olddir);
            found = 1;
        }
    }
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    char bin[700];
    windows_bin(dir, bin, sizeof bin);
    if (user_path(bin, PATH_REMOVE))
    {
        printf("Removed the RefalAB bin directory from PATH. Open a new terminal for the change to take effect.\n");
        found = 1;
    }
#else
    found |= remove_links(dir) > 0;
#endif
    if (found)
        printf("RefalAB is uninstalled.\n");
    else if (ours(dir)) // ours() is also true for a missing directory
        printf("RefalAB is not installed.\n");
}

//////////////////////////////////////////////////////////////////////////////
// The command test
//////////////////////////////////////////////////////////////////////////////

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
#define NULL_DEVICE "NUL"
#else
#define NULL_DEVICE "/dev/null"
#endif

// The report of the debugger that the debug variant prints to stdout at the normal end of a program
#define DEBUGGER_REPORT "Concretization is executed"

// The lines that the builder prints before the program runs (a module is compiled, the program is linked, it is up to
// date: which of them depends on the state of the build, so all of them are skipped) and the line with the time (it is
// not the same twice)
static const char *const builder_lines[] = {"  refalabc  ", "  clang     ", "  link      ", "  up to date "};
#define TIME_LINE "Elapsed time = "
// The line with the size of the list memory; its number of bytes depends on the size of a pointer, so it is not compared
#define MEMORY_LINE "List memory count = "

// The path build/test/<variant>/<target>/<sub>
static void test_path(char *path, size_t size, const variant_t *v, const char *sub)
{
    snprintf(path, size, "build/test/%s/%s/%s", v->name, target_dir, sub);
}

// Execute a command with the shell and return its status. On Windows the slashes are replaced with backslashes (as in
// run_log) and the command is in one more pair of quotes: cmd.exe removes the first and the last quote of it.
static int shell(const char *command)
{
    char cmd[CMD_SIZE];
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    snprintf(cmd, sizeof cmd, "\"%s\"", command);
    for (char *p = cmd; *p != '\0'; p++)
        if (*p == '/')
            *p = '\\';
#else
    snprintf(cmd, sizeof cmd, "%s", command);
#endif
    fflush(stdout);
    return system(cmd);
}

// The contents of a text file without the carriage returns (Windows ends the lines with CR LF); NULL if there is no file
static char *read_text(const char *path)
{
    char *text = read_file(path, NULL);
    if (text == NULL)
        return NULL;
    char *w = text;
    for (const char *r = text; *r != '\0'; r++)
        if (*r != '\r')
            *w++ = *r;
    *w = '\0';
    return text;
}

// Remove from the output of a program what is not compared (see the beginning of the file); a new string
static char *filter_output(const char *text, int debug)
{
    size_t n = strlen(text);
    char *out = malloc(n + 1);
    if (out == NULL)
        fail("out of memory", "test");
    char *w = out;
    const char *end = text + n;
    if (debug)
    {
        const char *report = strstr(text, DEBUGGER_REPORT);
        if (report != NULL)
            end = report;
    }
    int leading = 1; // the builder lines are only at the beginning
    for (const char *p = text; p < end;)
    {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = nl != NULL ? (size_t)(nl - p) + 1 : (size_t)(end - p);
        int drop = 0;
        if (leading)
        {
            for (size_t k = 0; k < sizeof builder_lines / sizeof builder_lines[0]; k++)
                if (strncmp(p, builder_lines[k], strlen(builder_lines[k])) == 0)
                    drop = 1;
            if (!drop)
                leading = 0;
        }
        if (strncmp(p, TIME_LINE, strlen(TIME_LINE)) == 0)
            drop = 1;
        const char *paren = strncmp(p, MEMORY_LINE, strlen(MEMORY_LINE)) == 0 ? memchr(p, '(', len) : NULL;
        if (!drop && paren != NULL)
        {
            // List memory count = N (M bytes) -> List memory count = N (? bytes); the new line is not longer than the old one
            const size_t head = (size_t)(paren - p) + 1;
            memcpy(w, p, head);
            w += head;
            const char *tail = nl != NULL ? "? bytes)\n" : "? bytes)";
            memcpy(w, tail, strlen(tail));
            w += strlen(tail);
        }
        else if (!drop)
        {
            memcpy(w, p, len);
            w += len;
        }
        p += len;
    }
    *w = '\0';
    return out;
}

// Write the text to a file
static void write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL || fputs(text, f) == EOF || fclose(f) != 0)
        fail("cannot write the file", path);
}

// Print the first line where the texts differ
static void print_difference(const char *expected, const char *actual)
{
    size_t i = 0;
    int line = 1;
    size_t start = 0; // the beginning of the line of the first difference
    while (expected[i] != '\0' && expected[i] == actual[i])
    {
        if (expected[i] == '\n')
        {
            line++;
            start = i + 1;
        }
        i++;
    }
    const char *e = expected + start, *a = actual + start;
    size_t el = strcspn(e, "\n"), al = strcspn(a, "\n");
    printf("      the first difference is in the line %d\n", line);
    printf("      expected: %.*s%s\n", (int)el, e, e[el] == '\0' ? " <end of the text>" : "");
    printf("      actual:   %.*s%s\n", (int)al, a, a[al] == '\0' ? " <end of the text>" : "");
}

// Print the beginning of a text file (the log of a failed build)
static void print_head(const char *path, int max_lines)
{
    FILE *f = fopen(path, "r");
    char line[1024];
    for (int i = 0; f != NULL && i < max_lines && fgets(line, sizeof line, f) != NULL; i++)
        printf("      %s", line);
    if (f != NULL)
        fclose(f);
}

// Run one test in one variant; 1 if it is passed
static int run_test(const char *refalabb, const char *name, const variant_t *v)
{
    char cmd[CMD_SIZE], sub[300], log[512], raw[512], err[512], actual_path[512], expected_path[512], input_path[512];
    // the tests are linked with the static library, so they depend on no DLL (neither of RefalAB nor of MinGW)
    const char *mode = v->suffix[0] != '\0' ? " --static --debug" : " --static";
    snprintf(sub, sizeof sub, "%s.log", name);
    test_path(log, sizeof log, v, sub);
    snprintf(sub, sizeof sub, "%s.out", name);
    test_path(raw, sizeof raw, v, sub);
    snprintf(sub, sizeof sub, "%s.err", name);
    test_path(err, sizeof err, v, sub);
    snprintf(sub, sizeof sub, "%s.actual", name);
    test_path(actual_path, sizeof actual_path, v, sub);
    snprintf(expected_path, sizeof expected_path, "tests/%s/expected.txt", name);
    snprintf(input_path, sizeof input_path, "tests/%s/input.txt", name);

    printf("  %-10s", name);
    snprintf(cmd, sizeof cmd, "\"%s\"%s \"tests/%s\" > \"%s\" 2>&1", refalabb, mode, name, log);
    if (shell(cmd) != 0)
    {
        printf("FAILED: the program is not built\n");
        print_head(log, 20);
        return 0;
    }
    // the program has the input of the file or no input at all, so that it never waits for the keyboard
    snprintf(cmd, sizeof cmd, "\"%s\"%s \"tests/%s\" --run < \"%s\" > \"%s\" 2> \"%s\"", refalabb, mode, name,
             mtime(input_path) != 0 ? input_path : NULL_DEVICE, raw, err);
    int status = shell(cmd);
    char *text = read_text(raw);
    if (text == NULL)
    {
        printf("FAILED: no output of the program\n");
        return 0;
    }
    char *actual = filter_output(text, v->suffix[0] != '\0');
    free(text);
    write_text(actual_path, actual);
    if (status != 0)
    {
        printf("FAILED: the program ended with an error\n");
        printf("      the output is in %s, the messages are in %s\n", actual_path, err);
        free(actual);
        return 0;
    }
    char *expected = read_text(expected_path);
    int ok = 0;
    if (expected == NULL)
    {
        printf("FAILED: there is no file %s\n", expected_path);
        printf("      the output is in %s\n", actual_path);
    }
    else if (strcmp(expected, actual) != 0)
    {
        printf("FAILED: the output differs from %s\n", expected_path);
        print_difference(expected, actual);
        printf("      the output is in %s\n", actual_path);
    }
    else
    {
        printf("ok\n");
        ok = 1;
        remove(log);
        remove(raw);
        remove(err);
        remove(actual_path);
    }
    free(expected);
    free(actual);
    return ok;
}

// test [all]: the tests of the folder tests with the installed refalabb; returns the exit code
static int test(int last)
{
    char dir[512], refalabb[600], path[900], *names[MAX_FILES];
    int missing = 0, older = 0, n = 0, failed = 0, passed = 0;
    detect_clang();
    install_dir(dir, sizeof dir);
    list_install(last);
    for (int i = 0; i < nitems; i++)
    {
        snprintf(path, sizeof path, "%s/%s", dir, items[i].to);
        if (mtime(path) == 0)
        {
            fprintf(stderr, "not installed: %s\n", path);
            missing = 1;
        }
        else if (mtime(items[i].from) > mtime(path))
            older = 1;
    }
    if (missing)
        fail("the system is not installed, first run", last ? SELF " install all" : SELF " install");
    snprintf(refalabb, sizeof refalabb, "%s/bin/refalabb" EXE, dir);
    check_up_to_date(last);
    if (older)
        fprintf(stderr, "warning: the installation is older than the build, run %s\n", last ? SELF " install all" : SELF " install");

    DIR *d = opendir("tests");
    if (d == NULL)
        fail("cannot open the directory (run it from the root of RefalAB)", "tests");
    for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
    {
        snprintf(path, sizeof path, "tests/%s/refalab.prj", e->d_name);
        if (e->d_name[0] != '.' && mtime(path) != 0 && n < MAX_FILES)
            names[n++] = strdup(e->d_name);
    }
    closedir(d);
    if (n == 0)
        fail("there are no tests", "tests");
    qsort(names, (size_t)n, sizeof(char *), cmp_names);

    for (int i = 0; i <= last; i++)
    {
        test_path(path, sizeof path, &variants[i], "");
        path[strlen(path) - 1] = '\0'; // drop the last '/'
        remove_tree(path);
        make_dir(path);
        printf("=== Testing the %s variant ===\n", variants[i].name);
        for (int j = 0; j < n; j++)
        {
            if (run_test(refalabb, names[j], &variants[i]))
                passed++;
            else
                failed++;
        }
    }
    free_names(names, n);
    printf("=======================================================\n");
    printf(" Tests: %d passed, %d failed\n", passed, failed);
    printf("=======================================================\n");
    return failed > 0 ? 1 : 0;
}

// The command clean: the folders build and bin that refalabb leaves in the folders of the tests
static void remove_test_builds(void)
{
    char path[900];
    DIR *d = opendir("tests");
    if (d == NULL)
        return;
    for (struct dirent *e = readdir(d); e != NULL; e = readdir(d))
    {
        snprintf(path, sizeof path, "tests/%s/refalab.prj", e->d_name);
        if (e->d_name[0] == '.' || mtime(path) == 0)
            continue;
        snprintf(path, sizeof path, "tests/%s/build", e->d_name);
        remove_tree(path);
        snprintf(path, sizeof path, "tests/%s/bin", e->d_name);
        remove_tree(path);
    }
    closedir(d);
}

static void usage(FILE *f)
{
    fprintf(f, "usage: " SELF " [command]\n"
               "  (none)         build the release variant\n"
               "  all            build the release and the debug variants\n"
               "  rebuild [all]  remove all that was built (both variants), then build\n"
               "  install [all]  install the built release variant (all: also the debug one)\n"
               "  uninstall      remove the installation\n"
               "  test [all]     run the tests with the installed refalabb (all: also the debug variant)\n"
               "  clean          remove build, bin, lib and include (also build and bin of the tests)\n"
               "  help           print this text (also: -h, --help)\n"
               "  -j N           build only: compile N modules at the same time, at most 64 (default: the number of processors)\n");
}

// Before the build: a small program with clock_gettime must be compiled and linked with -pthread. It stops a clang
// without the POSIX threads library, for example the one for MSVC.
static void probe_threads(void)
{
    FILE *f = fopen("thread_probe.c", "w");
    if (f == NULL)
        fail("cannot write", "thread_probe.c");
    fputs("#include <time.h>\n"
          "int main(void)\n"
          "{\n"
          "    struct timespec t;\n"
          "    return clock_gettime(CLOCK_MONOTONIC, &t);\n"
          "}\n",
          f);
    fclose(f);
    int status = system("clang " PLATFORM_LFLAGS "-pthread thread_probe.c -o thread_probe" EXE);
    remove("thread_probe.c");
    remove("thread_probe" EXE);
    if (status != 0)
        fail("RefalAB needs clang with POSIX threads (on Windows MinGW, not MSVC)", "clock_gettime and -pthread");
}

int main(int argc, char *argv[])
{
    int last = 0, rebuild = 0; // the last variant to build: 0 - release, 1 - debug (the release one is always built)
    // the option -j N or -jN may be in any place, it is taken out of the arguments
    int left = 1;
    for (int i = 1; i < argc; i++)
    {
        if (strncmp(argv[i], "-j", 2) != 0)
        {
            argv[left++] = argv[i];
            continue;
        }
        const char *value = argv[i][2] != '\0' ? argv[i] + 2 : i + 1 < argc ? argv[++i] : "";
        const long n = strtol(value, NULL, 10); // a too great number gives LONG_MAX
        if (value[strspn(value, "0123456789")] != '\0' || *value == '\0' || n < 1)
        {
            usage(stderr);
            return 2;
        }
        njobs = n > MAX_JOBS ? MAX_JOBS : (int)n;
    }
    argc = left;
    if (njobs == 0)
        njobs = processors();
    if (argc > 1 && strcmp(argv[1], "rebuild") == 0)
    {
        rebuild = 1;
        argc--;
        argv++;
        if (argc > 1 && strcmp(argv[1], "all") != 0)
        {
            usage(stderr);
            return 2;
        }
    }
    if (argc > 1 && strcmp(argv[1], "install") == 0 && !rebuild && (argc == 2 || (argc == 3 && strcmp(argv[2], "all") == 0)))
    {
        install(argc == 3);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "uninstall") == 0 && !rebuild)
    {
        uninstall();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "test") == 0 && !rebuild && (argc == 2 || (argc == 3 && strcmp(argv[2], "all") == 0)))
        return test(argc == 3);
    if (argc > 2)
    {
        usage(stderr);
        return 2;
    }
    if (argc > 1)
    {
        if (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)
        {
            usage(stdout);
            return 0;
        }
        else if (strcmp(argv[1], "clean") == 0)
        {
            printf("=== Cleaning build artifacts ===\n");
            remove_tree("build");
            remove_tree("bin");
            remove_tree("lib");
            remove_tree("include");
            remove_test_builds();
            return 0;
        }
        else if (strcmp(argv[1], "all") == 0)
            last = 1;
        else
        {
            usage(stderr);
            return 2;
        }
    }
    detect_clang();
    probe_threads();
    if (rebuild)
        remove_artifacts();
    build_steps(last);
    printf("=======================================================\n");
    printf(" RefalAB build successfully completed!\n");
    if (done_steps == 0)
        printf(" Everything is up to date.\n");
    printf("=======================================================\n");
    printf("Run " SELF " install%s to install RefalAB.\n", last ? " all" : "");
    return 0;
}
