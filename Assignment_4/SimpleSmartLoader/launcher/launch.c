#include "../loader/loader.h"
#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "Usage: %s <ELF executable>\n", argv[0]); return 1; }

    // Check that the file exists and is readable
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) { perror("open"); return 1; }
    close(fd);

    load_and_run_elf(argv);
    loader_cleanup();
    return 0;
}