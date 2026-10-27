CC ?= gcc
AR ?= ar
CFLAGS ?= -O2 -Wall -Wextra -std=c99
INCLUDES = -Iinclude

SRC = src/nor_flash.c
OBJ = build/nor_flash.o
LIB = build/libnor_flash.a

.PHONY: all clean check

all: $(LIB)

build:
	mkdir -p build

$(OBJ): $(SRC) | build
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

$(LIB): $(OBJ)
	$(AR) rcs $@ $^

check:
	$(CC) -fsyntax-only $(CFLAGS) $(INCLUDES) $(SRC) examples/flash_example.c
	@echo "All syntax and type checks passed."

clean:
	rm -rf build
