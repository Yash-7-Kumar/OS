CC = gcc
CFLAGS = -m32 -no-pie -nostdlib

TARGET = fib

all: $(TARGET)

$(TARGET): fib.c
	$(CC) $(CFLAGS) fib.c -o $(TARGET)

clean:
	rm -f $(TARGET)