#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>

#define MAX_ARGS  64   // 63 words + NULL
#define MAX_LINE  999
#define MAX_JOBS  100

volatile sig_atomic_t got_sigint = 0;
static void my_handler(int signum) {
    (void)signum;
    got_sigint++;
    if (got_sigint == 1) {
        char msg[] = "\nPress Ctrl-C again to exit\n";
        ssize_t w = write(STDOUT_FILENO, msg, sizeof(msg) - 1);
        (void)w;
    }
}

// a submitted job
typedef struct Job {
    char name[MAX_LINE + 1];
    pid_t pid;
    volatile sig_atomic_t done;
} Job;
Job jobs[MAX_JOBS];
volatile sig_atomic_t njobs = 0;

int tslice;
pid_t sched_pid;
int to_sched;     // pipe to the scheduler
int from_sched;   // pipe from the scheduler

// job ended: reap it and tell the scheduler
static void child_handler(int signum) {
    (void)signum;
    for (int i = 0; i < njobs; i++) {
        if (!jobs[i].done && waitpid(jobs[i].pid, NULL, WNOHANG) > 0) {
            jobs[i].done = 1;
            int msg = -jobs[i].pid;
            ssize_t w = write(to_sched, &msg, sizeof(msg));
            (void)w;
        }
    }
}

// strip spaces/tabs at both ends
char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    int len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
    s[len] = '\0';
    return s;
}

// run one command and wait for it
void launch(char *line) {
    char *args[MAX_ARGS];
    int argc = 0;
    char *t = strtok(line, " \t");
    while (t != NULL && argc < MAX_ARGS - 1) {
        args[argc++] = t;
        t = strtok(NULL, " \t");
    }
    args[argc] = NULL;

    pid_t pid = fork();
    if (pid < 0) {
        perror("Fork failed");
        return;
    }
    if (pid == 0) {
        execvp(args[0], args);
        perror(args[0]);
        _exit(1);                        // _exit: no stdio flush
    }
    while (waitpid(pid, NULL, 0) == -1 && errno == EINTR) ;
}

// submit ./a.out: job stops itself and waits for the scheduler
void submit(char *line) {
    if (strchr(line, '|') != NULL) {
        fprintf(stderr, "Error: submit cannot be used with pipes\n");
        return;
    }
    strtok(line, " \t");                 // skip "submit"
    char *path = strtok(NULL, " \t");
    if (path == NULL) {
        fprintf(stderr, "Usage: submit ./a.out\n");
        return;
    }
    if (strtok(NULL, " \t") != NULL) {
        fprintf(stderr, "Error: the program cannot have command line parameters\n");
        return;
    }
    if (njobs == MAX_JOBS) {
        fprintf(stderr, "Error: too many jobs (max %d)\n", MAX_JOBS);
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("Fork failed");
        return;
    }
    if (pid == 0) {
        setpgid(0, 0);                   // own group: Ctrl-C won't reach it
        close(to_sched);
        close(from_sched);
        char *args[] = { path, NULL };
        execv(path, args);
        perror(path);
        _exit(1);
    }

    // wait until it has stopped itself
    int status;
    while (waitpid(pid, &status, WUNTRACED) == -1 && errno == EINTR) ;
    if (!WIFSTOPPED(status)) {
        fprintf(stderr, "Error: %s did not wait for the scheduler\n", path);
        return;
    }

    Job *j = &jobs[njobs];
    strcpy(j->name, path);
    j->pid = pid;
    j->done = 0;
    njobs++;

    int msg = pid;                       // tell the scheduler
    write(to_sched, &msg, sizeof(msg));
}

// on exit: wait for all jobs, then print their details
void stop_scheduler() {
    int msg = 0;
    write(to_sched, &msg, sizeof(msg));
    if (njobs > 0) printf("\nWaiting for the submitted jobs to finish...\n");
    fflush(stdout);
    while (waitpid(sched_pid, NULL, 0) == -1 && errno == EINTR) ;

    printf("\n--- Job details (TSLICE = %d ms) ---\n", tslice);
    int rec[3];                          // pid, completion, wait
    while (read(from_sched, rec, sizeof(rec)) == sizeof(rec)) {
        char *name = "?";
        for (int i = 0; i < njobs; i++)
            if (jobs[i].pid == rec[0]) name = jobs[i].name;
        printf("%s | pid: %d | completion: %d x TSLICE (%d ms) | wait: %d x TSLICE (%d ms)\n",
               name, rec[0], rec[1], rec[1] * tslice, rec[2], rec[2] * tslice);
    }
    close(from_sched);
}

int main(int argc, char **argv) {
    if (argc != 3 || atoi(argv[1]) <= 0 || atoi(argv[2]) <= 0) {
        fprintf(stderr, "Usage: %s NCPU TSLICE(ms)   (both must be positive integers)\n", argv[0]);
        return 1;
    }
    int ncpu = atoi(argv[1]);
    tslice = atoi(argv[2]);

    // Ctrl-C handler
    struct sigaction sig;
    memset(&sig, 0, sizeof(sig));
    sig.sa_handler = my_handler;
    sigaction(SIGINT, &sig, NULL);

    // SIGCHLD only when a job ends, not stops
    struct sigaction chld;
    memset(&chld, 0, sizeof(chld));
    chld.sa_handler = child_handler;
    chld.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &chld, NULL);

    // start the one scheduler daemon
    int in[2], out[2];
    if (pipe(in) == -1 || pipe(out) == -1) {
        perror("Pipe failed");
        return 1;
    }
    sched_pid = fork();
    if (sched_pid < 0) {
        perror("Fork failed");
        return 1;
    }
    if (sched_pid == 0) {
        close(in[1]);
        close(out[0]);
        char a1[16], a2[16], a3[16], a4[16];
        snprintf(a1, sizeof(a1), "%d", ncpu);
        snprintf(a2, sizeof(a2), "%d", tslice);
        snprintf(a3, sizeof(a3), "%d", in[0]);
        snprintf(a4, sizeof(a4), "%d", out[1]);
        execl("./simple-scheduler", "simple-scheduler", a1, a2, a3, a4, (char *)NULL);
        perror("./simple-scheduler");
        _exit(1);
    }
    close(in[0]);
    close(out[1]);
    to_sched = in[1];
    from_sched = out[0];

    // MAX_LINE + '\n' + '\0'
    char str[MAX_LINE + 2];

    do {
        printf("\nSimpleShell$ ");
        fflush(stdout);

        errno = 0;
        if (fgets(str, sizeof(str), stdin) == NULL) {
            if (errno == EINTR) {          // Ctrl-C
                clearerr(stdin);
                if (got_sigint >= 2) break;
                continue;                  // first Ctrl-C: prompt again
            }
            break;                         // Ctrl-D
        }

        // new input cancels an earlier Ctrl-C
        got_sigint = 0;

        str[strcspn(str, "\n")] = '\0';
        char *line = trim(str);

        if (strlen(line) == 0) continue;
        if (strcmp(line, "exit") == 0) break;

        if (strncmp(line, "submit", 6) == 0 &&
            (line[6] == '\0' || line[6] == ' ' || line[6] == '\t'))
            submit(line);
        else
            launch(line);

        if (got_sigint >= 2) break;        // Ctrl-C twice during a command
        got_sigint = 0;

    } while (1);

    stop_scheduler();
    return 0;
}
