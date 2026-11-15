#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>

#define MAX_HIST  100
#define MAX_PARTS 32   // max commands in one pipeline
#define MAX_ARGS  64

// One record per command typed at the prompt
struct Record {
    char cmd[1000];
    pid_t pid;        // last process of the command
    time_t start;     // when it started
    double duration;  // seconds
};

struct Record hist[MAX_HIST];
int hist_count = 0;

volatile sig_atomic_t got_sigint = 0;

// Handler only sets a flag (printf is not safe inside handlers, see L08)
static void my_handler(int signum) {
    got_sigint += 1;
}

void print_details() {
    printf("\n--- Command details ---\n");
    for (int i = 0; i < hist_count; i++) {
        char tbuf[64];
        strftime(tbuf, sizeof(tbuf), "%H:%M:%S", localtime(&hist[i].start));
        printf("%d. %s | pid: %d | start: %s | duration: %.3f s\n",
               i + 1, hist[i].cmd, hist[i].pid, tbuf, hist[i].duration);
    }
}

// Runs "a | b | c" (a single command is just n = 1). Returns pid of last child.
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

            // Split this command on spaces
            char *args[MAX_ARGS];
            int argc = 0;
            char *t = strtok(cmds[i], " ");
            while (t != NULL && argc < MAX_ARGS - 1) {
                args[argc++] = t;
                t = strtok(NULL, " ");
            }
            args[argc] = NULL;
            if (argc == 0) exit(1);

            execvp(args[0], args);
            perror("Exec failed");       // only reached if exec fails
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
    for (int i = 0; i < started; i++) waitpid(pids[i], NULL, 0);

    return started > 0 ? pids[started - 1] : getpid();
}

int main() {
    // Register Ctrl-C handler (same style as L08). No SA_RESTART, so a Ctrl-C
    // at the prompt makes fgets return NULL and we leave the loop.
    struct sigaction sig;
    memset(&sig, 0, sizeof(sig));
    sig.sa_handler = my_handler;
    sigaction(SIGINT, &sig, NULL);

    char str[1000];

    do {
        printf("simple-shell> ");
        fflush(stdout);

        if (fgets(str, sizeof(str), stdin) == NULL) break;   // Ctrl-C / Ctrl-D
        str[strcspn(str, "\n")] = '\0';

        if (strlen(str) == 0) continue;
        if (strcmp(str, "exit") == 0) break;

        // Save to history BEFORE parsing (strtok modifies the string)
        struct Record *r = NULL;
        if (hist_count < MAX_HIST) {
            r = &hist[hist_count++];
            strcpy(r->cmd, str);
            r->pid = getpid();
        }

        struct timeval t1, t2;
        gettimeofday(&t1, NULL);

        if (strcmp(str, "history") == 0) {
            for (int i = 0; i < hist_count; i++)
                printf("%d  %s\n", i + 1, hist[i].cmd);
        } else {
            pid_t last = launch(str);
            if (r) r->pid = last;
        }

        gettimeofday(&t2, NULL);
        if (r) {
            r->start = t1.tv_sec;
            r->duration = (t2.tv_sec - t1.tv_sec) + (t2.tv_usec - t1.tv_usec) / 1e6;
        }

        if (got_sigint==2) break;           // Ctrl-C during a running command

    } while (1);

    print_details();
    return 0;
}