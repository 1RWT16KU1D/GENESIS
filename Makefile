CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -Wpedantic -O2 -Iinclude
LDFLAGS :=

VM_SRCS := src/vm.c src/cpu.c src/decoder.c src/memory.c
VM_OBJS := $(VM_SRCS:.c=.o)

MAIN_SRC := src/main.c
MAIN_OBJ := $(MAIN_SRC:.c=.o)

ASM_SRCS     := src/assembler.c src/decoder.c
ASM_OBJS     := $(ASM_SRCS:.c=.o)
ASM_MAIN_SRC := src/assembler_main.c
ASM_MAIN_OBJ := $(ASM_MAIN_SRC:.c=.o)

TEST_VM_SRC  := tests/test_vm.c
TEST_VM_OBJ  := $(TEST_VM_SRC:.c=.o)
TEST_MEM_SRC := tests/test_memory.c
TEST_MEM_OBJ := $(TEST_MEM_SRC:.c=.o)
TEST_ASM_SRC := tests/test_assembler.c
TEST_ASM_OBJ := $(TEST_ASM_SRC:.c=.o)
TEST_INT_SRC := tests/test_integration.c
TEST_INT_OBJ := $(TEST_INT_SRC:.c=.o)

.PHONY: all test clean

all: mvm32 assembler

mvm32: $(VM_OBJS) $(MAIN_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

assembler: $(ASM_OBJS) $(ASM_MAIN_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test_vm: $(VM_OBJS) $(TEST_VM_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test_memory: $(VM_OBJS) $(TEST_MEM_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test_assembler: $(VM_OBJS) src/assembler.o $(TEST_ASM_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test_integration: $(VM_OBJS) src/assembler.o $(TEST_INT_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

test: test_vm test_memory test_assembler test_integration
	./test_vm
	./test_memory
	./test_assembler
	./test_integration

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(VM_OBJS) $(MAIN_OBJ) $(ASM_OBJS) $(ASM_MAIN_OBJ) \
	      $(TEST_VM_OBJ) $(TEST_MEM_OBJ) $(TEST_ASM_OBJ) $(TEST_INT_OBJ) \
	      mvm32 assembler test_vm test_memory test_assembler test_integration programs/*.bin
