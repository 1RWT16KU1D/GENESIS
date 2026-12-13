#ifndef MVM32_ASSEMBLER_H
#define MVM32_ASSEMBLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool asm_assemble_string(const char *source,
                         uint32_t **out_code,
                         size_t *out_count,
                         char *err_buf,
                         size_t err_buf_size);

bool asm_assemble_file(const char *input_path,
                       const char *output_path,
                       char *err_buf,
                       size_t err_buf_size);

#endif // MVM32_ASSEMBLER_H
