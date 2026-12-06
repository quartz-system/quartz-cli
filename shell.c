#include "scheme-private.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wordexp.h>

static pointer usage_error(scheme *interpreter, const char *message)
{
    fprintf(stderr, "quartz: %s\n", message);
    return mk_integer(interpreter, 2);
}

static int text_argument(pointer value)
{
    return is_string(value) &&
           (size_t)value->_object._string._length == strlen(string_value(value));
}

/* Route explicit executable .sh paths with conventional shell shebangs.
 * Other commands still use normal executable lookup and kernel dispatch. */
static const char *script_interpreter(const char *path, char header[256],
                                      char **option)
{
    size_t length = strlen(path);
    if (length < 3 || strcmp(path + length - 3, ".sh") ||
        !strchr(path, '/') || access(path, X_OK) < 0)
        return NULL;

    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return NULL;
    struct stat attributes;
    ssize_t count = fstat(fd, &attributes) == 0 && S_ISREG(attributes.st_mode)
        ? read(fd, header, 255) : -1;
    close(fd);
    if (count < 2 || header[0] != '#' || header[1] != '!')
        return NULL;

    char *end = memchr(header, '\n', (size_t)count);
    if (!end && count == 255)
        return NULL;
    if (!end)
        end = header + count;
    while (end > header + 2 && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    *end = '\0';

    char *name = header + 2 + strspn(header + 2, " \t");
    char *argument = name + strcspn(name, " \t");
    if (*argument) {
        *argument++ = '\0';
        argument += strspn(argument, " \t");
    }
    if (!strcmp(name, "/usr/bin/env") || !strcmp(name, "/bin/env")) {
        name = argument;
        argument = end;
    }

    const char *program = NULL;
    if (!strcmp(name, "/bin/bash") || !strcmp(name, "/usr/bin/bash") ||
        !strcmp(name, "bash"))
        program = "quartz-bash";
    else if (!strcmp(name, "/bin/sh") || !strcmp(name, "/usr/bin/sh") ||
             !strcmp(name, "sh"))
        program = "/bin/sh";
    if (*argument)
        *option = argument;
    return program;
}

static void exec_command(char *const argv[])
{
    char header[256];
    char *option = NULL;
    const char *interpreter = script_interpreter(argv[0], header, &option);
    if (!interpreter) {
        execvp(argv[0], argv);
        return;
    }

    size_t count = 0;
    while (argv[count])
        ++count;
    size_t index = 0;
    char **script_argv = calloc(count + 4, sizeof(*script_argv));
    if (!script_argv)
        return;
    script_argv[index++] = (char *)interpreter;
    if (option)
        script_argv[index++] = option;
    script_argv[index++] = "--";
    memcpy(script_argv + index, argv, count * sizeof(*argv));
    execvp(interpreter, script_argv);
    int error = errno;
    free(script_argv);
    errno = error;
}

static int execute_command(char *const argv[])
{
    /* Pass arguments directly. Scheme strings are never expanded by a shell. */
    pid_t child = fork();
    if (child == 0) {
        signal(SIGINT, SIG_DFL);
        exec_command(argv);
        int status = errno == ENOENT ? 127 : 126;
        perror(argv[0]);
        _exit(status);
    }
    if (child < 0) {
        perror("quartz: fork");
        return 125;
    }

    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR)
            continue;
        perror("quartz: wait");
        return 125;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static pointer run_command_with_prefix(scheme *interpreter, pointer arguments,
                                       const char *program, const char *action)
{
    int count = list_length(interpreter, arguments);
    int prefix = program ? (action ? 2 : 1) : 0;
    if (count < 0 || count + prefix < 1)
        return usage_error(interpreter, "expected (run \"program\" \"argument\" ...)");

    char **argv = calloc((size_t)count + prefix + 1, sizeof(*argv));
    if (!argv) {
        perror("quartz: allocate arguments");
        return mk_integer(interpreter, 125);
    }
    if (program)
        argv[0] = (char *)program;
    if (action)
        argv[1] = (char *)action;
    for (int i = prefix; i < count + prefix; ++i, arguments = pair_cdr(arguments)) {
        pointer value = pair_car(arguments);
        if (!text_argument(value)) {
            free(argv);
            return usage_error(interpreter, "command arguments must be strings without NUL bytes");
        }
        argv[i] = string_value(value);
    }

    int status = execute_command(argv);
    free(argv);
    return mk_integer(interpreter, status);
}

static pointer run_command(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, NULL, NULL);
}

static pointer run_bash(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, "quartz-bash", NULL);
}

static pointer check_bash(scheme *interpreter, pointer arguments)
{
    if (list_length(interpreter, arguments) != 1 || !text_argument(pair_car(arguments)))
        return usage_error(interpreter, "expected (bash-check \"script.sh\")");
    char *argv[] = {"quartz-bash", "-n", "--", string_value(pair_car(arguments)), NULL};
    return mk_integer(interpreter, execute_command(argv));
}

static pointer list_directory(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, "ls", NULL);
}

static pointer gem_command(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, "gem", NULL);
}

static pointer install_gem(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, "gem", "install");
}

static pointer remove_gem(scheme *interpreter, pointer arguments)
{
    return run_command_with_prefix(interpreter, arguments, "gem", "remove");
}

static pointer change_directory(scheme *interpreter, pointer arguments)
{
    if (list_length(interpreter, arguments) != 1 || !text_argument(pair_car(arguments)))
        return usage_error(interpreter, "expected (cd \"directory\")");
    const char *path = string_value(pair_car(arguments));
    if (chdir(path) == 0)
        return mk_integer(interpreter, 0);
    perror(path);
    return mk_integer(interpreter, 1);
}

static scheme_registerable commands[] = {
    {run_command, "run"}, {change_directory, "cd"}, {gem_command, "gem"},
    {install_gem, "install"}, {remove_gem, "remove"}, {run_bash, "bash"},
    {list_directory, "list-directory"}, {check_bash, "bash-check"}
};

/* Command-line spellings for operations that need a quartz binding. */
static const scheme_registerable command_aliases[] = {
    {list_directory, "ls"}, {change_directory, "cd"}, {run_bash, "bash"}
};

/* Only the interactive top level accepts command syntax. The Scheme reader
 * continues to own complete forms, including multiline input. */
int quartz_read_interactive_command(scheme *interpreter, FILE *input)
{
    int first;
    do {
        first = fgetc(input);
    } while (first != EOF && isspace((unsigned char)first));
    if (first == EOF)
        return 0;
    if (first == ';') {
        while (first != '\n' && first != EOF)
            first = fgetc(input);
        return 1;
    }
    ungetc(first, input);
    if (strchr("('\"#,`", first))
        return 0;

    char *line = NULL;
    size_t capacity = 0;
    ssize_t length = getline(&line, &capacity, input);
    if (length > 0 && line[length - 1] == '\n')
        line[--length] = '\0';
    wordexp_t words = {0};
    int error = length >= 0 && (size_t)length == strlen(line)
        ? wordexp(line, &words, WRDE_NOCMD) : WRDE_SYNTAX;
    free(line);
    if (error) {
        if (error == WRDE_NOSPACE)
            wordfree(&words);
        fputs("quartz: invalid command syntax; use (bash \"-c\" \"...\") for Bash syntax\n", stderr);
        return 1;
    }
    if (words.we_wordc == 0) {
        wordfree(&words);
        return 1;
    }

    foreign_func operation = run_command;
    size_t argument_start = 0;
    for (size_t i = 0; i < sizeof command_aliases / sizeof command_aliases[0]; ++i) {
        if (strcmp(words.we_wordv[0], command_aliases[i].name) == 0) {
            operation = command_aliases[i].f;
            argument_start = 1;
            break;
        }
    }
    pointer arguments = interpreter->NIL;
    for (size_t i = words.we_wordc; i > argument_start; --i) {
        /* Keep the partial argument list rooted while allocating strings. */
        interpreter->args = arguments;
        arguments = cons(interpreter, mk_string(interpreter, words.we_wordv[i - 1]), arguments);
    }
    interpreter->args = arguments;
    pointer result = operation(interpreter, arguments);
    interpreter->args = interpreter->NIL;
    wordfree(&words);
    if (ivalue(result) != 0)
        fprintf(stderr, "quartz: command exited with status %ld\n", ivalue(result));
    return 1;
}

int main(int argc, char **argv)
{
    FILE *input = stdin;
    const char *expression = NULL;
    if (argc == 3 && strcmp(argv[1], "-c") == 0) {
        expression = argv[2];
    } else if (argc == 2 && strcmp(argv[1], "-") != 0 && argv[1][0] != '-') {
        input = fopen(argv[1], "r");
        if (!input) {
            perror(argv[1]);
            return 1;
        }
    } else if (argc > 1 && (argc != 2 || strcmp(argv[1], "-") != 0)) {
        fputs("usage: quartz [-c FORM | FILE | -]\n", stderr);
        return argc == 2 && strcmp(argv[1], "--help") == 0 ? 0 : 2;
    }

    scheme *interpreter = calloc(1, sizeof(*interpreter));
    if (!interpreter || !scheme_init(interpreter)) {
        free(interpreter);
        if (input != stdin)
            fclose(input);
        return 1;
    }
    scheme_set_input_port_file(interpreter, input);
    scheme_set_output_port_file(interpreter, stdout);
    scheme_register_foreign_func_list(interpreter, commands,
                                     sizeof commands / sizeof commands[0]);

    if (expression) {
        scheme_load_string(interpreter, expression);
    } else {
        if (input == stdin && isatty(STDIN_FILENO)) {
            puts("quartz shell. Try (list-directory) or ls -l.");
            signal(SIGINT, SIG_IGN);
        }
        scheme_load_named_file(interpreter, input, input == stdin ? NULL : argv[1]);
    }
    int result = interpreter->retcode;
    scheme_deinit(interpreter);
    free(interpreter);
    if (input != stdin)
        fclose(input);
    return result;
}
