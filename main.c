#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>

#define MAX_LINE 101
#define MAX_TOKENS 64
#define MAX_COMMANDS 16

typedef struct {
    char *argv[MAX_TOKENS];
    int argc;
    char *input_file;
    char *output_file;
} Command;

static int is_valid_word(const char *tok) {
    return strcmp(tok, "<") != 0 && strcmp(tok, ">") != 0 && strcmp(tok, "|") != 0;
}

/* Returns -1 on error, 0 on success */
static int parse_commands(char *tokens[], int ntok, Command cmds[], int *ncmds) {
    *ncmds = 0;
    int i = 0;

    while (i <= ntok) {
        if (*ncmds >= MAX_COMMANDS) return -1;
        Command *cmd = &cmds[*ncmds];
        cmd->argc = 0;
        cmd->input_file = NULL;
        cmd->output_file = NULL;
        cmd->argv[0] = NULL;

        while (i < ntok && strcmp(tokens[i], "|") != 0) {
            char *tok = tokens[i];
            if (strcmp(tok, "<") == 0) {
                i++;
                if (i >= ntok || !is_valid_word(tokens[i])) return -1;
                cmd->input_file = tokens[i];
            } else if (strcmp(tok, ">") == 0) {
                i++;
                if (i >= ntok || !is_valid_word(tokens[i])) return -1;
                cmd->output_file = tokens[i];
            } else {
                cmd->argv[cmd->argc++] = tok;
            }
            i++;
        }

        cmd->argv[cmd->argc] = NULL;

        if (cmd->argc == 0) return -1;

        (*ncmds)++;

        if (i < ntok && strcmp(tokens[i], "|") == 0) {
            i++; /* skip | */
            if (i >= ntok) return -1; /* dangling | */
        } else {
            break;
        }
    }

    if (*ncmds == 0) return -1;
    return 0;
}

void parse_and_run_command(const char *command) {
    /* Tokenize */
    char buf[MAX_LINE];
    strncpy(buf, command, MAX_LINE - 1);
    buf[MAX_LINE - 1] = '\0';

    char *tokens[MAX_TOKENS];
    int ntok = 0;

    char *tok = strtok(buf, " \t\n\r\f\v");
    while (tok != NULL && ntok < MAX_TOKENS - 1) {
        tokens[ntok++] = tok;
        tok = strtok(NULL, " \t\n\r\f\v");
    }

    /* Empty command */
    if (ntok == 0) {
        fprintf(stderr, "Invalid command\n");
        return;
    }

    /* Check for exit builtin */
    for (int i = 0; i < ntok; i++) {
        if (strcmp(tokens[i], "exit") == 0 && i == 0) {
            /* only if it's a plain "exit" with no operators */
            int plain = 1;
            for (int j = 0; j < ntok; j++) {
                if (!is_valid_word(tokens[j])) { plain = 0; break; }
            }
            if (plain && ntok == 1) exit(0);
        }
    }
    /* Also handle exit as only word token */
    if (ntok == 1 && strcmp(tokens[0], "exit") == 0) exit(0);

    /* Parse into commands */
    Command cmds[MAX_COMMANDS];
    int ncmds = 0;
    if (parse_commands(tokens, ntok, cmds, &ncmds) < 0) {
        fprintf(stderr, "Invalid command\n");
        return;
    }

    /* Check exit builtin after parsing */
    if (ncmds == 1 && cmds[0].argc == 1 && strcmp(cmds[0].argv[0], "exit") == 0) {
        exit(0);
    }

    /* Set up pipes */
    int pipes[MAX_COMMANDS - 1][2];
    for (int i = 0; i < ncmds - 1; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("pipe");
            return;
        }
    }

    pid_t pids[MAX_COMMANDS];

    for (int i = 0; i < ncmds; i++) {
        pids[i] = fork();
        if (pids[i] < 0) {
            perror("fork");
            /* close all pipes */
            for (int j = 0; j < ncmds - 1; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            return;
        }

        if (pids[i] == 0) {
            /* Child */

            /* Set up input */
            if (cmds[i].input_file != NULL) {
                int fd = open(cmds[i].input_file, O_RDONLY);
                if (fd < 0) { perror("open"); exit(1); }
                dup2(fd, STDIN_FILENO);
                close(fd);
            } else if (i > 0) {
                dup2(pipes[i-1][0], STDIN_FILENO);
            }

            /* Set up output */
            if (cmds[i].output_file != NULL) {
                int fd = open(cmds[i].output_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd < 0) { perror("open"); exit(1); }
                dup2(fd, STDOUT_FILENO);
                close(fd);
            } else if (i < ncmds - 1) {
                dup2(pipes[i][1], STDOUT_FILENO);
            }

            /* Close all pipe fds in child */
            for (int j = 0; j < ncmds - 1; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            execve(cmds[i].argv[0], cmds[i].argv, NULL);
            perror(cmds[i].argv[0]);
            exit(1);
        }
    }

    /* Parent: close all pipe fds */
    for (int i = 0; i < ncmds - 1; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    /* Wait for all children and print exit statuses */
    for (int i = 0; i < ncmds; i++) {
        int status;
        waitpid(pids[i], &status, 0);
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        printf("exit status: %d\n", code);
    }
}

int main(void) {
    char line[MAX_LINE];

    while (1) {
        printf("> ");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL)
            break;
        line[strcspn(line, "\n")] = '\0';
        parse_and_run_command(line);
    }

    return 0;
}