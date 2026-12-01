#pragma once

#include <stdint.h>

namespace tt {

enum Op : uint8_t {
  OP_NOP = 0,

  OP_PUSH_NIL,
  OP_PUSH_ME,
  OP_PUSH_UP,
  OP_PUSH_FRAME,
  OP_PUSH_INT16,
  OP_PUSH_CONST,

  OP_POP,
  OP_DUP,

  OP_GET_LOCAL,
  OP_SET_LOCAL,
  OP_GET_INST,
  OP_SET_INST,
  OP_GET_GLOBAL,

  OP_UNPACK_LIST,
  OP_POP_KEEP_UNDER,

  OP_MAKE_LIST,
  OP_MAKE_DICT,
  OP_MAKE_BLK,
  OP_STR_JAM,

  OP_ADD,
  OP_SUB,
  OP_MUL,
  OP_DIV,
  OP_MOD,
  OP_BIT_AND,
  OP_BIT_OR,
  OP_BIT_XOR,
  OP_EQ,
  OP_NE,
  OP_LT,
  OP_LE,
  OP_GT,
  OP_GE,

  OP_SEND,
  OP_SUPER_SEND,

  OP_JMP,
  OP_JMP_FALSE,
  OP_JMP_TRUE,
  OP_JMP_FALSE_PEEK,
  OP_JMP_TRUE_PEEK,
  OP_JMP_NOT_NIL_PEEK,
  OP_CASE_MATCH,

  OP_FOR_PREP,
  OP_FOR_STEP_0,
  OP_FOR_STEP_1,
  OP_FOR_STEP_2,

  OP_TRY_PUSH,
  OP_TRY_POP,

  OP_RET,
};

static inline uint32_t encodeIns(Op op, uint8_t a, uint16_t bc) {
  return static_cast<uint32_t>(op) |
         (static_cast<uint32_t>(a) << 8) |
         (static_cast<uint32_t>(bc) << 16);
}

static inline uint32_t encodeInsSigned(Op op, uint8_t a, int16_t sbc) {
  return encodeIns(op, a, static_cast<uint16_t>(sbc));
}

static inline Op       insOp(uint32_t ins)  { return static_cast<Op>(ins & 0xFFu); }
static inline uint8_t  insA(uint32_t ins)   { return static_cast<uint8_t>((ins >> 8) & 0xFFu); }
static inline uint16_t insBC(uint32_t ins)  { return static_cast<uint16_t>(ins >> 16); }
static inline int16_t  insSBC(uint32_t ins) { return static_cast<int16_t>(ins >> 16); }

}  // namespace tt
