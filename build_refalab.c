// Copyright (c) 2026 Aleksandr Bocharov
// SPDX-License-Identifier: MIT
// 2026-12-17
// https://github.com/Aleksandr3Bocharov/refalab

//////////////////////////////////////////////////////////////////////////////
// build_refalab.c
// The builder of the RefalAB system: it needs only clang and no other tools
// or scripts. Build and run it with one command:
//     POSIX:   clang -DREFALAB_POSIX build_refalab.c -o build_refalab && ./build_refalab
//     Apple:   clang -DREFALAB_APPLE build_refalab.c -o build_refalab && ./build_refalab
//     Windows: clang build_refalab.c -o build_refalab.exe && build_refalab.exe
// Only the release variant is built by default.
// As everywhere in RefalAB, the directive REFALAB_POSIX selects the POSIX environment (Linux, BSD) and the directive
// REFALAB_APPLE selects the Apple environment (macOS); without them the Windows environment is assumed.
// The directives are independent and cannot be defined together. The builder does not check them against the real
// system: the one who builds the system is responsible for the right directive.
// Usage:
//     build_refalab              - build the release variant
//     build_refalab all          - build the release and the debug variants (-DREFALAB_DEBUG)
//     build_refalab rebuild      - remove all that was built, then build the release variant
//     build_refalab rebuild all  - remove all that was built, then build both variants
//     build_refalab install      - install the release variant that has been built (nothing is built)
//     build_refalab install all  - install both variants
//     build_refalab uninstall    - remove the installation
//     build_refalab clean        - remove build/, bin/, lib/ and include/
//     build_refalab help       - print this usage (also: -h, --help)
// After a successful build it offers to add the directory bin to the PATH of
// the user; "clean" removes it from PATH without asking.
//     Windows: the user variable Path in the registry (HKCU\Environment), the added directory
//              is remembered in HKCU\Software\RefalAB (BinDir) to remove the old one later;
//     POSIX, Apple: a block between the lines "# >>> refalab >>>" and "# <<< refalab <<<"
//              in the startup file of the shell (~/.zshrc, ~/.bashrc or ~/.profile).
// The build is incremental. A step is done again when its output is missing, is not newer than one of its inputs,
// is newer than its stamp (someone else wrote it) or the stamp differs from the current one. The stamp is the command
// of the step, the version, the target and the thread model of clang and a hash of the source and of the headers
// that clang has found for it (-MMD), so other flags, another clang or a file with an old date are not missed.
// The stamps are in build/<variant>/<target>/stamp. The stamp is removed before the step and written after its success,
// so a failed or an interrupted step is always done again.
// Result:
//     include/refalab.h                                 - the header for developers (a copy of src/include/refalab.h)
//     bin/refalabc, bin/refalabc_dbg                    - the compilers
//     bin/refalabb, bin/refalabb_dbg                    - the builders of RefalAB programs (src/builder, written in RefalAB)
//     lib/librefalab.a, lib/librefalab_dbg.a            - the libraries
//     bin/refalabdll[_dbg].dll, lib/librefalabdll[_dbg].a - the dynamic libraries and their import libraries (Windows)
//     lib/librefalabdll[_dbg].so                        - the dynamic libraries (POSIX)
//     lib/librefalabdll[_dbg].dylib                     - the dynamic libraries (Apple)
//     lib/obj/refalab_initiator[_dbg].o, lib/obj/refalab_debugger[_dbg].o
// The files with the suffix _dbg belong to the debug variant: "all" builds them.
// The intermediate files are in build/<variant>/<target>/, <target> is the target of clang (for example
// x86_64-pc-linux-gnu or i686-w64-windows-gnu), so the builds for different targets do not overwrite each other.
// bin/, lib/ and include/ also have a folder for every target. The builder refalabb works only from an installation,
// where there are no folders of the targets (see the installation below).
// Like the interpreter modules (see xfileio.c), it uses <dirent.h> and mkdir,
// which clang provides on both platforms. Files and directories are handled
// by C code, not by shell commands (mkdir -p, cp, rm do not exist in cmd.exe).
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

#if defined(REFALAB_POSIX) && defined(REFALAB_APPLE)
#error "REFALAB_POSIX and REFALAB_APPLE cannot be defined together"
#endif

#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
#include <direct.h>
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
#define PLATFORM_SRC "xplatform_win"    // the platform module built as xplatform.o
#define OTHER_PLATFORM_SRC1 "xplatform_posix" // the platform modules of the other platforms are not built
#define OTHER_PLATFORM_SRC2 "xplatform_apple"
#elif defined(REFALAB_APPLE)
#include <unistd.h>
#define MKDIR(path) mkdir(path, 0755)
#define GETCWD(buf, size) getcwd(buf, size)
#define RMDIR(path) rmdir(path)
#define LSTAT(path, st) lstat(path, st) // a symbolic link is removed, never followed
#define EXE ""
#define PLATFORM_CFLAGS " -DREFALAB_APPLE"
#define PLATFORM_LFLAGS ""
#define PLATFORM_SRC "xplatform_apple"
#define OTHER_PLATFORM_SRC1 "xplatform_win"
#define OTHER_PLATFORM_SRC2 "xplatform_posix"
#else
#include <unistd.h>
#define MKDIR(path) mkdir(path, 0755)
#define GETCWD(buf, size) getcwd(buf, size)
#define RMDIR(path) rmdir(path)
#define LSTAT(path, st) lstat(path, st) // a symbolic link is removed, never followed
#define EXE ""
#define PLATFORM_CFLAGS " -DREFALAB_POSIX"
#define PLATFORM_LFLAGS ""
#define PLATFORM_SRC "xplatform_posix"
#define OTHER_PLATFORM_SRC1 "xplatform_win"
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

// The target of clang as a name of a directory
static char target_dir[128];

static void fail(const char *what, const char *path)
{
    fprintf(stderr, "build: %s: %s\n", what, path);
    exit(1);
}

// Print and execute a command; stop the build if it fails.
// On Windows the command goes to cmd.exe, which takes '/' for an option
// delimiter, so the slashes of the paths are replaced with backslashes.
static void run_log(const char *command, const char *log)
{
    char cmd[CMD_SIZE];
    strncpy(cmd, command, sizeof cmd - 1);
    cmd[sizeof cmd - 1] = '\0';
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    for (char *p = cmd; *p != '\0'; p++)
        if (*p == '/')
            *p = '\\';
#endif
    printf("%s\n", cmd);
    fflush(stdout);
    if (system(cmd) != 0)
    {
        FILE *f = log != NULL ? fopen(log, "r") : NULL;
        if (f != NULL)
        {
            char line[1024];
            while (fgets(line, sizeof line, f) != NULL)
                fputs(line, stderr);
            fclose(f);
        }
        fail("command failed", cmd);
    }
}

static void run(const char *command)
{
    run_log(command, NULL);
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

// Get the version, the target and the thread model from the output of "clang -v"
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
    // the characters that a name of a directory cannot have are replaced by _ (as refalabb does)
    snprintf(target_dir, sizeof target_dir, "%s", target);
    for (char *c = target_dir; *c != '\0'; c++)
        if (strchr("/\\: *?\"<>|", *c) != NULL)
            *c = '_';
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
static void make_dir(const char *path)
{
    char buf[512];
    strncpy(buf, path, sizeof buf - 1);
    buf[sizeof buf - 1] = '\0';
    for (char *p = buf + 1; ; p++)
    {
        if (*p == '/' || *p == '\0')
        {
            char c = *p;
            *p = '\0';
            if (MKDIR(buf) != 0 && errno != EEXIST)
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

// Do the step by one command
static void do_step(void)
{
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
    do_step();
}

// Copy the header for developers to include/, only if it differs: the programs of the users are not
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
    if (t == NULL || fn != tn || memcmp(f, t, fn) != 0)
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
    }
    for (int i = 0; i < 3; i++)
    {
        snprintf(path, sizeof path, "%s/%s", out[i], target_dir);
        remove_tree(path);
        (void)RMDIR(out[i]);
    }
}

// Build the C compiler of RefalAB: bin/refalabc[_dbg]
static void build_comp(const variant_t *v)
{
    char *names[MAX_FILES];
    char objdir[128], obj[512], src[512], exe[256], link[CMD_SIZE];
    static char objs[MAX_FILES][512];
    int n = list_files("src/comp", ".c", names);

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
//   2. the release compiler bin/refalabc translates the copy into LLVM IR (.ll);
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
    // The objects of the compiler and not bin/refalabc: it is common to all targets and is linked again after
    // a change of the target, which is not a change of the compiler
    for (int i = 0; i < ncompiler; i++)
        add_input(compiler_objs[i]);
    if (begin_step())
    {
        copy_file(src, tmp);
        run_log(cmd, log);
        end_step();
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

    printf("=== Building interpreter (%s) ===\n", v->name);
    build_path(objdir, sizeof objdir, v, "inter");
    make_dir(objdir);
    build_path(src, sizeof src, v, "tmp"); // the temporary copies of the .ref modules
    make_dir(src);
    snprintf(lib, sizeof lib, "lib/%s/obj", target_dir);
    make_dir(lib);
    snprintf(lib, sizeof lib, "lib/%s/librefalab%s.a", target_dir, v->suffix);
    snprintf(ar, sizeof ar, "ar rcs %s", lib);

    // C modules: the initiator and the debugger go to lib/obj, the rest to the library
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
// Windows: bin/refalabdll[_dbg].dll and the import library lib/librefalabdll[_dbg].a; the code of Windows
// is position independent, so the objects of the static library are linked. The data of the library
// (the labels of the functions, refal) is imported by the MinGW auto-import of the linker.
// POSIX: lib/librefalabdll[_dbg].so, Apple: lib/librefalabdll[_dbg].dylib; they need position independent objects, which are built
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
        do_step();
#endif
        snprintf(objs[no++], sizeof objs[0], "%s", obj);
        strncat(link, " ", sizeof link - strlen(link) - 1);
        strncat(link, obj, sizeof link - strlen(link) - 1);
    }
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    // On MinGW clock_gettime is in the threads library (winpthread); it is linked into the DLL statically, so the DLL needs
    // no other DLL of MinGW. On POSIX and Apple clock_gettime is in the C library, no other library is needed.
    strncat(link, " -Wl,-Bstatic -pthread", sizeof link - strlen(link) - 1);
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

// Build the builder of RefalAB programs bin/refalabb[_dbg]: it is a RefalAB program (the modules
// src/builder/*.ref), so it is compiled like the RefalAB modules of the interpreter and linked
// with the standard initiator and the library of the variant. The builder itself is not used
// to build the RefalAB system, only to build the programs of the users.
static void build_builder(const variant_t *v)
{
    char *rnames[MAX_FILES];
    char objdir[128], obj[512], src[512], exe[256], init[256], lib[256], link[CMD_SIZE], tail[512];
    static char objs[MAX_FILES][512];
    int nr = list_files("src/builder", ".ref", rnames);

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

// Windows: the user variable Path in the registry (HKCU\Environment). The directory that was added
// to Path is remembered in HKCU\Software\RefalAB, the value BinDir: it is what lets the old directory
// (installed elsewhere before) be found and removed. The type of Path (REG_SZ or REG_EXPAND_SZ) is kept.

#define APP_KEY "Software\\RefalAB"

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

// PATH_CHECK:  returns 1 if dir is in Path and it is the directory remembered in BinDir.
// PATH_ADD:    removes the remembered directory from Path (if it is another one), adds dir, remembers dir.
// PATH_REMOVE: removes the remembered directory and dir from Path, forgets the remembered one;
//              returns 1 if something was removed from Path.
static int user_path(const char *dir, int op)
{
    HKEY env, app;
    DWORD type;
    int result = 0, changed = 0;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &env) != ERROR_SUCCESS)
    {
        fprintf(stderr, "build: cannot open the user environment in the registry\n");
        return 0;
    }
    char *saved = strdup(""); // the directory added by the previous run
    if (RegOpenKeyExA(HKEY_CURRENT_USER, APP_KEY, 0, KEY_QUERY_VALUE, &app) == ERROR_SUCCESS)
    {
        free(saved);
        saved = reg_read(app, "BinDir", NULL);
        RegCloseKey(app);
    }
    char *old = reg_read(env, "Path", &type);
    if (type != REG_SZ && type != REG_EXPAND_SZ)
        type = REG_EXPAND_SZ;
    size_t cap = strlen(old) + strlen(saved) + strlen(dir) + 8;
    char *work = calloc(cap, 1), *next = calloc(cap, 1);
    if (saved == NULL || work == NULL || next == NULL)
        fail("out of memory", "PATH");

    if (op == PATH_CHECK)
    {
        size_t dl = trimmed_length(dir, strlen(dir));
        result = path_rewrite(old, dir, NULL) > 0 && trimmed_length(saved, strlen(saved)) == dl &&
                 _strnicmp(saved, dir, dl) == 0;
    }
    else
    {
        // 1. Drop the remembered directory (it may be the place of an earlier installation)
        path_rewrite(old, saved, work);
        if (op == PATH_REMOVE)
        {
            // 2. Drop the current one, even if it was not remembered
            result = path_rewrite(old, saved, NULL) > 0;
            strcpy(next, work);
            if (path_rewrite(next, dir, work) > 0)
                result = 1;
        }
        else
        {
            // 2. Add the current one unless the user has already added it by hand
            if (path_rewrite(work, dir, NULL) == 0)
            {
                if (work[0] != '\0')
                    strcat(work, ";");
                strcat(work, dir);
            }
        }
        if (strcmp(work, old) != 0)
        {
            reg_write(env, "Path", type, work);
            changed = 1;
        }
        // 3. Remember (or forget) the directory
        if (op == PATH_ADD)
        {
            if (RegCreateKeyExA(HKEY_CURRENT_USER, APP_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &app, NULL) == ERROR_SUCCESS)
            {
                reg_write(app, "BinDir", REG_SZ, dir);
                RegCloseKey(app);
            }
            changed = 1;
        }
        else if (saved[0] != '\0')
        {
            RegDeleteKeyA(HKEY_CURRENT_USER, APP_KEY);
            changed = 1;
        }
        if (changed)
            broadcast_change();
    }
    RegCloseKey(env);
    free(saved);
    free(old);
    free(work);
    free(next);
    return result;
}

#endif

//////////////////////////////////////////////////////////////////////////////
// The installation
//////////////////////////////////////////////////////////////////////////////

// There is one installation: bin/, lib/ and include/ of one target without the folders of the targets, in
// %LOCALAPPDATA%\Programs\RefalAB on Windows and in /opt/refalab on POSIX and Apple. On POSIX and Apple the programs
// are reached by symbolic links in /usr/local/bin, so PATH is not changed.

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

// HKCU\Software\RefalAB, the value InstallDir: the place of the installation, for uninstall
static void remember_install(const char *dir)
{
    HKEY app;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, APP_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &app, NULL) != ERROR_SUCCESS)
        fail("cannot write to the registry", APP_KEY);
    reg_write(app, "InstallDir", REG_SZ, dir);
    RegCloseKey(app);
}

static void installed_dir(char *dir, size_t size)
{
    HKEY app;
    install_dir(dir, size);
    if (RegOpenKeyExA(HKEY_CURRENT_USER, APP_KEY, 0, KEY_QUERY_VALUE, &app) == ERROR_SUCCESS)
    {
        char *saved = reg_read(app, "InstallDir", NULL);
        if (saved[0] != '\0')
            snprintf(dir, size, "%s", saved);
        free(saved);
        RegCloseKey(app);
    }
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

// install [all]: nothing is built here, all the files must be already built; then the old installation is removed
static void install(int last)
{
    char dir[512], to[900], parent[900];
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
        fail("nothing is installed, first run", last ? "build_refalab all" : "build_refalab");
    install_dir(dir, sizeof dir);
#if defined(REFALAB_POSIX) || defined(REFALAB_APPLE)
    need_root("install");
    check_links(dir);
    umask(022);
    remove_links(dir);
#endif
    printf("=== Installing to %s ===\n", dir);
    remove_tree(dir); // the files are created anew, never overwritten (that matters for the signed files of macOS)
    for (int i = 0; i < nitems; i++)
    {
        snprintf(to, sizeof to, "%s/%s", dir, items[i].to);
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
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    offer_path(dir); // before InstallDir: PATH_ADD keeps the key, PATH_REMOVE would delete it
    remember_install(dir);
#else
    make_links(dir, last);
#endif
    printf("RefalAB is installed.\n");
}

static void uninstall(void)
{
    char dir[600];
    struct stat st;
    int found = 0;
#if !defined(REFALAB_POSIX) && !defined(REFALAB_APPLE)
    char bin[700];
    installed_dir(dir, sizeof dir);
    found = stat(dir, &st) == 0;
    windows_bin(dir, bin, sizeof bin);
    if (user_path(bin, PATH_REMOVE) > 0) // also forgets the key HKCU\Software\RefalAB
    {
        printf("Removed the RefalAB bin directory from PATH. Open a new terminal for the change to take effect.\n");
        found = 1;
    }
    RegDeleteKeyA(HKEY_CURRENT_USER, APP_KEY);
#else
    install_dir(dir, sizeof dir);
    found = lstat(dir, &st) == 0;
    need_root("uninstall");
    found |= remove_links(dir) > 0;
#endif
    remove_tree(dir);
    printf(found ? "RefalAB is uninstalled.\n" : "RefalAB is not installed.\n");
}

static void usage(FILE *f)
{
    fprintf(f, "usage: build_refalab [command]\n"
               "  (none)         build the release variant\n"
               "  all            build the release and the debug variants\n"
               "  rebuild [all]  remove all that was built (both variants), then build\n"
               "  install [all]  install the built release variant (all: also the debug one)\n"
               "  uninstall      remove the installation\n"
               "  clean          remove build, bin, lib and include\n"
               "  help           print this text (also: -h, --help)\n");
}

int main(int argc, char *argv[])
{
    int last = 0, rebuild = 0; // the last variant to build: 0 - release, 1 - debug (the release one is always built)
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
    if (rebuild)
        remove_artifacts();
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
    printf("=======================================================\n");
    printf(" RefalAB build successfully completed!\n");
    if (done_steps == 0)
        printf(" Everything is up to date.\n");
    printf("=======================================================\n");
    printf("Run build_refalab install%s to install RefalAB.\n", last ? " all" : "");
    return 0;
}
