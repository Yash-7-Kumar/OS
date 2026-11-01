#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>

// messages from the shell: pid = new job, -pid = job ended, 0 = shutdown

#define MAX_JOBS 100

enum { READY, RUNNING, DONE };

typedef struct Job {
    pid_t pid;
    int state;
    int admit;    // tick it joined
    int finish;   // tick it ended
    int wait;     // slices in the ready queue
} Job;
Job jobs[MAX_JOBS];
int njobs = 0;

int queue[MAX_JOBS];   // circular ready queue of job indices
int front = 0, count = 0;

int running[MAX_JOBS]; // jobs in this slice
int nrun = 0;

int ncpu, tslice, in_fd, out_fd;
int tick = 0;          // slices so far
int shutdown_req = 0;

void enqueue(int i) {  // add to the rear
    queue[(front + count) % MAX_JOBS] = i;
    count++;
}

int dequeue() {        // take from the front
    int i = queue[front];
    front = (front + 1) % MAX_JOBS;
    count--;
    return i;
}

void handle(int msg) {
    if (msg == 0) {                      // shutdown
        shutdown_req = 1;
    } else if (msg > 0) {                // new job
        Job *j = &jobs[njobs];
        j->pid = msg;
        j->state = READY;
        j->admit = tick;
        j->wait = 0;
        enqueue(njobs++);
    } else {                             // job ended
        for (int i = 0; i < njobs; i++) {
            if (jobs[i].pid == -msg && jobs[i].state != DONE) {
                jobs[i].state = DONE;
                jobs[i].finish = tick;
            }
        }
    }
}

// read all waiting messages, without blocking
void read_messages() {
    int msg;
    ssize_t r;
    while ((r = read(in_fd, &msg, sizeof(msg))) == sizeof(msg))
        handle(msg);
    if (r == 0) shutdown_req = 1;        // shell gone
}

void sleep_ms(int ms) {
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

int main(int argc, char **argv) {
    ncpu = atoi(argv[1]);
    tslice = atoi(argv[2]);
    in_fd = atoi(argv[3]);
    out_fd = atoi(argv[4]);

    signal(SIGINT, SIG_IGN);             // Ctrl-C is for the shell
    fcntl(in_fd, F_SETFL, O_NONBLOCK);

    // lecture 11 scheduler() loop, round robin
    while (1) {
        read_messages();

        if (count == 0) {                // nothing to run
            if (shutdown_req) break;
            struct pollfd p = { in_fd, POLLIN, 0 };
            poll(&p, 1, -1);             // wait for a message
            continue;
        }

        // start NCPU jobs from the front
        nrun = 0;
        while (nrun < ncpu && count > 0) {
            int i = dequeue();
            if (jobs[i].state != READY) continue;
            jobs[i].state = RUNNING;
            kill(jobs[i].pid, SIGCONT);  // "swtch" to the job
            running[nrun++] = i;
        }
        if (nrun == 0) continue;

        sleep_ms(tslice);                // the time slice
        tick++;
        for (int k = 0; k < count; k++) {  // queued jobs waited this slice
            Job *j = &jobs[queue[(front + k) % MAX_JOBS]];
            if (j->state == READY) j->wait++;
        }
        read_messages();                 // ended or arrived during the slice

        // slice over: stop them and requeue at the rear
        for (int k = 0; k < nrun; k++) {
            int i = running[k];
            if (jobs[i].state != RUNNING) continue;     // ended during the slice
            kill(jobs[i].pid, SIGSTOP);
            jobs[i].state = READY;
            enqueue(i);
        }
    }

    // send pid, completion, wait to the shell
    for (int i = 0; i < njobs; i++) {
        int completion = jobs[i].finish - jobs[i].admit;
        if (completion < 1) completion = 1;
        int rec[3] = { jobs[i].pid, completion, jobs[i].wait };
        write(out_fd, rec, sizeof(rec));
    }
    close(out_fd);
    return 0;
}
