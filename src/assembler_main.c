#include "assembler.h"

#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s <program.gns> <program.bin>\n", argv[0]);
        return 1;
    }

    char err[256] = {0};
    if (!asm_assemble_file(argv[1], argv[2], err, sizeof(err)))
    {
        fprintf(stderr, "Assembler Error: %s\n", err);
        return 1;
    }

    return 0;
}
