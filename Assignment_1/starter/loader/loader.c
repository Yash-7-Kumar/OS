#include "loader.h"
#include <errno.h>
#include <stdint.h>

// Global state for loader_cleanup() to release resources
Elf32_Ehdr *ehdr = NULL;
Elf32_Phdr *phdr = NULL;
int fd = -1;

void *elf_mem = NULL;
size_t elf_size = 0;
void *seg_mem = NULL;
size_t seg_size = 0;

// Return value tracker
static int loader_error_flag = 0;
int loader_get_status(void) { return loader_error_flag; }

// Cleanup all allocated resources
void loader_cleanup() {
    if (seg_mem) { munmap(seg_mem, seg_size); seg_mem = NULL; seg_size = 0; }
    if (elf_mem) { free(elf_mem); elf_mem = NULL; elf_size = 0; }
    if (fd >= 0) { close(fd); fd = -1; }
    ehdr = NULL;
    phdr = NULL;
}

// Load and run the ELF executable
void load_and_run_elf(char **exe) {

    // Reset status at the start of every call
    loader_error_flag = 0;

    if (!exe || !exe[1]) {
        fprintf(stderr, "Usage: ./launch <ELF executable>\n");
        loader_error_flag = 1;
        return;
    }

    // 1. Open the ELF file
    fd = open(exe[1], O_RDONLY);
    if (fd < 0) { perror("open"); loader_error_flag = 1; return; }

    // 2. Get file size
    off_t file_size = lseek(fd, 0, SEEK_END);
    if (file_size < 0) { perror("lseek"); loader_cleanup(); loader_error_flag = 1; return; }
    if (lseek(fd, 0, SEEK_SET) < 0) { perror("lseek"); loader_cleanup(); loader_error_flag = 1; return; }
    if (file_size == 0) { fprintf(stderr, "Empty ELF file\n"); loader_cleanup(); loader_error_flag = 1; return; }

    elf_size = (size_t)file_size;

    // 3. Read the entire ELF file into heap memory
    elf_mem = malloc(elf_size);
    if (!elf_mem) { perror("malloc"); loader_cleanup(); loader_error_flag = 1; return; }

    size_t total = 0;
    while (total < elf_size) {
        ssize_t n = read(fd, (char *)elf_mem + total, elf_size - total);
        if (n <= 0) { perror("read"); loader_cleanup(); loader_error_flag = 1; return; }
        total += n;
    }

    // 4. Validate ELF header
    if (elf_size < sizeof(Elf32_Ehdr)) { fprintf(stderr, "File too small\n"); loader_cleanup(); loader_error_flag = 1; return; }
    ehdr = (Elf32_Ehdr *)elf_mem;
    if (ehdr->e_type != ET_EXEC) { fprintf(stderr, "Not an executable\n"); loader_cleanup(); loader_error_flag = 1; return; }

    // 5. Locate the Program Header Table
    phdr = (Elf32_Phdr *)((char *)elf_mem + ehdr->e_phoff);

    // 6. Find the PT_LOAD segment that contains the entry point
    Elf32_Phdr *seg = NULL;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        Elf32_Phdr *p = (Elf32_Phdr *)((char *)elf_mem + ehdr->e_phoff + (size_t)i * ehdr->e_phentsize);
        if (p->p_type != PT_LOAD) continue;
        if (ehdr->e_entry >= p->p_vaddr && ehdr->e_entry < p->p_vaddr + p->p_memsz) {
            seg = p;
            break;
        }
    }
    if (!seg) { fprintf(stderr, "No PT_LOAD segment for entry point\n"); loader_cleanup(); loader_error_flag = 1;return; }

    // 7. Allocate memory for the segment using mmap and copy contents
    seg_size = seg->p_memsz;
    seg_mem = mmap(NULL, seg_size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (seg_mem == MAP_FAILED) { seg_mem = NULL; perror("mmap"); loader_cleanup(); loader_error_flag = 1; return; }

    // 8. Copy segment contents into mapped memory
    memcpy(seg_mem, (char *)elf_mem + seg->p_offset, seg->p_filesz);

    // 9. Jump to the entry point and execute _start
    void *entry = (char *)seg_mem + (ehdr->e_entry - seg->p_vaddr);
    int result = ((int (*)(void))entry)();

    // 10. Print return value
    printf("User _start return value = %d\n", result);
}