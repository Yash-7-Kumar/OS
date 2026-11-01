CC = gcc
CFLAGS = -m32 -pie -Wall -Wextra

TARGET = ../bin/launch
LIBDIR = ../bin

all: $(TARGET)

$(TARGET): launch.c ../loader/loader.h
	mkdir -p ../bin
	$(CC) $(CFLAGS) launch.c \
		-L$(LIBDIR) \
		-l_simpleloader \
		-Wl,-rpath,'$$ORIGIN' \
		-o $(TARGET)

clean:
	rm -f $(TARGET)
