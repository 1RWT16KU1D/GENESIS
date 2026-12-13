#include "assembler.h"
#include "isa.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum
{
    FMT_NONE,      // NOP, HALT
    FMT_REG1_SRC,  // PUSH, FREE, OUT
    FMT_REG1_DST,  // POP
    FMT_JMP,       // JMP label
    FMT_REG2,      // MOV, NOT, ALLOC
    FMT_REG_IMM,   // LI
    FMT_REG2_IMM,  // ADDI, SHL, SHR
    FMT_REG3,      // ADD, SUB, MUL, DIV, AND, OR, XOR
    FMT_MEM_LD,    // LD Rd, [Rs1+imm]
    FMT_MEM_ST,    // ST Rs2, [Rs1+imm]
    FMT_BRANCH     // BEQ, BNE, BLT, BGT
} asm_format_t;

typedef struct
{
    const char *mnemonic;
    isa_opcode_t opcode;
    asm_format_t format;
} asm_op_spec_t;

static const asm_op_spec_t OP_TABLE[] =
{
    {"NOP",   OP_NOP,   FMT_NONE},
    {"HALT",  OP_HALT,  FMT_NONE},
    {"MOV",   OP_MOV,   FMT_REG2},
    {"LI",    OP_LI,    FMT_REG_IMM},
    {"ADD",   OP_ADD,   FMT_REG3},
    {"ADDI",  OP_ADDI,  FMT_REG2_IMM},
    {"SUB",   OP_SUB,   FMT_REG3},
    {"MUL",   OP_MUL,   FMT_REG3},
    {"DIV",   OP_DIV,   FMT_REG3},
    {"AND",   OP_AND,   FMT_REG3},
    {"OR",    OP_OR,    FMT_REG3},
    {"XOR",   OP_XOR,   FMT_REG3},
    {"NOT",   OP_NOT,   FMT_REG2},
    {"SHL",   OP_SHL,   FMT_REG2_IMM},
    {"SHR",   OP_SHR,   FMT_REG2_IMM},
    {"LD",    OP_LD,    FMT_MEM_LD},
    {"ST",    OP_ST,    FMT_MEM_ST},
    {"JMP",   OP_JMP,   FMT_JMP},
    {"BEQ",   OP_BEQ,   FMT_BRANCH},
    {"BNE",   OP_BNE,   FMT_BRANCH},
    {"BLT",   OP_BLT,   FMT_BRANCH},
    {"BGT",   OP_BGT,   FMT_BRANCH},
    {"PUSH",  OP_PUSH,  FMT_REG1_SRC},
    {"POP",   OP_POP,   FMT_REG1_DST},
    {"ALLOC", OP_ALLOC, FMT_REG2},
    {"FREE",  OP_FREE,  FMT_REG1_SRC},
    {"OUT",   OP_OUT,   FMT_REG1_SRC}
};

#define OP_TABLE_LEN (sizeof(OP_TABLE) / sizeof(OP_TABLE[0]))

typedef struct
{
    char *name;
    uint32_t pc;
} asm_label_t;

typedef struct
{
    size_t lineNum;
    uint32_t pc;
    const asm_op_spec_t *spec;
    char *operands;
} asm_parsed_inst_t;

typedef struct
{
    asm_label_t *labels;
    size_t labelCount;
    size_t labelCap;

    asm_parsed_inst_t *insts;
    size_t instCount;
    size_t instCap;
} asm_state_t;

#pragma region Helper Functions
static void setErr(char *buf, size_t size, size_t line, const char *fmt, ...)
{
    if (buf == NULL || size == 0)
    {
        return;
    }
    int n = 0;
    if (line > 0)
    {
        n = snprintf(buf, size, "Line %zu: ", line);
    }
    if (n < 0 || (size_t)n >= size)
    {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf + n, size - (size_t)n, fmt, args);
    va_end(args);
}

static char *asmStrdupN(const char *s, size_t len)
{
    char *copy = malloc(len + 1U);
    if (copy != NULL)
    {
        memcpy(copy, s, len);
        copy[len] = '\0';
    }
    return copy;
}

static char *trimInplace(char *s)
{
    while (*s != '\0' && isspace((unsigned char)*s))
    {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1U]))
    {
        s[--len] = '\0';
    }
    return s;
}

static void stripComment(char *s)
{
    for (size_t i = 0; s[i] != '\0'; i++)
    {
        if (s[i] == ';' || s[i] == '#')
        {
            s[i] = '\0';
            return;
        }
        if (s[i] == '/' && s[i + 1U] == '/')
        {
            s[i] = '\0';
            return;
        }
    }
}

static int strCaseCmp(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0')
    {
        int ca = toupper((unsigned char)*a);
        int cb = toupper((unsigned char)*b);
        if (ca != cb)
        {
            return ca - cb;
        }
        a++;
        b++;
    }
    return toupper((unsigned char)*a) - toupper((unsigned char)*b);
}

static const asm_op_spec_t *findOp(const char *mnemonic)
{
    for (size_t i = 0; i < OP_TABLE_LEN; i++)
    {
        if (strCaseCmp(mnemonic, OP_TABLE[i].mnemonic) == 0)
        {
            return &OP_TABLE[i];
        }
    }
    return NULL;
}

static bool isValidLabelName(const char *name)
{
    if (name[0] == '\0' || (!isalpha((unsigned char)name[0]) && name[0] != '_'))
    {
        return false;
    }
    for (size_t i = 1; name[i] != '\0'; i++)
    {
        if (!isalnum((unsigned char)name[i]) && name[i] != '_')
        {
            return false;
        }
    }
    return true;
}

static int findLabel(const asm_state_t *st, const char *name)
{
    for (size_t i = 0; i < st->labelCount; i++)
    {
        if (strcmp(st->labels[i].name, name) == 0)
        {
            return (int)i;
        }
    }
    return -1;
}

static bool addLabel(asm_state_t *st, const char *name, uint32_t pc,
                     size_t lineNum, char *err, size_t errSz)
{
    if (!isValidLabelName(name))
    {
        setErr(err, errSz, lineNum, "Invalid label name '%s'", name);
        return false;
    }
    if (findLabel(st, name) >= 0)
    {
        setErr(err, errSz, lineNum, "Duplicate label '%s'", name);
        return false;
    }
    if (st->labelCount == st->labelCap)
    {
        size_t newCap = st->labelCap == 0 ? 16 : st->labelCap * 2;
        asm_label_t *tmp = realloc(st->labels, newCap * sizeof(asm_label_t));
        if (tmp == NULL)
        {
            setErr(err, errSz, lineNum, "Out of memory storing label");
            return false;
        }
        st->labels = tmp;
        st->labelCap = newCap;
    }
    st->labels[st->labelCount].name = asmStrdupN(name, strlen(name));
    if (st->labels[st->labelCount].name == NULL)
    {
        setErr(err, errSz, lineNum, "Out of memory storing label");
        return false;
    }
    st->labels[st->labelCount].pc = pc;
    st->labelCount++;
    return true;
}

static bool addInst(asm_state_t *st, size_t lineNum, uint32_t pc,
                    const asm_op_spec_t *spec, const char *operands,
                    char *err, size_t errSz)
{
    if (st->instCount == st->instCap)
    {
        size_t newCap = st->instCap == 0 ? 32 : st->instCap * 2;
        asm_parsed_inst_t *tmp = realloc(st->insts, newCap * sizeof(asm_parsed_inst_t));
        if (tmp == NULL)
        {
            setErr(err, errSz, lineNum, "Out of memory storing instruction");
            return false;
        }
        st->insts = tmp;
        st->instCap = newCap;
    }
    st->insts[st->instCount].lineNum = lineNum;
    st->insts[st->instCount].pc = pc;
    st->insts[st->instCount].spec = spec;
    st->insts[st->instCount].operands = asmStrdupN(operands, strlen(operands));
    if (st->insts[st->instCount].operands == NULL)
    {
        setErr(err, errSz, lineNum, "Out of memory storing operands");
        return false;
    }
    st->instCount++;
    return true;
}

static void freeState(asm_state_t *st)
{
    for (size_t i = 0; i < st->labelCount; i++)
    {
        free(st->labels[i].name);
    }
    free(st->labels);
    for (size_t i = 0; i < st->instCount; i++)
    {
        free(st->insts[i].operands);
    }
    free(st->insts);
}
#pragma endregion

#pragma region Operand Parsing
static bool parseRegister(const char *tok, uint8_t *outReg)
{
    if (tok == NULL || (tok[0] != 'R' && tok[0] != 'r'))
    {
        return false;
    }
    if (tok[1] < '0' || tok[1] > '7' || tok[2] != '\0')
    {
        return false;
    }
    *outReg = (uint8_t)(tok[1] - '0');
    return true;
}

static bool parseIntLiteral(const char *tok, int32_t *outVal)
{
    if (tok == NULL || tok[0] == '\0')
    {
        return false;
    }
    const char *p = tok;
    bool neg = false;
    if (*p == '-')
    {
        neg = true;
        p++;
    }
    else if (*p == '+')
    {
        p++;
    }
    if (*p == '\0')
    {
        return false;
    }

    int base = 10;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
    {
        base = 16;
        p += 2;
        if (*p == '\0' || !isxdigit((unsigned char)*p))
        {
            return false;
        }
    }
    else if (!isdigit((unsigned char)*p))
    {
        // Reject leading whitespace or double signs before strtoll
        return false;
    }

    errno = 0;
    char *end = NULL;
    long long val = strtoll(p, &end, base);
    if (errno != 0 || end == p || *end != '\0')
    {
        return false;
    }
    if (neg)
    {
        val = -val;
    }
    if (val < INT32_MIN || val > INT32_MAX)
    {
        return false;
    }
    *outVal = (int32_t)val;
    return true;
}

static bool parseImm18(const char *tok, int32_t *outImm,
                       size_t lineNum, char *err, size_t errSz)
{
    int32_t val = 0;
    if (!parseIntLiteral(tok, &val))
    {
        setErr(err, errSz, lineNum, "Invalid immediate operand '%s'", tok);
        return false;
    }
    if (val < ISA_IMM_MIN || val > ISA_IMM_MAX)
    {
        setErr(err, errSz, lineNum,
               "Immediate %d out of 18-bit signed range [%d, %d]",
               val, ISA_IMM_MIN, ISA_IMM_MAX);
        return false;
    }
    *outImm = val;
    return true;
}

// Parse [Rs1+imm], [Rs1-imm], or [Rs1]
static bool parseMemOperand(char *tok, uint8_t *outBase, int32_t *outOff,
                            size_t lineNum, char *err, size_t errSz)
{
    tok = trimInplace(tok);
    size_t len = strlen(tok);
    if (len < 4 || tok[0] != '[' || tok[len - 1U] != ']')
    {
        setErr(err, errSz, lineNum, "Malformed memory operand '%s'", tok);
        return false;
    }
    tok[len - 1U] = '\0';
    char *inner = trimInplace(tok + 1);

    char *plus = strchr(inner, '+');
    char *minus = strchr(inner, '-');
    char *sep = NULL;
    int sign = 1;

    if (plus != NULL && minus != NULL)
    {
        setErr(err, errSz, lineNum, "Malformed memory operand '[%s]'", inner);
        return false;
    }
    if (plus != NULL)
    {
        sep = plus;
        sign = 1;
    }
    else if (minus != NULL)
    {
        sep = minus;
        sign = -1;
    }

    if (sep == NULL)
    {
        if (!parseRegister(inner, outBase))
        {
            setErr(err, errSz, lineNum, "Invalid base register '%s'", inner);
            return false;
        }
        *outOff = 0;
        return true;
    }

    *sep = '\0';
    char *regStr = trimInplace(inner);
    char *offStr = trimInplace(sep + 1);

    if (!parseRegister(regStr, outBase))
    {
        setErr(err, errSz, lineNum, "Invalid base register '%s'", regStr);
        return false;
    }
    if (offStr[0] == '\0' || offStr[0] == '+' || offStr[0] == '-')
    {
        setErr(err, errSz, lineNum, "Malformed offset in memory operand");
        return false;
    }

    int32_t rawOff = 0;
    if (!parseIntLiteral(offStr, &rawOff))
    {
        setErr(err, errSz, lineNum, "Invalid memory offset '%s'", offStr);
        return false;
    }
    int64_t finalOff = (int64_t)rawOff * (int64_t)sign;
    if (finalOff < ISA_IMM_MIN || finalOff > ISA_IMM_MAX)
    {
        setErr(err, errSz, lineNum,
               "Memory offset %lld out of 18-bit range [%d, %d]",
               (long long)finalOff, ISA_IMM_MIN, ISA_IMM_MAX);
        return false;
    }
    *outOff = (int32_t)finalOff;
    return true;
}

static size_t splitOperands(char *str, char *outParts[], size_t maxParts)
{
    str = trimInplace(str);
    if (*str == '\0')
    {
        return 0;
    }

    size_t count = 0;
    char *curr = str;
    while (curr != NULL)
    {
        char *comma = strchr(curr, ',');
        if (comma != NULL)
        {
            *comma = '\0';
        }
        if (count < maxParts)
        {
            outParts[count] = trimInplace(curr);
        }
        count++;
        curr = (comma != NULL) ? (comma + 1) : NULL;
    }
    return count;
}

static bool resolveBranchOffset(const asm_state_t *st, const char *targetTok,
                                uint32_t instPc, int32_t *outOffset,
                                size_t lineNum, char *err, size_t errSz)
{
    int idx = findLabel(st, targetTok);
    if (idx < 0)
    {
        setErr(err, errSz, lineNum, "Undefined label '%s'", targetTok);
        return false;
    }
    int64_t diff = (int64_t)st->labels[idx].pc - (int64_t)(instPc + 1U);
    if (diff < ISA_IMM_MIN || diff > ISA_IMM_MAX)
    {
        setErr(err, errSz, lineNum, "Branch offset %lld out of range", (long long)diff);
        return false;
    }
    *outOffset = (int32_t)diff;
    return true;
}
#pragma endregion

#pragma region Two-Pass Assembler
static bool pass1(const char *source, asm_state_t *st, char *err, size_t errSz)
{
    const char *p = source;
    size_t lineNum = 1;
    uint32_t pc = 0;

    while (*p != '\0')
    {
        const char *eol = strchr(p, '\n');
        size_t len = (eol != NULL) ? (size_t)(eol - p) : strlen(p);
        char *line = asmStrdupN(p, len);
        if (line == NULL)
        {
            setErr(err, errSz, lineNum, "Out of memory reading source line");
            return false;
        }

        stripComment(line);
        char *s = trimInplace(line);

        if (*s != '\0')
        {
            char *colon = strchr(s, ':');
            if (colon != NULL)
            {
                bool isLabel = true;
                for (char *c = s; c < colon; c++)
                {
                    if (isspace((unsigned char)*c) || *c == ',' || *c == '[')
                    {
                        isLabel = false;
                        break;
                    }
                }
                if (isLabel)
                {
                    *colon = '\0';
                    char *labelName = trimInplace(s);
                    if (!addLabel(st, labelName, pc, lineNum, err, errSz))
                    {
                        free(line);
                        return false;
                    }
                    s = trimInplace(colon + 1);
                }
            }

            if (*s != '\0')
            {
                char *sp = s;
                while (*sp != '\0' && !isspace((unsigned char)*sp))
                {
                    sp++;
                }
                if (*sp != '\0')
                {
                    *sp = '\0';
                    sp++;
                }
                const asm_op_spec_t *spec = findOp(s);
                if (spec == NULL)
                {
                    setErr(err, errSz, lineNum, "Unknown instruction '%s'", s);
                    free(line);
                    return false;
                }
                char *operands = trimInplace(sp);
                if (!addInst(st, lineNum, pc, spec, operands, err, errSz))
                {
                    free(line);
                    return false;
                }
                pc++;
            }
        }

        free(line);
        if (eol == NULL)
        {
            break;
        }
        p = eol + 1;
        lineNum++;
    }

    return true;
}

static bool pass2(const asm_state_t *st, uint32_t **outCode, size_t *outCount,
                  char *err, size_t errSz)
{
    if (st->instCount == 0)
    {
        setErr(err, errSz, 0, "Source contains no instructions");
        return false;
    }

    uint32_t *code = malloc(st->instCount * sizeof(uint32_t));
    if (code == NULL)
    {
        setErr(err, errSz, 0, "Out of memory allocating machine code");
        return false;
    }

    for (size_t i = 0; i < st->instCount; i++)
    {
        const asm_parsed_inst_t *inst = &st->insts[i];
        char *opsCopy = asmStrdupN(inst->operands, strlen(inst->operands));
        if (opsCopy == NULL)
        {
            free(code);
            setErr(err, errSz, inst->lineNum, "Out of memory");
            return false;
        }

        char *parts[4] = {NULL, NULL, NULL, NULL};
        size_t n = splitOperands(opsCopy, parts, 4);

        uint8_t rd = 0, rs1 = 0, rs2 = 0;
        int32_t imm = 0;
        bool ok = true;

        switch (inst->spec->format)
        {
        case FMT_NONE:
            if (n != 0)
            {
                setErr(err, errSz, inst->lineNum,
                       "%s takes no operands", inst->spec->mnemonic);
                ok = false;
            }
            break;

        case FMT_REG1_SRC:
            if (n != 1 || !parseRegister(parts[0], &rs1))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects 1 register operand", inst->spec->mnemonic);
                ok = false;
            }
            break;

        case FMT_REG1_DST:
            if (n != 1 || !parseRegister(parts[0], &rd))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects 1 register operand", inst->spec->mnemonic);
                ok = false;
            }
            break;

        case FMT_JMP:
            if (n != 1)
            {
                setErr(err, errSz, inst->lineNum, "JMP expects 1 label operand");
                ok = false;
            }
            else
            {
                ok = resolveBranchOffset(st, parts[0], inst->pc, &imm,
                                         inst->lineNum, err, errSz);
            }
            break;

        case FMT_REG2:
            if (n != 2 || !parseRegister(parts[0], &rd) || !parseRegister(parts[1], &rs1))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects Rd, Rs", inst->spec->mnemonic);
                ok = false;
            }
            break;

        case FMT_REG_IMM:
            if (n != 2 || !parseRegister(parts[0], &rd))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects Rd, imm", inst->spec->mnemonic);
                ok = false;
            }
            else
            {
                ok = parseImm18(parts[1], &imm, inst->lineNum, err, errSz);
            }
            break;

        case FMT_REG2_IMM:
            if (n != 3 || !parseRegister(parts[0], &rd) || !parseRegister(parts[1], &rs1))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects Rd, Rs1, imm", inst->spec->mnemonic);
                ok = false;
            }
            else if (parseImm18(parts[2], &imm, inst->lineNum, err, errSz))
            {
                if ((inst->spec->opcode == OP_SHL || inst->spec->opcode == OP_SHR) &&
                    (imm < 0 || imm > 31))
                {
                    setErr(err, errSz, inst->lineNum,
                           "Shift amount %d out of range [0, 31]", imm);
                    ok = false;
                }
            }
            else
            {
                ok = false;
            }
            break;

        case FMT_REG3:
            if (n != 3 || !parseRegister(parts[0], &rd) ||
                !parseRegister(parts[1], &rs1) || !parseRegister(parts[2], &rs2))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects Rd, Rs1, Rs2", inst->spec->mnemonic);
                ok = false;
            }
            break;

        case FMT_MEM_LD:
            if (n != 2 || !parseRegister(parts[0], &rd))
            {
                setErr(err, errSz, inst->lineNum, "LD expects Rd, [Rs1+imm]");
                ok = false;
            }
            else
            {
                ok = parseMemOperand(parts[1], &rs1, &imm, inst->lineNum, err, errSz);
            }
            break;

        case FMT_MEM_ST:
            if (n != 2 || !parseRegister(parts[0], &rs2))
            {
                setErr(err, errSz, inst->lineNum, "ST expects Rs2, [Rs1+imm]");
                ok = false;
            }
            else
            {
                ok = parseMemOperand(parts[1], &rs1, &imm, inst->lineNum, err, errSz);
            }
            break;

        case FMT_BRANCH:
            if (n != 3 || !parseRegister(parts[0], &rs1) || !parseRegister(parts[1], &rs2))
            {
                setErr(err, errSz, inst->lineNum,
                       "%s expects Rs1, Rs2, label", inst->spec->mnemonic);
                ok = false;
            }
            else
            {
                ok = resolveBranchOffset(st, parts[2], inst->pc, &imm,
                                         inst->lineNum, err, errSz);
            }
            break;
        }

        free(opsCopy);
        if (!ok)
        {
            free(code);
            return false;
        }

        uint32_t encoded = isa_encode((uint8_t)inst->spec->opcode, rd, rs1, rs2, imm);
        isa_instruction_t check;
        isa_decode(encoded, &check);
        if (!isa_validate(&check))
        {
            free(code);
            setErr(err, errSz, inst->lineNum, "Internal encoding validation failed");
            return false;
        }
        code[i] = encoded;
    }

    *outCode = code;
    *outCount = st->instCount;
    return true;
}
#pragma endregion

#pragma region Public Interface
bool asm_assemble_string(const char *source,
                         uint32_t **out_code,
                         size_t *out_count,
                         char *err_buf,
                         size_t err_buf_size)
{
    if (source == NULL || out_code == NULL || out_count == NULL)
    {
        setErr(err_buf, err_buf_size, 0, "Invalid arguments to assembler");
        return false;
    }

    asm_state_t st = {0};
    bool ok = pass1(source, &st, err_buf, err_buf_size) &&
              pass2(&st, out_code, out_count, err_buf, err_buf_size);
    freeState(&st);
    return ok;
}

bool asm_assemble_file(const char *input_path,
                       const char *output_path,
                       char *err_buf,
                       size_t err_buf_size)
{
    FILE *in = fopen(input_path, "rb");
    if (in == NULL)
    {
        setErr(err_buf, err_buf_size, 0, "Cannot open input file '%s'", input_path);
        return false;
    }

    if (fseek(in, 0, SEEK_END) != 0)
    {
        fclose(in);
        setErr(err_buf, err_buf_size, 0, "Failed to seek '%s'", input_path);
        return false;
    }
    long fsize = ftell(in);
    if (fsize < 0)
    {
        fclose(in);
        setErr(err_buf, err_buf_size, 0, "Failed to read size of '%s'", input_path);
        return false;
    }
    rewind(in);

    char *source = malloc((size_t)fsize + 1U);
    if (source == NULL)
    {
        fclose(in);
        setErr(err_buf, err_buf_size, 0, "Out of memory reading '%s'", input_path);
        return false;
    }
    size_t readBytes = fread(source, 1, (size_t)fsize, in);
    fclose(in);
    source[readBytes] = '\0';

    uint32_t *code = NULL;
    size_t count = 0;
    bool ok = asm_assemble_string(source, &code, &count, err_buf, err_buf_size);
    free(source);
    if (!ok)
    {
        return false;
    }

    FILE *out = fopen(output_path, "wb");
    if (out == NULL)
    {
        free(code);
        setErr(err_buf, err_buf_size, 0, "Cannot open output file '%s'", output_path);
        return false;
    }

    // Write 32-bit words in portable little-endian byte order
    for (size_t i = 0; i < count; i++)
    {
        uint8_t bytes[4] =
        {
            (uint8_t)(code[i] & 0xFFU),
            (uint8_t)((code[i] >> 8) & 0xFFU),
            (uint8_t)((code[i] >> 16) & 0xFFU),
            (uint8_t)((code[i] >> 24) & 0xFFU)
        };
        if (fwrite(bytes, 1, 4, out) != 4)
        {
            fclose(out);
            free(code);
            setErr(err_buf, err_buf_size, 0, "Failed writing to '%s'", output_path);
            return false;
        }
    }

    fclose(out);
    free(code);
    return true;
}
#pragma endregion
