int dummy_main(int argc, char **argv);
int main(int argc, char **argv) {
    int raise(int sig);
    raise(19);   // 19 is SIGSTOP on Linux, wait for SimpleScheduler's SIGCONT
    int ret = dummy_main(argc, argv);
    return ret;
}
#define main dummy_main
