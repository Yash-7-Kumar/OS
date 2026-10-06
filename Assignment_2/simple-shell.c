#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <errno.h>

#define MAX_HIST  100
#define MAX_PARTS 32   // max commands in one pipeline
#define MAX_ARGS  64   // args array size (63 words + NULL)
#define MAX_LINE  999  // max characters in one command

// One record per command typed at the prompt
typedef struct Record {
    char cmd[MAX_LINE + 1];
    pid_t pid;        // last process of the command
    time_t start;     // when it started
    double duration;  // seconds
} Record;
Record hist[MAX_HIST];
int hist_count = 0;

volatile sig_atomic_t got_sigint = 0;
static void my_handler(int signum) {
    (void)signum;
    got_sigint++;
    if (got_sigint == 1) {
        char msg[] = "\nPress Ctrl-C again to exit\n";
        ssize_t w = write(STDOUT_FILENO, msg, sizeof(msg) - 1); //write
        (void)w;   // nothing useful to do if this write fails
    }
}

// Removes leading and trailing spaces/tabs. Returns pointer into the same buffer.
char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    int len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
    s[len] = '\0';
    return s;
}

// Checks the pipeline before running it. Returns 1 if OK, 0 (with a message) if not.
int check_syntax(const char *line) {
    int stages = 1;
    int has_cmd = 0;   // does the current stage have any non-space character?
    int in_word = 0;   // are we inside a word right now?
    int nargs = 0;     // words in the current stage
    for (const char *c = line; *c != '\0'; c++) {
        if (*c == '|') {
            if (!has_cmd) {
                fprintf(stderr, "Syntax error: empty command next to '|'\n");
                return 0;
            }
            stages++;
            has_cmd = 0;
            in_word = 0;
            nargs = 0;
        } else if (*c == ' ' || *c == '\t') {
            in_word = 0;
        } else {
            has_cmd = 1;
            if (!in_word) {            // start of a new word
                in_word = 1;
                nargs++;
                if (nargs > MAX_ARGS - 1) {
                    fprintf(stderr, "Error: too many arguments (max %d per command)\n", MAX_ARGS - 1);
                    return 0;
                }
            }
        }
    }
    if (!has_cmd) {
        fprintf(stderr, "Syntax error: empty command next to '|'\n");
        return 0;
    }
    if (stages > MAX_PARTS) {
        fprintf(stderr, "Error: too many pipe stages (max %d)\n", MAX_PARTS);
        return 0;
    }
    return 1;
}

void print_details() {
    printf("\n--- Command details ---\n");
    for (int i = 0; i < hist_count; i++) {
        char tbuf[64] = "??:??:??";
        struct tm *tm_info = localtime(&hist[i].start);
        if (tm_info != NULL)
            strftime(tbuf, sizeof(tbuf), "%H:%M:%S", tm_info);
        printf("%d. %s | pid: %d | start: %s | duration: %.3f s\n",
               i + 1, hist[i].cmd, hist[i].pid, tbuf, hist[i].duration);
    }
}

// Runs "a | b | c" (a single command is just n = 1). Returns pid of last child.
// The line is already checked by check_syntax, so every stage is non-empty.
pid_t launch(char *line) {
    // 1. Split on '|'
    char *cmds[MAX_PARTS];
    int n = 0;
    char *p = strtok(line, "|");
    while (p != NULL && n < MAX_PARTS) {
        cmds[n++] = p;
        p = strtok(NULL, "|");
    }

    pid_t pids[MAX_PARTS];
    int started = 0;
    int prev = -1;                       // read end of previous pipe

    // 2. One child per command
    for (int i = 0; i < n; i++) {
        int fd[2];
        if (i < n - 1 && pipe(fd) == -1) {
            perror("Pipe failed");
            break;
        }

        pid_t pid = fork();
        if (pid < 0) {
            perror("Fork failed");
            if (i < n - 1) { close(fd[0]); close(fd[1]); }
            break;
        }

        if (pid == 0) {
            // Child: wire up stdin/stdout, then exec
            if (prev != -1) {            // read from previous command
                dup2(prev, STDIN_FILENO);
                close(prev);
            }
            if (i < n - 1) {             // write to next command
                close(fd[0]);
                dup2(fd[1], STDOUT_FILENO);
                close(fd[1]);
            }

            // Split this command on spaces and tabs
            char *args[MAX_ARGS];
            int argc = 0;
            char *t = strtok(cmds[i], " \t");
            while (t != NULL && argc < MAX_ARGS - 1) {
                args[argc++] = t;
                t = strtok(NULL, " \t");
            }
            args[argc] = NULL;
            if (argc == 0) exit(1);

            execvp(args[0], args);
            perror(args[0]);             // only reached if exec fails; names the command
            exit(1);
        }

        // Parent: close ends it doesn't need
        pids[started++] = pid;
        if (prev != -1) close(prev);
        if (i < n - 1) {
            close(fd[1]);
            prev = fd[0];
        } else {
            prev = -1;
        }
    }
    if (prev != -1) close(prev);         // only if we broke out on an error

    // 3. Wait for every child
    for (int i = 0; i < started; i++) {
        while (waitpid(pids[i], NULL, 0) == -1 && errno == EINTR) ;
    }

    return started > 0 ? pids[started - 1] : getpid();
}

int main() {
    // Signal handler for Ctrl-C
    struct sigaction sig;
    memset(&sig, 0, sizeof(sig));
    sig.sa_handler = my_handler;
    sigaction(SIGINT, &sig, NULL);

    // Room for MAX_LINE characters + '\n' + '\0'
    char str[MAX_LINE + 2];

    do {
        printf("\nuser@simple-Shell:~$ ");
        fflush(stdout);

        errno = 0;
        if (fgets(str, sizeof(str), stdin) == NULL) {
            if (errno == EINTR) {          // interrupted by Ctrl-C, not end of input
                clearerr(stdin);
                if (got_sigint >= 2) break;
                continue;                  // first Ctrl-C: just show the prompt again
            }
            break;                         // Ctrl-D
        }

        // Any new input cancels a single earlier Ctrl-C
        got_sigint = 0;

        // Line too long: buffer is full and there is no newline at the end.
        // Throw away the rest of the line so it doesn't run as a second command.
        if (strlen(str) == sizeof(str) - 1 && str[sizeof(str) - 2] != '\n') {
            int c;
            while (1) {
                errno = 0;
                c = getchar();
                if (c == '\n') break;
                if (c == EOF) {
                    if (errno == EINTR) {  // interrupted by Ctrl-C, keep draining
                        clearerr(stdin);
                        continue;
                    }
                    break;                 // real end of input
                }
            }
            fprintf(stderr, "Error: command too long (max %d characters)\n", MAX_LINE);
            continue;
        }

        str[strcspn(str, "\n")] = '\0';
        char *line = trim(str);            // strip leading/trailing spaces and tabs

        if (strlen(line) == 0) continue;   // empty or only spaces/tabs
        if (strcmp(line, "exit") == 0) break;

        // Reject bad pipelines before they reach history or fork
        if (!check_syntax(line)) continue;

        // Save to history BEFORE parsing (strtok modifies the string)
        Record *r = NULL;
        if (hist_count < MAX_HIST) {
            r = &hist[hist_count++];
            strcpy(r->cmd, line);
            r->pid = getpid();
        } else {
            fprintf(stderr, "Warning: history is full (%d), this command will not be recorded\n", MAX_HIST);
        }

        struct timeval t1, t2;
        int t1_ok = (gettimeofday(&t1, NULL) == 0);
        if (!t1_ok) perror("gettimeofday failed");

        if (strcmp(line, "history") == 0) {
            for (int i = 0; i < hist_count; i++)
                printf("%d  %s\n", i + 1, hist[i].cmd);
        } else {
            pid_t last = launch(line);
            if (r) r->pid = last;
        }

        int t2_ok = (gettimeofday(&t2, NULL) == 0);
        if (!t2_ok) perror("gettimeofday failed");

        if (r) {
            if (t1_ok && t2_ok) {
                r->start = t1.tv_sec;
                r->duration = (t2.tv_sec - t1.tv_sec) + (t2.tv_usec - t1.tv_usec) / 1e6;
            } else {
                r->start = time(NULL);     // fallback if the clock call failed
                r->duration = 0;
            }
        }

        if (got_sigint >= 2) break;        // Ctrl-C twice during a running command
        got_sigint = 0;                    // one Ctrl-C only killed the command, so reset

    } while (1);

    print_details();
    return 0;
}