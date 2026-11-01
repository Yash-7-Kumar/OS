#include "../loader/loader.h"
#include <stdio.h>

// reports last load_and_run_elf() status
extern int loader_get_status(void);

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "Usage: %s <ELF executable>\n", argv[0]); return 1; }

    load_and_run_elf(argv);

    int status = loader_get_status();

    loader_cleanup();

    return status;
}