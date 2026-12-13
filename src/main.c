#include "isa.h"
#include "vm.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma region Binary Loader and Runners
static bool loadBinaryFile(const char *path, uint32_t **outCode, size_t *outCount)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        fprintf(stderr, "Error: failed to open '%s'\n", path);
        return false;
    }

    if (fseek(fp, 0, SEEK_END) != 0)
    {
        fprintf(stderr, "Error: failed to seek '%s'\n", path);
        fclose(fp);
        return false;
    }

    long fileSize = ftell(fp);
    if (fileSize < 0 || (fileSize % 4) != 0 || fileSize == 0)
    {
        fprintf(stderr, "Error: '%s' size (%ld) must be a non-zero multiple of 4 bytes\n",
                path, fileSize);
        fclose(fp);
        return false;
    }
    rewind(fp);

    size_t count = (size_t)fileSize / 4U;
    uint32_t *code = malloc(count * sizeof(uint32_t));
    if (code == NULL)
    {
        fprintf(stderr, "Error: out of memory reading '%s'\n", path);
        fclose(fp);
        return false;
    }

    uint8_t buf[4];
    for (size_t i = 0; i < count; i++)
    {
        if (fread(buf, 1, 4, fp) != 4)
        {
            fprintf(stderr, "Error: unexpected EOF reading '%s'\n", path);
            free(code);
            fclose(fp);
            return false;
        }
        code[i] = ((uint32_t)buf[0]) |
                  ((uint32_t)buf[1] << 8) |
                  ((uint32_t)buf[2] << 16) |
                  ((uint32_t)buf[3] << 24);
    }

    fclose(fp);
    *outCode = code;
    *outCount = count;
    return true;
}

static vm_error_t runStepMode(vm_t *vm)
{
    vm->trace = true;
    char line[64];

    while (!vm->halted)
    {
        fprintf(stderr, "[STEP] PC=%04u [Enter=step, r=regs, q=quit]> ", vm->pc);
        fflush(stderr);
        if (fgets(line, sizeof(line), stdin) == NULL)
        {
            break;
        }
        if (line[0] == 'q' || line[0] == 'Q')
        {
            break;
        }
        if (line[0] == 'r' || line[0] == 'R')
        {
            vm_dump_registers(vm);
            continue;
        }
        vm_step(vm);
    }

    return vm->error;
}

static int runPhase1Demo(bool trace, bool step, bool dumpRegs)
{
    uint32_t program[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 10),
        isa_encode(OP_LI,   1, 0, 0, 20),
        isa_encode(OP_ADD,  2, 0, 1, 0),
        isa_encode(OP_OUT,  0, 2, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm.trace = trace;
    if (!vm_load_program(&vm, program, sizeof(program) / sizeof(program[0])))
    {
        fprintf(stderr, "VM Load Error: %s\n", vm.error_msg);
        vm_destroy(&vm);
        return 1;
    }

    vm_error_t err = step ? runStepMode(&vm) : vm_run(&vm);
    if (dumpRegs)
    {
        vm_dump_registers(&vm);
    }
    if (err != VM_OK)
    {
        fprintf(stderr, "VM Runtime Error (%s): %s\n",
                vm_error_string(err), vm.error_msg);
        vm_destroy(&vm);
        return 1;
    }

    vm_destroy(&vm);
    return 0;
}
#pragma endregion

#pragma region Entry Point
int main(int argc, char **argv)
{
    bool dumpRegs = false;
    bool trace = false;
    bool step = false;
    const char *programPath = NULL;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--dump-registers") == 0)
        {
            dumpRegs = true;
        }
        else if (strcmp(argv[i], "--trace") == 0)
        {
            trace = true;
        }
        else if (strcmp(argv[i], "--step") == 0)
        {
            step = true;
        }
        else if (strcmp(argv[i], "--demo-phase1") == 0)
        {
            programPath = NULL;
        }
        else if (argv[i][0] == '-')
        {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            fprintf(stderr,
                    "Usage: %s [--trace] [--step] [--dump-registers] [program.bin]\n",
                    argv[0]);
            return 1;
        }
        else
        {
            if (programPath != NULL)
            {
                fprintf(stderr, "Unexpected extra argument: %s\n", argv[i]);
                return 1;
            }
            programPath = argv[i];
        }
    }

    if (programPath == NULL)
    {
        return runPhase1Demo(trace, step, dumpRegs);
    }

    uint32_t *code = NULL;
    size_t count = 0;
    if (!loadBinaryFile(programPath, &code, &count))
    {
        return 1;
    }

    vm_t vm;
    vm_init(&vm);
    vm.trace = trace;
    if (!vm_load_program(&vm, code, count))
    {
        fprintf(stderr, "VM Load Error: %s\n", vm.error_msg);
        free(code);
        vm_destroy(&vm);
        return 1;
    }
    free(code);

    vm_error_t err = step ? runStepMode(&vm) : vm_run(&vm);
    if (dumpRegs)
    {
        vm_dump_registers(&vm);
    }
    if (err != VM_OK)
    {
        fprintf(stderr, "VM Runtime Error (%s): %s\n",
                vm_error_string(err), vm.error_msg);
        vm_destroy(&vm);
        return 1;
    }

    vm_destroy(&vm);
    return 0;
}
#pragma endregion
