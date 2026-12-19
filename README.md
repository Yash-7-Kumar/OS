# Operating Systems Assignments

A collection of practical assignments exploring core Operating Systems concepts through C and C++. The repository includes implementations and experiments involving ELF loading, process creation, command execution, CPU scheduling, signal handling, and multithreaded programming.

## Repository Overview

| Assignment | Topic | What it contains |
|---|---|---|
| `Assignment_1` | Basic ELF loader | A simple ELF32 loader that reads an executable, maps the load segment containing its entry point, and invokes `_start`. Includes a small `fib` test executable. |
| `Assignment_2` | Unix command shell | Two C shell implementations. The enhanced `simple-shell.c` supports command execution, pipelines, command history, execution details, input validation, and Ctrl-C handling. |
| `Assignment_3` | Process scheduling | A shell and a separate round-robin scheduler process. Jobs can be submitted to the scheduler, which runs up to a configured number of jobs per time slice and reports completion and waiting times. |
| `Assignment_4` | Demand-paged ELF loader | `SimpleSmartLoader`, a lazy ELF32 loader that maps program pages on demand after page faults and reports page-fault, page-allocation, and internal-fragmentation statistics. |
| `Assignment_5` | Multithreading | A lightweight Pthreads-based `parallel_for` implementation for one-dimensional and two-dimensional iteration spaces, demonstrated with vector addition and matrix multiplication. |

## Repository Structure

```text
.
├── Assignment_1/
│   ├── homework-1.pdf
│   └── starter/
│       ├── loader/       # Basic ELF loader library
│       ├── launcher/     # Loader command-line launcher
│       └── test/         # Minimal ELF test program
├── Assignment_2/
│   ├── shell.c
│   ├── simple-shell.c
│   └── design_document_133.pdf
├── Assignment_3/
│   ├── simple-shell.c
│   ├── simple-scheduler.c
│   ├── fib.c
│   ├── dummy_main.h
│   ├── Makefile
│   └── design_document_133.pdf
├── Assignment_4/
│   ├── loader-v2.pdf
│   └── SimpleSmartLoader/
│       ├── loader/
│       ├── launcher/
│       ├── test/
│       └── design_document_133 .pdf
└── Assignment_5/
    ├── simple-multithreader.h
    ├── vector.cpp
    ├── matrix.cpp
    ├── Makefile
    ├── simple-multithreader.pdf
    └── design_document_133.pdf
```

Each assignment is built independently. There is no top-level Makefile.

## Prerequisites

The projects are intended for a Linux environment and use standard Linux/POSIX system interfaces.

- GCC and G++
- GNU Make
- Pthreads support
- 32-bit GCC and 32-bit development libraries for Assignments 1 and 4

On Debian/Ubuntu-based systems, the 32-bit toolchain can typically be installed with:

```bash
sudo apt update
sudo apt install build-essential gcc-multilib libc6-dev-i386
```

Assignments 1 and 4 compile with `-m32` and work with 32-bit x86 ELF executables. Their test programs are also built as 32-bit executables. The exact packages needed may vary by Linux distribution.

## Build and Run

Run the commands from the repository root unless a command explicitly changes directory.

### Assignment 1 - Basic ELF Loader

Build:

```bash
make -C Assignment_1/starter
```

Run the test executable:

```bash
cd Assignment_1/starter
./bin/launch ./test/fib
```

The loader reads the ELF file, locates the `PT_LOAD` segment containing the entry point, maps that segment into memory, and calls the executable's `_start` function.

### Assignment 2 - Simple Shell

`Assignment_2` does not include a Makefile. Compile the enhanced shell directly:

```bash
cd Assignment_2
gcc -Wall -Wextra -o simple-shell simple-shell.c
./simple-shell
```

Useful built-in commands:

```text
history    Display the commands recorded in the session
exit       Exit the shell
```

External commands can be connected with pipelines, for example:

```bash
ls -l | grep .c | wc -l
```

The shell records command history and displays process IDs, start times, and execution durations when it exits. `shell.c` is an additional, simpler implementation; `simple-shell.c` contains more extensive input and pipeline validation.

### Assignment 3 - Round-Robin Scheduler

Build the shell, scheduler, and test programs:

```bash
make -C Assignment_3
```

Start the shell with the number of CPUs (concurrent jobs) and the time slice in milliseconds:

```bash
cd Assignment_3
./simple-shell 2 100
```

Submit one of the included test programs from the shell prompt:

```text
submit ./fib_short
```

The scheduler admits submitted jobs to a ready queue and runs up to `NCPU` jobs during each time slice. When the shell exits, it shuts down the scheduler and displays each submitted job's completion and waiting time in time-slice units and milliseconds.

The `submit` command accepts an executable path without additional command-line arguments. The included `fib` and `fib_short` programs are CPU-bound test jobs.

### Assignment 4 - SimpleSmartLoader

Build the loader library, test executables, and launcher:

```bash
make -C Assignment_4/SimpleSmartLoader
```

Run the test programs:

```bash
cd Assignment_4/SimpleSmartLoader
./bin/launch ./test/fib
./bin/launch ./test/sum
```

Unlike the basic loader in Assignment 1, `SimpleSmartLoader` initially reads the ELF and program headers rather than mapping all program contents. It installs a `SIGSEGV` handler and maps individual 4 KB pages when the program first accesses them. It then reports the total page faults, page allocations, and internal fragmentation.

### Assignment 5 - Simple Multithreader

Build the vector and matrix examples:

```bash
make -C Assignment_5
```

Run the examples with an optional thread count and problem size:

```bash
cd Assignment_5
./vector 4 1000000
./matrix 4 256
```

Usage:

```text
./vector [num_threads] [size]
./matrix [num_threads] [size]
```

Both arguments are optional. The default thread count is `2`; the default vector length is `48,000,000`, and the default matrix dimension is `1024`.

`simple-multithreader.h` provides two overloaded `parallel_for` functions:

- A 1D version that distributes `[low, high)` across the requested number of threads.
- A 2D version that distributes the `(i, j)` iteration space across threads.

Work is divided into contiguous chunks with sizes differing by at most one iteration. The calling thread performs one chunk, additional work is handled by Pthreads, and all created threads are joined before the call returns. The examples validate their results with assertions.

## Cleaning Build Artifacts

Assignments with Makefiles provide a `clean` target:

```bash
make -C Assignment_1/starter clean
make -C Assignment_3 clean
make -C Assignment_4/SimpleSmartLoader clean
make -C Assignment_5 clean
```

For Assignment 2, remove the executable created by the manual compile command:

```bash
rm -f Assignment_2/simple-shell
```

## Notes

- These are focused assignment implementations, not production-ready replacements for a full Unix shell, operating-system scheduler, or system ELF loader.
- The Assignment 2 shell implements a limited command syntax; it does not aim to provide the full set of features available in shells such as Bash.
- The ELF loaders target 32-bit little-endian x86 ELF executables and rely on Linux memory-mapping and signal behavior.
- Build each assignment separately and consult the PDF brief or design document included in its folder for assignment-specific requirements.
