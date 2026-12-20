CC      = gcc
CFLAGS  = -Wall -Wextra -O2
LIBS    = -lws2_32
TARGET  = medimem.exe
SRC     = main.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LIBS)

run: $(TARGET)
	.\$(TARGET)

clean:
	del /Q $(TARGET) 2>NUL || true

.PHONY: all run clean
