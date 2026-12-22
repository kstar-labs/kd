# kd standalone header test and freestanding compile check.
#
#   make                     build and run the host test
#   make test                host test
#   make check-freestanding  compile with -nostdinc and no libc
#   make check               host test + freestanding compile check
#   make single-header       copy the public header
#   make clean

CC ?= cc
CFLAGS ?= -std=gnu11 -O2 -g
WARN ?= -Wall -Wextra -Werror
KTYPES_INCLUDE ?= ../ktypes/include
BUILD_DIR ?= build
HEADER := include/kd.h

CORE_CFLAGS := -ffreestanding -fno-builtin \
	-fno-tree-loop-distribute-patterns -fno-stack-protector -nostdinc

.PHONY: all test single-header check-freestanding check clean
.DEFAULT_GOAL := all

all: test

$(BUILD_DIR)/kd-test: tests/test_kd.c $(HEADER)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(WARN) -Iinclude -I$(KTYPES_INCLUDE) $< -o $@

test: $(BUILD_DIR)/kd-test
	./$(BUILD_DIR)/kd-test

$(BUILD_DIR)/freestanding.o: tests/freestanding.c $(HEADER)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(WARN) $(CORE_CFLAGS) -Iinclude \
		-I$(KTYPES_INCLUDE) -c $< -o $@

check-freestanding: $(BUILD_DIR)/freestanding.o

single-header:
	@mkdir -p $(BUILD_DIR)/single-header
	cp $(HEADER) $(BUILD_DIR)/single-header/kd.h

check: test check-freestanding

clean:
	rm -rf $(BUILD_DIR)
