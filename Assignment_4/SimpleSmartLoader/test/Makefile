CC = gcc
CFLAGS = -m32 -no-pie -nostdlib

TARGETS = fib sum

all: $(TARGETS)

fib: fib.c
	$(CC) $(CFLAGS) fib.c -o fib

sum: sum.c
	$(CC) $(CFLAGS) sum.c -o sum

clean:
	rm -f $(TARGETS)
