CC ?= gcc
AR ?= ar
CFLAGS ?= -O2 -Wall -Wextra -Werror -std=c99
INCLUDES = -I.

SRC = nor_flash.c
OBJ = build/nor_flash.o
LIB = build/libnor_flash.a

.PHONY: all clean check arm

all: $(LIB)

build:
	mkdir -p build

$(OBJ): $(SRC) nor_flash.h | build
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

$(LIB): $(OBJ)
	$(AR) rcs $@ $^

check:
	$(CC) -fsyntax-only $(CFLAGS) $(INCLUDES) $(SRC)
	@echo "syntax/type check passed"

arm:
	$(MAKE) clean
	$(MAKE) CC=arm-none-eabi-gcc AR=arm-none-eabi-ar \
		CFLAGS="-O2 -Wall -Wextra -Werror -std=c99 -march=armv6 -marm"

clean:
	rm -rf build
