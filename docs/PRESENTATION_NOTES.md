# GENESIS (MVM-32) — Presentation Notes

## 1. Project Introduction & Problem Statement

- **Project**: **GENESIS** (Architecture: **MVM-32**, Assembly Language: **GENESIS Assembly** `.gns`, Machine Code: `.bin`)
- **Introduction**: GENESIS is a 32-bit register-based Virtual Machine (MVM-32) with a custom Instruction Set Architecture (ISA), two-pass GENESIS Assembly (`.gns`) assembler, Fetch–Decode–Execute CPU engine, and integrated guest-memory allocator, implemented entirely in C11.
- **Problem Statement**: Understanding how CPUs, assembly languages, instruction encoding, virtual RAM, stacks, and dynamic heap allocators interact is difficult when studying each topic in isolation. High-level VMs hide low-level memory safety and hardware-level constraints, while real hardware lacks simple step-by-step observability.
- **Objectives**:
  - Design a clean, fixed-width 32-bit ISA with explicit bitwise encoding/decoding.
  - Implement a Fetch–Decode–Execute VM with bounds-checked virtual RAM and stack.
  - Adapt a host-pointer `sbrk()` allocator (`mhalloc.c`) into a safe guest-RAM allocator using integer offsets.
  - Build a standalone two-pass assembler producing portable little-endian binaries.
  - Provide `--trace`, `--step`, and `--dump-registers` debugging modes.

## 2. Existing Approach vs. Proposed Approach

| Aspect | Existing (`mhalloc.c` / Host-dependent) | Proposed (MVM-32) |
|---|---|---|
| Memory model | Uses `sbrk()` and host pointers | 4096-byte virtual RAM with integer guest offsets (`0..4095`) |
| Safety | Direct pointer arithmetic; no guest isolation | Bounds-checked, 4-byte aligned, static/heap/stack separation |
| Execution | Native host execution | Controlled Fetch–Decode–Execute loop with error trapping |
| Observability | Debugger required | Built-in `--trace`, `--step`, `--dump-registers` |

## 3. System Requirements

- Linux environment with `gcc` (C11, `-Wall -Wextra -Wpedantic`) and GNU `make`.
- Zero external library dependencies (standard C library only).

## 4. Architecture & Instruction Encoding

- **Registers**: 8 general-purpose 32-bit registers (`R0`–`R7`), `PC` (instruction index), `IR` (current 32-bit word), `SP` (stack pointer, initial `4096`), and flags `Z` (Zero) and `N` (Negative).
- **32-bit Fixed Instruction Format**:

```text
 31       27 26   24 23   21 20   18 17                          0
+-----------+-------+-------+-------+-----------------------------+
|  Opcode   |  Rd   |  Rs1  |  Rs2  |     Immediate / Offset      |
|  (5 bits) | (3 b) | (3 b) | (3 b) |         (18 bits)           |
+-----------+-------+-------+-------+-----------------------------+
```

- Signed 18-bit immediate range: `-131072` to `131071`.
- Encoded and decoded via explicit bitwise shifts and masks (no compiler-dependent C bitfields).

## 5. CPU Execution Cycle

1. **Fetch**: Read `program[PC]` into `IR`, increment `PC += 1`.
2. **Decode**: Extract `opcode`, `Rd`, `Rs1`, `Rs2`, and sign-extend `imm`; validate opcode and unused fields.
3. **Execute**: Perform ALU/logic (updating `Z`/`N`), little-endian `LD`/`ST`, downward `PUSH`/`POP`, signed `BLT`/`BGT` or `BEQ`/`BNE`/`JMP` (target validated), `ALLOC`/`FREE`, `OUT`, or `HALT`.

## 6. Virtual Memory Layout (4096 Bytes)

```text
0    +-------------------+
     | Static Data (512) |  0 .. 511
512  +-------------------+
     |    Heap (3072)    |  512 .. 3583  (boundary-tag allocator)
3584 +-------------------+
     |    Stack (512)    |  3584 .. 4095 (grows downward from 4096)
4096 +-------------------+
```

## 7. Guest-Memory Allocator Design

- **Boundary Tags**: 4-byte header (`payload_size | prev_free | free`) + 4-byte-aligned payload + 4-byte footer (`payload_size | free`).
- **Allocation (`memory_alloc`)**: First-fit scan; splits blocks when remaining space $\ge 12$ bytes (`4` header + `4` min payload + `4` footer). Returns guest offset in `[516, 3580)` or `0` on failure.
- **Deallocation (`memory_free`)**: Validates bounds, 4-byte alignment, block ownership, and double-free, then performs backward and forward coalescing.

## 8. Two-Pass Assembler Operation

- **Pass 1**: Strips comments (`;`, `#`, `//`), records `label:` positions (detecting duplicates), validates mnemonics, and tracks instruction indices.
- **Pass 2**: Validates operand counts/types, resolves branch offsets (`target_pc - (pc + 1)`), checks 18-bit immediate ranges, encodes 32-bit words, and writes portable little-endian `.bin` files.

## 9. Module Descriptions

- [include/isa.h](file:///home/mpatton8710/Projects/GENESIS/include/isa.h), [src/decoder.c](file:///home/mpatton8710/Projects/GENESIS/src/decoder.c): ISA opcodes, bit masks, encode/decode/validate.
- [include/vm.h](file:///home/mpatton8710/Projects/GENESIS/include/vm.h), [src/vm.c](file:///home/mpatton8710/Projects/GENESIS/src/vm.c): VM lifecycle, error codes, register dump.
- [src/cpu.c](file:///home/mpatton8710/Projects/GENESIS/src/cpu.c): Fetch–Decode–Execute loop and `--trace` formatter.
- [include/memory.h](file:///home/mpatton8710/Projects/GENESIS/include/memory.h), [src/memory.c](file:///home/mpatton8710/Projects/GENESIS/src/memory.c): Guest-memory boundary-tag allocator.
- [include/assembler.h](file:///home/mpatton8710/Projects/GENESIS/include/assembler.h), [src/assembler.c](file:///home/mpatton8710/Projects/GENESIS/src/assembler.c), [src/assembler_main.c](file:///home/mpatton8710/Projects/GENESIS/src/assembler_main.c): Two-pass assembler.
- [src/main.c](file:///home/mpatton8710/Projects/GENESIS/src/main.c): `mvm32` CLI (`--trace`, `--step`, `--dump-registers`).

## 10. Testing Methodology & Verified Results

Four automated C test suites compiled with `-std=c11 -Wall -Wextra -Wpedantic -O2`:
- `test_vm` (17 tests): ISA encoding, arithmetic/logic, `INT32_MIN / -1`, division by zero, shifts, `LD`/`ST` little-endian & bounds/alignment, stack overflow/underflow, branches, invalid opcodes.
- `test_memory` (7 tests): Allocation/alignment, splitting, first-fit reuse, forward/backward coalescing, exhaustion, double-free, invalid addresses, fragmentation stress, `ALLOC`/`FREE` instructions.
- `test_assembler` (5 tests): Arithmetic, negative/hex immediates, forward/backward labels, memory operands, syntax/semantic error cases.
- `test_integration` (4 tests): End-to-end assembly & execution of all 5 demo `.gns` files, `--trace` equivalence, single-step execution, malformed binary rejection.

## 11. Live Demonstration Sequence

```bash
make clean && make && make test

./assembler programs/arithmetic.gns programs/arithmetic.bin
./mvm32 programs/arithmetic.bin
# Expected: 30, 20, 200, 20

./assembler programs/fibonacci.gns programs/fibonacci.bin
./mvm32 programs/fibonacci.bin
# Expected: 0, 1, 1, 2, 3, 5, 8, 13, 21, 34

./assembler programs/memory.gns programs/memory.bin
./mvm32 programs/memory.bin
# Expected: 100, -250, -250, 100

./assembler programs/allocator.gns programs/allocator.bin
./mvm32 programs/allocator.bin
# Expected: 516, 111, 222, 516

./assembler programs/coalescing.gns programs/coalescing.bin
./mvm32 programs/coalescing.bin
# Expected: 516, 1524, 2532, 516, 999, 516

./mvm32 --trace programs/arithmetic.bin
./mvm32 --step programs/arithmetic.bin
```

## 12. Team Responsibility Split (3–4 Members)

- **Member 1 (ISA & CPU Core)**: Instruction encoding/decoding, Fetch–Decode–Execute loop, ALU/branch/stack semantics.
- **Member 2 (Guest-Memory Allocator)**: Adapting `mhalloc.c` boundary-tag design to virtual RAM, splitting, coalescing, validation.
- **Member 3 (Two-Pass Assembler)**: Lexer/parser, symbol table, branch offset resolution, portable little-endian binary output.
- **Member 4 (Debugging, Testing & Docs)**: `--trace`/`--step`, demonstration programs, unit/integration test suites, documentation.

## 13. Applications & Future Improvements

- **Applications**: Academic computer-architecture teaching tool, sandboxed bytecode execution, allocator behavior visualization.
- **Future Improvements**: Static `.word`/`.data` assembler directives, `CALL`/`RET` subroutine instructions, and an interactive TUI memory inspector.
