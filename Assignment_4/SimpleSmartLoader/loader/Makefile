CC = gcc
CFLAGS = -m32 -fPIC -Wall -Wextra

TARGET = ../bin/lib_simpleloader.so

all: $(TARGET)

$(TARGET): loader.c loader.h
	mkdir -p ../bin
	$(CC) $(CFLAGS) -shared loader.c -o $(TARGET)

clean:
	rm -f $(TARGET)