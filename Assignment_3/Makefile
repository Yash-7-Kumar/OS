all: simple-shell simple-scheduler fib fib_short

simple-shell: simple-shell.c
	gcc -Wall -o simple-shell simple-shell.c

simple-scheduler: simple-scheduler.c
	gcc -Wall -o simple-scheduler simple-scheduler.c

# test jobs
fib: fib.c dummy_main.h
	gcc -Wall -o fib fib.c

fib_short: fib.c dummy_main.h
	gcc -Wall -DN=30 -o fib_short fib.c

clean:
	rm -f simple-shell simple-scheduler fib fib_short
