/*
 * SimpleSmartLoader -- lazy, page-by-page ELF32 loader (CSE 231, Assignment 4)
 *
 * Unlike the Assignment-1 SimpleLoader, nothing is mapped up front.  The loader
 * only parses the ELF/program headers, installs a SIGSEGV handler and jumps
 * straight to e_entry.  Every first touch of a page of a PT_LOAD segment raises
 * SIGSEGV; the handler treats it as a "page fault":
 *     1. find the PT_LOAD segment(s) that cover the faulting page,
 *     2. mmap exactly ONE page (4 KB) at the page-aligned *original* virtual
 *        address (MAP_FIXED_NOREPLACE -- the program uses absolute addresses),
 *     3. copy the file-backed bytes of every segment overlapping that page
 *        (the rest of the page, e.g. .bss, stays zero from the anonymous map),
 *     4. return -- the CPU re-executes the faulting instruction.
 * Addresses outside every PT_LOAD segment are genuine invalid accesses and
 * terminate the run with an error.
 *
 * After the program returns, the loader reports: page faults, page
 * allocations and total internal fragmentation (KB).
 */
#include "loader.h"
#include <errno.h>
#include <stdint.h>
#include <signal.h>

#define PAGE_SIZE 4096u
#define PAGE_MASK (~(uintptr_t)(PAGE_SIZE - 1))

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

/* ---------------- global loader state ---------------- */
static int fd = -1;                    /* ELF file, kept open for lazy pread()  */
static off_t file_size = 0;
static Elf32_Ehdr ehdr;                /* copy of the ELF header                */
static Elf32_Phdr *load_segs = NULL;   /* only the PT_LOAD program headers      */
static int n_load = 0;

static void   **mapped_pages = NULL;   /* every page we mmap'ed (for cleanup)   */
static size_t   n_mapped = 0, cap_mapped = 0;

static struct sigaction old_sa;
static int handler_installed = 0;

/* statistics */
static unsigned long page_faults = 0;
static unsigned long page_allocs = 0;
static unsigned long frag_bytes  = 0;  /* internal fragmentation in bytes       */

static int loader_error_flag = 0;
int loader_get_status(void) { return loader_error_flag; }

/* ---------------- helpers ---------------- */

/* async-signal-safe-ish error exit used from inside the handler */
static void fatal_in_handler(const char *msg, uintptr_t addr) {
    char buf[160];
    int n = snprintf(buf, sizeof buf, "SimpleSmartLoader: %s (address 0x%lx)\n", msg, (unsigned long)addr);
    if (n > 0) { ssize_t r = write(STDERR_FILENO, buf, (size_t)n); (void)r; }
    _exit(139);
}

static int record_page(void *p) {
    if (n_mapped == cap_mapped) {
        size_t ncap = cap_mapped ? cap_mapped * 2 : 64;
        void **t = realloc(mapped_pages, ncap * sizeof(void *));
        if (!t) return -1;
        mapped_pages = t; cap_mapped = ncap;
    }
    mapped_pages[n_mapped++] = p;
    return 0;
}

/* Does [lo,hi) intersect segment s's in-memory range? */
static int seg_overlaps(const Elf32_Phdr *s, uintptr_t lo, uintptr_t hi) {
    uintptr_t b = s->p_vaddr, e = (uintptr_t)s->p_vaddr + s->p_memsz;
    return b < hi && e > lo;
}

/* ---------------- the "page fault" handler ---------------- */
static void segv_handler(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)ctx;
    uintptr_t addr = (uintptr_t)si->si_addr;
    uintptr_t page = addr & PAGE_MASK;
    page_faults++;

    /* Only an unmapped-page fault inside a PT_LOAD segment is a lazy-load fault */
    if (si->si_code != SEGV_MAPERR)
        fatal_in_handler("segmentation fault: invalid permissions", addr);

    int in_seg = 0;
    for (int i = 0; i < n_load; i++) {
        Elf32_Phdr *s = &load_segs[i];
        if (addr >= s->p_vaddr && addr < (uintptr_t)s->p_vaddr + s->p_memsz) { in_seg = 1; break; }
    }
    if (!in_seg)
        fatal_in_handler("segmentation fault: invalid memory access (not in any segment)", addr);

    /* Allocate exactly one page at the program's own virtual address */
    void *m = mmap((void *)page, PAGE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m == MAP_FAILED || (uintptr_t)m != page) {
        if (m != MAP_FAILED) munmap(m, PAGE_SIZE);   /* old kernel ignored NOREPLACE */
        fatal_in_handler("mmap of requested page failed (address range in use?)", page);
    }
    page_allocs++;
    if (record_page(m) < 0) fatal_in_handler("out of memory", page);

    /* Fill from every segment that overlaps this page; track covered bytes.
     * (A page can be shared by two segments, e.g. end of .text / start of .data) */
    static unsigned char covered[PAGE_SIZE];
    memset(covered, 0, sizeof covered);
    for (int i = 0; i < n_load; i++) {
        Elf32_Phdr *s = &load_segs[i];
        if (!seg_overlaps(s, page, page + PAGE_SIZE)) continue;

        uintptr_t mem_lo = s->p_vaddr > page ? s->p_vaddr : page;
        uintptr_t mem_end = (uintptr_t)s->p_vaddr + s->p_memsz;
        uintptr_t mem_hi = mem_end < page + PAGE_SIZE ? mem_end : page + PAGE_SIZE;
        memset(covered + (mem_lo - page), 1, mem_hi - mem_lo);

        /* file-backed part of the overlap */
        uintptr_t file_end = (uintptr_t)s->p_vaddr + s->p_filesz;
        uintptr_t f_hi = file_end < mem_hi ? file_end : mem_hi;
        if (f_hi > mem_lo) {
            size_t want = f_hi - mem_lo, done = 0;
            off_t off = (off_t)s->p_offset + (off_t)(mem_lo - s->p_vaddr);
            while (done < want) {
                ssize_t r = pread(fd, (char *)mem_lo + done, want - done, off + (off_t)done);
                if (r <= 0) fatal_in_handler("failed to read segment data from ELF file", mem_lo);
                done += (size_t)r;
            }
        }
    }
    size_t used = 0;
    for (size_t i = 0; i < PAGE_SIZE; i++) used += covered[i];
    frag_bytes += PAGE_SIZE - used;
}

/* ---------------- cleanup ---------------- */
void loader_cleanup() {
    if (handler_installed) { sigaction(SIGSEGV, &old_sa, NULL); handler_installed = 0; }
    for (size_t i = 0; i < n_mapped; i++) munmap(mapped_pages[i], PAGE_SIZE);
    free(mapped_pages); mapped_pages = NULL; n_mapped = cap_mapped = 0;
    free(load_segs); load_segs = NULL; n_load = 0;
    if (fd >= 0) { close(fd); fd = -1; }
}

#define FAIL(...) do { fprintf(stderr, __VA_ARGS__); loader_cleanup(); loader_error_flag = 1; return; } while (0)

/* ---------------- main entry ---------------- */
void load_and_run_elf(char **exe) {
    loader_error_flag = 0;
    page_faults = page_allocs = frag_bytes = 0;

    if (!exe || !exe[1]) FAIL("Usage: ./launch <ELF executable>\n");

    fd = open(exe[1], O_RDONLY);
    if (fd < 0) { perror("open"); loader_cleanup(); loader_error_flag = 1; return; }

    file_size = lseek(fd, 0, SEEK_END);
    if (file_size < 0) { perror("lseek"); loader_cleanup(); loader_error_flag = 1; return; }
    if ((size_t)file_size < sizeof(Elf32_Ehdr)) FAIL("File too small to be an ELF\n");

    /* Read and validate the ELF header (headers only -- no segment data yet) */
    if (pread(fd, &ehdr, sizeof ehdr, 0) != (ssize_t)sizeof ehdr) FAIL("Failed to read ELF header\n");
    if (memcmp(ehdr.e_ident, ELFMAG, SELFMAG) != 0) FAIL("Not an ELF file\n");
    if (ehdr.e_ident[EI_CLASS] != ELFCLASS32)       FAIL("Not a 32-bit ELF\n");
    if (ehdr.e_ident[EI_DATA] != ELFDATA2LSB)       FAIL("Not a little-endian ELF\n");
    if (ehdr.e_type != ET_EXEC)                     FAIL("Not an executable (ET_EXEC) ELF\n");
    if (ehdr.e_machine != EM_386)                   FAIL("Not an x86 (32-bit) ELF\n");
    if (ehdr.e_phnum == 0 || ehdr.e_phentsize < sizeof(Elf32_Phdr)) FAIL("Bad program header table\n");
    if ((uint64_t)ehdr.e_phoff + (uint64_t)ehdr.e_phnum * ehdr.e_phentsize > (uint64_t)file_size)
        FAIL("Program header table outside file\n");

    /* Collect PT_LOAD headers */
    load_segs = calloc(ehdr.e_phnum, sizeof(Elf32_Phdr));
    if (!load_segs) { perror("calloc"); loader_cleanup(); loader_error_flag = 1; return; }
    for (int i = 0; i < ehdr.e_phnum; i++) {
        Elf32_Phdr p;
        off_t off = (off_t)ehdr.e_phoff + (off_t)i * ehdr.e_phentsize;
        if (pread(fd, &p, sizeof p, off) != (ssize_t)sizeof p) FAIL("Failed to read program header\n");
        if (p.p_type != PT_LOAD || p.p_memsz == 0) continue;
        if (p.p_filesz > p.p_memsz) FAIL("Corrupt segment (filesz > memsz)\n");
        if ((uint64_t)p.p_offset + p.p_filesz > (uint64_t)file_size) FAIL("Segment data outside file\n");
        if ((uint64_t)p.p_vaddr + p.p_memsz > 0xFFFFFFFFull) FAIL("Segment wraps address space\n");
        load_segs[n_load++] = p;
    }
    if (n_load == 0) FAIL("No PT_LOAD segments\n");

    int entry_ok = 0;
    for (int i = 0; i < n_load; i++)
        if (ehdr.e_entry >= load_segs[i].p_vaddr &&
            ehdr.e_entry <  load_segs[i].p_vaddr + load_segs[i].p_memsz) entry_ok = 1;
    if (!entry_ok) FAIL("Entry point not inside any PT_LOAD segment\n");

    /* Install the page-fault handler */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = segv_handler;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGSEGV, &sa, &old_sa) < 0) { perror("sigaction"); loader_cleanup(); loader_error_flag = 1; return; }
    handler_installed = 1;

    /* Jump straight to the entry point: the very first fetch will fault. */
    int (*start)(void) = (int (*)(void))(uintptr_t)ehdr.e_entry;
    int result = start();

    printf("User _start return value = %d\n", result);
    printf("Total page faults        = %lu\n", page_faults);
    printf("Total page allocations   = %lu\n", page_allocs);
    printf("Internal fragmentation   = %.2f KB\n", frag_bytes / 1024.0);
}
