/* cc-style driver (vault/CONTRACT.md, sections 2.3 and 2.4): parses the
 * command line, runs the compiler in process and `as`/`ld` from PATH. */
#include "cincel.h"

#include <errno.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum Mode {
    MODE_LINK,
    MODE_OBJECT,     /* -c */
    MODE_ASSEMBLY,   /* -S */
    MODE_PREPROCESS  /* -E (or -M/-MM) */
} Mode;

typedef enum LinkKind {
    LINK_EXEC,
    LINK_PIE,
    LINK_SHARED
} LinkKind;

/* Command-line items whose relative order matters to the linker. */
typedef enum ItemKind {
    ITEM_FILE,
    ITEM_LINK_ARG /* -l, -Wl, and -Xlinker arguments */
} ItemKind;

typedef struct Item {
    ItemKind kind;
    const char *text;
    InputLang lang;
} Item;

typedef Vec(Item) ItemVec;

static const char *const system_lib_dirs[] = {
    "/usr/local/lib",
    "/usr/lib/x86_64-linux-gnu",
    "/lib/x86_64-linux-gnu",
    "/usr/lib64",
    "/lib64",
    "/usr/lib",
    "/lib",
    NULL,
};

#define DYNAMIC_LINKER "/lib64/ld-linux-x86-64.so.2"

static Options opt;
static Mode mode = MODE_LINK;
static LinkKind link_kind = LINK_EXEC;
static const char *output; /* -o */
static ItemVec items;
static StrVec lib_dirs; /* -L */
static int rdynamic;
static int print_only; /* -### */

/* ---- temporaries and partial outputs ---- */

static char *tmp_dir;
static StrVec tmp_files;
static unsigned tmp_counter;
/* Output being written by the current step; removed if cincel exits before
 * the step finishes. */
static const char *pending_output;
/* Heap strings the driver builds and uses until exit; kept here so that
 * they stay reachable (a leak checker sees no lost memory). */
static StrVec kept;

static const char *keep(char *s)
{
    vec_push(&kept, s);
    return s;
}

static void cleanup(void)
{
    if (pending_output)
        unlink(pending_output);
    for (size_t i = 0; i < tmp_files.len; i++)
        unlink(tmp_files.data[i]);
    if (tmp_dir)
        rmdir(tmp_dir);
}

static const char *temp_path(const char *stem, const char *ext)
{
    if (!tmp_dir) {
        const char *base = getenv("TMPDIR");
        if (!base || !*base)
            base = "/tmp";
        char *templ = format("%s/cincel-XXXXXX", base);
        if (!mkdtemp(templ))
            fatal("cannot create a temporary directory in %s: %s", base, strerror(errno));
        tmp_dir = templ;
    }
    char *path = format("%s/%u-%s%s", tmp_dir, tmp_counter++, stem, ext);
    vec_push(&tmp_files, path);
    return path;
}

/* ---- paths ---- */

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* Extension after the last dot of the base name, or "". */
static const char *extension(const char *path)
{
    const char *b = base_name(path);
    const char *dot = strrchr(b, '.');
    return dot && dot != b ? dot + 1 : "";
}

/* Base name without its extension. */
static char *stem(const char *path)
{
    const char *b = base_name(path);
    const char *dot = strrchr(b, '.');
    return xstrndup(b, dot && dot != b ? (size_t)(dot - b) : strlen(b));
}

/* `path` with its extension replaced by `ext` (directory kept). */
static char *replace_extension(const char *path, const char *ext)
{
    const char *b = base_name(path);
    const char *dot = strrchr(b, '.');
    size_t n = dot && dot != b ? (size_t)(dot - path) : strlen(path);
    return format("%.*s%s", (int)n, path, ext);
}

static int is_regular_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int is_directory(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static InputLang lang_from_extension(const char *path)
{
    const char *ext = extension(path);
    if (strcmp(ext, "c") == 0)
        return LANG_C;
    if (strcmp(ext, "i") == 0)
        return LANG_CPP_OUTPUT;
    if (strcmp(ext, "s") == 0)
        return LANG_ASM;
    if (strcmp(ext, "S") == 0)
        return LANG_ASM_CPP;
    return LANG_LINKER;
}

/* ---- command-line parsing ---- */

static void print_version(FILE *f)
{
    fprintf(f, "cincel %s\n", CINCEL_VERSION);
}

/* Value of an option that takes an argument either joined (`-Ofoo`) or as
 * the next word (`-O foo`). */
static const char *option_value(const char *arg, size_t name_len, int argc, char **argv, int *i)
{
    if (arg[name_len])
        return arg + name_len;
    if (*i + 1 >= argc)
        fatal("missing argument to '%s'", arg);
    return argv[++*i];
}

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static void parse_std(const char *arg, const char *name)
{
    static const struct {
        const char *name;
        LangStd std;
    } table[] = {
        {"c89", STD_C89},   {"c90", STD_C89},   {"iso9899:1990", STD_C89},
        {"gnu89", STD_GNU89}, {"gnu90", STD_GNU89},
        {"c99", STD_C99},   {"iso9899:1999", STD_C99}, {"gnu99", STD_GNU99},
        {"c11", STD_C11},   {"iso9899:2011", STD_C11}, {"gnu11", STD_GNU11},
        {"c17", STD_C17},   {"c18", STD_C17},   {"iso9899:2017", STD_C17},
        {"iso9899:2018", STD_C17}, {"gnu17", STD_GNU17}, {"gnu18", STD_GNU17},
    };
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (strcmp(table[i].name, name) == 0) {
            opt.std = table[i].std;
            return;
        }
    }
    fatal("unrecognized language standard in '%s'", arg);
}

static void parse_optimization(const char *arg)
{
    const char *level = arg + 2;
    if (strcmp(level, "0") == 0)
        opt.opt_level = 0;
    else if (strcmp(level, "") == 0 || strcmp(level, "1") == 0)
        opt.opt_level = 1;
    else if (strcmp(level, "2") == 0 || strcmp(level, "s") == 0 || strcmp(level, "g") == 0 ||
             strcmp(level, "z") == 0)
        opt.opt_level = 2;
    else if (strcmp(level, "3") == 0 || strcmp(level, "fast") == 0)
        opt.opt_level = 3;
    else
        fatal("unrecognized optimization level '%s'", arg);
}

static InputLang parse_lang(const char *name)
{
    if (strcmp(name, "c") == 0)
        return LANG_C;
    if (strcmp(name, "cpp-output") == 0)
        return LANG_CPP_OUTPUT;
    if (strcmp(name, "assembler") == 0)
        return LANG_ASM;
    if (strcmp(name, "assembler-with-cpp") == 0)
        return LANG_ASM_CPP;
    if (strcmp(name, "none") == 0)
        return LANG_NONE;
    fatal("language '%s' not recognized", name);
}

static void add_link_arg(const char *text)
{
    vec_push(&items, ((Item){ITEM_LINK_ARG, text, LANG_NONE}));
}

/* -Wl,a,b passes "a" and "b" to ld. */
static void add_wl_args(const char *list)
{
    const char *p = list;
    for (;;) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        add_link_arg(xstrndup(p, n));
        if (!comma)
            break;
        p = comma + 1;
    }
}

static void parse_args(int argc, char **argv)
{
    InputLang lang = LANG_NONE; /* current -x */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (a[0] != '-' || strcmp(a, "-") == 0) {
            vec_push(&items, ((Item){ITEM_FILE, a, lang}));
            continue;
        }

        /* Exact names first, so prefixes below cannot swallow them. */
        if (strcmp(a, "--version") == 0) {
            print_version(stdout);
            die(0);
        } else if (strcmp(a, "-v") == 0) {
            opt.verbose = 1;
        } else if (strcmp(a, "-###") == 0) {
            print_only = 1;
        } else if (strcmp(a, "-E") == 0) {
            mode = MODE_PREPROCESS;
        } else if (strcmp(a, "-S") == 0) {
            mode = MODE_ASSEMBLY;
        } else if (strcmp(a, "-c") == 0) {
            mode = MODE_OBJECT;
        } else if (strcmp(a, "-static") == 0) {
            fatal("'-static' is not supported: static linking needs libgcc, which cincel does not use");
        } else if (strcmp(a, "-shared") == 0) {
            link_kind = LINK_SHARED;
        } else if (strcmp(a, "-pie") == 0) {
            link_kind = LINK_PIE;
        } else if (strcmp(a, "-no-pie") == 0) {
            link_kind = LINK_EXEC;
        } else if (strcmp(a, "-rdynamic") == 0) {
            rdynamic = 1;
        } else if (strcmp(a, "-pthread") == 0) {
            /* As with other cc drivers: _REENTRANT for the headers, and
             * -lpthread at link time. */
            opt.pthread = 1;
            vec_push(&opt.macros, ((MacroArg){'D', "_REENTRANT"}));
        } else if (strcmp(a, "-dumpmachine") == 0) {
            printf("x86_64-linux-gnu\n");
            die(0);
        } else if (strcmp(a, "-dumpversion") == 0) {
            printf("%s\n", CINCEL_VERSION);
            die(0);
        } else if (strcmp(a, "-nostdinc") == 0) {
            opt.nostdinc = 1;
        } else if (strcmp(a, "-ansi") == 0) {
            opt.std = STD_C89;
        } else if (strcmp(a, "-fpermissive") == 0) {
            opt.permissive = 1;
        } else if (strcmp(a, "-fdump-ir") == 0) {
            opt.dump_ir = 1;
        } else if (strcmp(a, "-fdump-ssa") == 0) {
            opt.dump_ssa = 1;
        } else if (strcmp(a, "-fverify-ssa") == 0) {
            opt.verify_ssa = 1;
        } else if (strcmp(a, "-w") == 0) {
            diag_no_warnings = 1;
        } else if (strcmp(a, "-pipe") == 0 || strcmp(a, "-pedantic") == 0 ||
                   strcmp(a, "-pedantic-errors") == 0 || strcmp(a, "-m64") == 0) {
            /* accepted and ignored */
        } else if (strcmp(a, "-M") == 0) {
            opt.dep_mode = DEP_ONLY_ALL;
        } else if (strcmp(a, "-MM") == 0) {
            opt.dep_mode = DEP_ONLY_USER;
        } else if (strcmp(a, "-MD") == 0) {
            opt.dep_mode = DEP_SIDE_ALL;
        } else if (strcmp(a, "-MMD") == 0) {
            opt.dep_mode = DEP_SIDE_USER;
        } else if (strcmp(a, "-MP") == 0) {
            opt.dep_phony = 1;
        } else if (starts_with(a, "-MF")) {
            opt.dep_file = option_value(a, 3, argc, argv, &i);
        } else if (starts_with(a, "-MT")) {
            vec_push(&opt.dep_targets, ((DepTarget){option_value(a, 3, argc, argv, &i), 0}));
        } else if (starts_with(a, "-MQ")) {
            vec_push(&opt.dep_targets, ((DepTarget){option_value(a, 3, argc, argv, &i), 1}));
        } else if (strcmp(a, "-Xlinker") == 0) {
            if (i + 1 >= argc)
                fatal("missing argument to '%s'", a);
            add_link_arg(argv[++i]);
        } else if (starts_with(a, "-Wl,")) {
            add_wl_args(a + 4);
        } else if (starts_with(a, "-W") || starts_with(a, "-g") || starts_with(a, "-f") ||
                   starts_with(a, "-march=") || starts_with(a, "-mtune=")) {
            /* accepted and ignored (vault/CONTRACT.md, section 2.4) */
        } else if (starts_with(a, "-std=")) {
            parse_std(a, a + 5);
        } else if (starts_with(a, "-O")) {
            parse_optimization(a);
        } else if (strcmp(a, "-isystem") == 0 || starts_with(a, "-isystem")) {
            vec_push(&opt.system_dirs, option_value(a, 8, argc, argv, &i));
        } else if (strcmp(a, "-iquote") == 0 || starts_with(a, "-iquote")) {
            vec_push(&opt.quote_dirs, option_value(a, 7, argc, argv, &i));
        } else if (strcmp(a, "-idirafter") == 0 || starts_with(a, "-idirafter")) {
            vec_push(&opt.after_dirs, option_value(a, 10, argc, argv, &i));
        } else if (strcmp(a, "-include") == 0 || starts_with(a, "-include")) {
            vec_push(&opt.preincludes, option_value(a, 8, argc, argv, &i));
        } else if (starts_with(a, "-I")) {
            vec_push(&opt.include_dirs, option_value(a, 2, argc, argv, &i));
        } else if (starts_with(a, "-D")) {
            vec_push(&opt.macros, ((MacroArg){'D', option_value(a, 2, argc, argv, &i)}));
        } else if (starts_with(a, "-U")) {
            vec_push(&opt.macros, ((MacroArg){'U', option_value(a, 2, argc, argv, &i)}));
        } else if (starts_with(a, "-o")) {
            output = option_value(a, 2, argc, argv, &i);
        } else if (starts_with(a, "-x")) {
            lang = parse_lang(option_value(a, 2, argc, argv, &i));
        } else if (starts_with(a, "-l")) {
            add_link_arg(format("-l%s", option_value(a, 2, argc, argv, &i)));
        } else if (starts_with(a, "-L")) {
            vec_push(&lib_dirs, option_value(a, 2, argc, argv, &i));
        } else {
            fatal("unrecognized command-line option '%s'", a);
        }
    }
}

/* ---- running commands ---- */

/* Prints a command the way -### and -v show it: each word in quotes. */
static void print_command(const char *const *argv)
{
    for (size_t i = 0; argv[i]; i++) {
        fputs(" \"", stderr);
        for (const char *p = argv[i]; *p; p++) {
            if (*p == '"' || *p == '\\')
                fputc('\\', stderr);
            fputc(*p, stderr);
        }
        fputc('"', stderr);
    }
    fputc('\n', stderr);
}

/* Runs argv (searched in PATH) and waits for it. Returns 0 on success. */
static int run_command(StrVec *args)
{
    vec_push(args, NULL);
    const char *const *argv = args->data;
    if (print_only || opt.verbose)
        print_command(argv);
    if (print_only)
        return 0;

    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0)
        fatal("cannot fork: %s", strerror(errno));
    if (pid == 0) {
        execvp(argv[0], (char *const *)args->data);
        fprintf(stderr, "cincel: error: cannot execute '%s': %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            fatal("cannot wait for '%s': %s", argv[0], strerror(errno));
    }
    if (WIFEXITED(status)) {
        if (WEXITSTATUS(status) == 0)
            return 0;
        if (WEXITSTATUS(status) != 127)
            fprintf(stderr, "cincel: error: '%s' exited with status %d\n", argv[0],
                    WEXITSTATUS(status));
        return 1;
    }
    if (WIFSIGNALED(status))
        fprintf(stderr, "cincel: error: '%s' terminated by signal %d\n", argv[0],
                WTERMSIG(status));
    return 1;
}

/* ---- steps ---- */

/* Default target of a dependency rule, and the -MD file. */
static void dependency_names(const char *input, const char *out, CompileJob *job)
{
    if (opt.dep_mode == DEP_NONE)
        return;
    char *s = stem(input);
    if (mode == MODE_OBJECT && out)
        job->dep_target = out;
    else
        job->dep_target = keep(format("%s.o", s));

    if (opt.dep_file)
        job->dep_file = opt.dep_file;
    else if (opt.dep_mode == DEP_ONLY_ALL || opt.dep_mode == DEP_ONLY_USER)
        job->dep_file = output && strcmp(output, "-") != 0 ? output : NULL;
    else if (output && strcmp(output, "-") != 0 && mode != MODE_LINK)
        job->dep_file = keep(replace_extension(output, ".d"));
    else
        job->dep_file = keep(format("%s.d", s));
    free(s);
}

/* Preprocesses or compiles `input` to `out` (NULL: standard output). */
static void run_compiler(const char *input, InputLang lang, CompileStage stage, const char *out,
                         const char *final_out)
{
    CompileJob job = {input, lang, stage, out, NULL, NULL};
    dependency_names(input, final_out, &job);
    if (print_only || opt.verbose)
        fprintf(stderr, " (internal) \"%s\" \"%s\" \"-o\" \"%s\"\n",
                stage == STAGE_PREPROCESS ? "preprocess" : "compile", input, out ? out : "-");
    if (print_only)
        return;
    pending_output = out;
    if (compile_c(&opt, &job) != 0)
        die(EXIT_ERROR);
    pending_output = NULL;
}

static void assemble(const char *input, const char *out)
{
    StrVec args = {0};
    vec_push(&args, "as");
    vec_push(&args, "--64");
    vec_push(&args, "-o");
    vec_push(&args, out);
    /* Without a file name, as reads standard input. */
    if (strcmp(input, "-") != 0)
        vec_push(&args, input);
    pending_output = out;
    if (run_command(&args) != 0)
        die(EXIT_ERROR);
    pending_output = NULL;
    vec_free(&args);
}

/* Looks for a startup object in -L and then the system directories. */
static const char *find_startup_file(const char *name)
{
    for (size_t i = 0; i < lib_dirs.len; i++) {
        char *p = format("%s/%s", lib_dirs.data[i], name);
        if (is_regular_file(p))
            return keep(p);
        free(p);
    }
    for (size_t i = 0; system_lib_dirs[i]; i++) {
        char *p = format("%s/%s", system_lib_dirs[i], name);
        if (is_regular_file(p))
            return keep(p);
        free(p);
    }
    fatal("cannot find '%s' in the library search path", name);
}

/* ld -m elf_x86_64 --dynamic-linker ... crt1.o crti.o objects -lc crtn.o
 * (vault/CONTRACT.md, section 2.3). Libraries are searched in -L and then the
 * system directories, in that order, and nowhere else (-nostdlib). */
static void link_objects(const StrVec *inputs)
{
    const char *out = output ? output : "a.out";
    StrVec args = {0};
    vec_push(&args, "ld");
    vec_push(&args, "-m");
    vec_push(&args, "elf_x86_64");
    if (link_kind != LINK_SHARED) {
        vec_push(&args, "--dynamic-linker");
        vec_push(&args, DYNAMIC_LINKER);
    }
    if (link_kind == LINK_PIE)
        vec_push(&args, "-pie");
    else if (link_kind == LINK_SHARED)
        vec_push(&args, "-shared");
    if (rdynamic)
        vec_push(&args, "-export-dynamic");
    vec_push(&args, "-nostdlib");
    for (size_t i = 0; i < lib_dirs.len; i++)
        vec_push(&args, keep(format("-L%s", lib_dirs.data[i])));
    for (size_t i = 0; system_lib_dirs[i]; i++)
        if (is_directory(system_lib_dirs[i]))
            vec_push(&args, keep(format("-L%s", system_lib_dirs[i])));
    vec_push(&args, "-o");
    vec_push(&args, out);
    if (link_kind == LINK_EXEC)
        vec_push(&args, find_startup_file("crt1.o"));
    else if (link_kind == LINK_PIE)
        vec_push(&args, find_startup_file("Scrt1.o"));
    vec_push(&args, find_startup_file("crti.o"));
    for (size_t i = 0; i < inputs->len; i++)
        vec_push(&args, inputs->data[i]);
    if (opt.pthread)
        vec_push(&args, "-lpthread");
    vec_push(&args, "-lc");
    vec_push(&args, find_startup_file("crtn.o"));

    pending_output = out;
    if (run_command(&args) != 0)
        die(EXIT_ERROR);
    pending_output = NULL;
    vec_free(&args);
}

static int is_stdout(const char *path)
{
    return !path || strcmp(path, "-") == 0;
}

/* Number of files that produce an output of their own in this mode. */
static size_t count_outputs(void)
{
    size_t n = 0;
    for (size_t i = 0; i < items.len; i++) {
        if (items.data[i].kind != ITEM_FILE)
            continue;
        InputLang l = items.data[i].lang;
        if ((mode == MODE_OBJECT && l != LANG_LINKER) ||
            (mode == MODE_ASSEMBLY && (l == LANG_C || l == LANG_CPP_OUTPUT)) ||
            (mode == MODE_PREPROCESS && (l == LANG_C || l == LANG_ASM_CPP)))
            n++;
    }
    return n;
}

static void process_file(const Item *it, StrVec *link_inputs)
{
    const char *in = it->text;
    char *s = stem(in);
    switch (mode) {
    case MODE_PREPROCESS:
        if (it->lang == LANG_C || it->lang == LANG_ASM_CPP)
            run_compiler(in, it->lang, STAGE_PREPROCESS, is_stdout(output) ? NULL : output, NULL);
        break;

    case MODE_ASSEMBLY:
        if (it->lang == LANG_C || it->lang == LANG_CPP_OUTPUT) {
            const char *out = output ? output : keep(format("%s.s", s));
            run_compiler(in, it->lang, STAGE_ASSEMBLY, is_stdout(out) ? NULL : out, out);
        } else {
            warning("%s: input file unused because compilation is not done", in);
        }
        break;

    case MODE_OBJECT: {
        if (it->lang == LANG_LINKER) {
            warning("%s: linker input file unused because linking is not done", in);
            break;
        }
        const char *out = output ? output : keep(format("%s.o", s));
        if (it->lang == LANG_ASM) {
            assemble(in, out);
        } else {
            const char *tmp_s = temp_path(s, ".s");
            CompileStage stage = it->lang == LANG_ASM_CPP ? STAGE_PREPROCESS : STAGE_ASSEMBLY;
            run_compiler(in, it->lang, stage, tmp_s, out);
            assemble(tmp_s, out);
        }
        break;
    }

    case MODE_LINK:
        if (it->lang == LANG_LINKER) {
            vec_push(link_inputs, in);
        } else if (it->lang == LANG_ASM) {
            const char *tmp_o = temp_path(s, ".o");
            assemble(in, tmp_o);
            vec_push(link_inputs, tmp_o);
        } else {
            const char *tmp_s = temp_path(s, ".s");
            const char *tmp_o = temp_path(s, ".o");
            CompileStage stage = it->lang == LANG_ASM_CPP ? STAGE_PREPROCESS : STAGE_ASSEMBLY;
            run_compiler(in, it->lang, stage, tmp_s, NULL);
            assemble(tmp_s, tmp_o);
            vec_push(link_inputs, tmp_o);
        }
        break;
    }
    free(s);
}

/* The passes after the parser walk expression trees recursively; their
 * height is bounded (MAX_PARSE_DEPTH, MAX_CHAIN_HEIGHT in parse.h) and this
 * is the stack those bounds are measured against. The main thread's stack
 * grows on demand up to the soft limit, so raising it here is enough. */
#define STACK_BYTES ((rlim_t)256 << 20)

static void raise_stack_limit(void)
{
    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) != 0 || rl.rlim_cur == RLIM_INFINITY ||
        rl.rlim_cur >= STACK_BYTES)
        return;
    rlim_t want = STACK_BYTES;
    if (rl.rlim_max != RLIM_INFINITY && rl.rlim_max < want)
        want = rl.rlim_max;
    if (want > rl.rlim_cur) {
        rl.rlim_cur = want;
        setrlimit(RLIMIT_STACK, &rl);
    }
}

int main(int argc, char **argv)
{
    raise_stack_limit();
    exit_hook = cleanup;
    opt.std = STD_GNU11;
    parse_args(argc, argv);

    if (opt.verbose)
        print_version(stderr);

    if (opt.dep_mode == DEP_ONLY_ALL || opt.dep_mode == DEP_ONLY_USER)
        mode = MODE_PREPROCESS;

    size_t nfiles = 0;
    for (size_t i = 0; i < items.len; i++) {
        Item *it = &items.data[i];
        if (it->kind != ITEM_FILE)
            continue;
        nfiles++;
        if (strcmp(it->text, "-") == 0) {
            if (it->lang == LANG_NONE) {
                if (mode != MODE_PREPROCESS)
                    fatal("'-x' is required when the input is standard input");
                it->lang = LANG_C;
            }
        } else {
            if (it->lang == LANG_NONE)
                it->lang = lang_from_extension(it->text);
            if (access(it->text, R_OK) != 0)
                fatal("%s: %s", it->text, strerror(errno));
        }
    }
    if (nfiles == 0) {
        if (opt.verbose || print_only)
            die(0);
        fatal("no input files");
    }
    if (output && mode != MODE_LINK && count_outputs() > 1)
        fatal("cannot specify '-o' with '-c', '-S' or '-E' and several input files");

    StrVec link_inputs = {0};
    for (size_t i = 0; i < items.len; i++) {
        const Item *it = &items.data[i];
        if (it->kind == ITEM_FILE)
            process_file(it, &link_inputs);
        else if (mode == MODE_LINK)
            vec_push(&link_inputs, it->text);
    }
    if (mode == MODE_LINK)
        link_objects(&link_inputs);
    vec_free(&link_inputs);
    die(0);
}
