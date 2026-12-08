#include "mips_asm.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace Mips {

namespace {

enum Fmt : uint8_t {
  R3,       // op rd, rs, rt
  R3V,      // op rd, rt, rs   (variable shifts)
  SHIFT,    // op rd, rt, shamt
  JR,       // jr rs
  JALR,     // jalr rs  |  jalr rd, rs
  MULDIV,   // op rs, rt
  MF,       // op rd
  MT,       // op rs
  NOARG,    // syscall / break
  SP2,      // SPECIAL2: op rd, rs, rt (mul)
  IMM_S,    // op rt, rs, signed16
  IMM_U,    // op rt, rs, unsigned16
  LUI,      // lui rt, unsigned16
  BR2,      // op rs, rt, label
  BR1,      // op rs, label (REGIMM uses `rt` as the sub-opcode)
  MEM,      // op rt, offset(rs)
  JUMP,     // op label
};

struct Op {
  const char *name;
  Fmt fmt;
  uint8_t opcode;
  uint8_t funct;  // R-type function, or REGIMM rt field for BR1
};

const Op kOps[] = {
    {"add", R3, 0, 0x20},     {"addu", R3, 0, 0x21},   {"sub", R3, 0, 0x22},
    {"subu", R3, 0, 0x23},    {"and", R3, 0, 0x24},    {"or", R3, 0, 0x25},
    {"xor", R3, 0, 0x26},     {"nor", R3, 0, 0x27},    {"slt", R3, 0, 0x2A},
    {"sltu", R3, 0, 0x2B},    {"sllv", R3V, 0, 0x04},  {"srlv", R3V, 0, 0x06},
    {"srav", R3V, 0, 0x07},   {"sll", SHIFT, 0, 0x00}, {"srl", SHIFT, 0, 0x02},
    {"sra", SHIFT, 0, 0x03},  {"jr", JR, 0, 0x08},     {"jalr", JALR, 0, 0x09},
    {"mult", MULDIV, 0, 0x18}, {"multu", MULDIV, 0, 0x19}, {"div", MULDIV, 0, 0x1A},
    {"divu", MULDIV, 0, 0x1B}, {"mfhi", MF, 0, 0x10},  {"mflo", MF, 0, 0x12},
    {"mthi", MT, 0, 0x11},    {"mtlo", MT, 0, 0x13},   {"syscall", NOARG, 0, 0x0C},
    {"break", NOARG, 0, 0x0D}, {"mul", SP2, 0x1C, 0x02},
    {"addi", IMM_S, 0x08, 0}, {"addiu", IMM_S, 0x09, 0}, {"slti", IMM_S, 0x0A, 0},
    {"sltiu", IMM_S, 0x0B, 0}, {"andi", IMM_U, 0x0C, 0}, {"ori", IMM_U, 0x0D, 0},
    {"xori", IMM_U, 0x0E, 0}, {"lui", LUI, 0x0F, 0},
    {"beq", BR2, 0x04, 0},    {"bne", BR2, 0x05, 0},   {"blez", BR1, 0x06, 0},
    {"bgtz", BR1, 0x07, 0},   {"bltz", BR1, 0x01, 0},  {"bgez", BR1, 0x01, 1},
    {"lb", MEM, 0x20, 0},     {"lh", MEM, 0x21, 0},    {"lw", MEM, 0x23, 0},
    {"lbu", MEM, 0x24, 0},    {"lhu", MEM, 0x25, 0},   {"sb", MEM, 0x28, 0},
    {"sh", MEM, 0x29, 0},     {"sw", MEM, 0x2B, 0},
    {"j", JUMP, 0x02, 0},     {"jal", JUMP, 0x03, 0},
};

const char *const kRegNames[32] = {"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3",
                                   "t0",   "t1", "t2", "t3", "t4", "t5", "t6", "t7",
                                   "s0",   "s1", "s2", "s3", "s4", "s5", "s6", "s7",
                                   "t8",   "t9", "k0", "k1", "gp", "sp", "fp", "ra"};

constexpr int AT = 1;

struct Ctx {
  int pass = 1;
  uint8_t *mem = nullptr;
  uint32_t memSize = 0;
  bool inText = true;
  uint32_t textPc = TEXT_BASE;
  uint32_t dataPc = DATA_BASE;
  std::vector<Symbol> eqv;
  Program *prog = nullptr;
  int line = 0;
  std::string file;  // set by .file, so errors can say "rf_codec.asm:12"
  char *err = nullptr;
  size_t errLen = 0;
};

bool fail(Ctx &c, const char *fmt, ...) {
  int n = c.file.empty() ? snprintf(c.err, c.errLen, "line %d: ", c.line)
                         : snprintf(c.err, c.errLen, "%s:%d: ", c.file.c_str(), c.line);
  if (n < 0 || (size_t)n >= c.errLen) return false;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(c.err + n, c.errLen - n, fmt, ap);
  va_end(ap);
  return false;
}

std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

const Symbol *find(const std::vector<Symbol> &v, const std::string &name) {
  for (const Symbol &s : v)
    if (s.name == name) return &s;
  return nullptr;
}

bool isIdent(const std::string &s) {
  if (s.empty() || !(isalpha((unsigned char)s[0]) || s[0] == '_' || s[0] == '.')) return false;
  for (char ch : s)
    if (!(isalnum((unsigned char)ch) || ch == '_' || ch == '.')) return false;
  return true;
}

bool parseReg(Ctx &c, const std::string &tok, int &r) {
  if (tok.size() < 2 || tok[0] != '$') return fail(c, "expected a register, got '%s'", tok.c_str());
  const std::string name = tok.substr(1);
  if (isdigit((unsigned char)name[0])) {
    char *end;
    long v = strtol(name.c_str(), &end, 10);
    if (*end == 0 && v >= 0 && v < 32) {
      r = (int)v;
      return true;
    }
  } else {
    for (int i = 0; i < 32; i++) {
      if (name == kRegNames[i]) {
        r = i;
        return true;
      }
    }
    if (name == "s8") {
      r = 30;
      return true;
    }
  }
  return fail(c, "unknown register '%s'", tok.c_str());
}

// One term: number, 'c', .eqv constant or label. Labels are unknown in pass 1 (value 0).
bool parseTerm(Ctx &c, const std::string &t, int64_t &v, bool allowLabel) {
  if (t.empty()) return fail(c, "missing value");
  if (t.size() == 3 && t[0] == '\'' && t[2] == '\'') {
    v = (unsigned char)t[1];
    return true;
  }
  if (isdigit((unsigned char)t[0])) {
    const bool hex = t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X');
    char *end;
    v = strtoll(t.c_str(), &end, hex ? 16 : 10);
    if (*end != 0) return fail(c, "bad number '%s'", t.c_str());
    return true;
  }
  if (!isIdent(t)) return fail(c, "bad value '%s'", t.c_str());
  if (const Symbol *s = find(c.eqv, t)) {
    v = (int32_t)s->value;
    return true;
  }
  if (!allowLabel) return fail(c, "unknown constant '%s' (labels are not allowed here)", t.c_str());
  if (const Symbol *s = find(c.prog->labels, t)) {
    v = s->value;
    return true;
  }
  if (c.pass == 1) {
    v = 0;
    return true;
  }
  return fail(c, "unknown label '%s'", t.c_str());
}

// A value: optional sign, then terms joined by + or -.
bool parseValue(Ctx &c, const std::string &s, int64_t &v, bool allowLabel) {
  std::string str = trim(s);
  v = 0;
  size_t i = 0;
  int sign = 1;
  if (!str.empty() && (str[0] == '-' || str[0] == '+')) {
    sign = str[0] == '-' ? -1 : 1;
    i = 1;
  }
  while (true) {
    size_t j = i;
    if (j < str.size() && str[j] == '\'') j = j + 3 <= str.size() ? j + 3 : str.size();
    while (j < str.size() && str[j] != '+' && str[j] != '-') j++;
    int64_t t;
    if (!parseTerm(c, trim(str.substr(i, j - i)), t, allowLabel)) return false;
    v += sign * t;
    if (j >= str.size()) return true;
    sign = str[j] == '-' ? -1 : 1;
    i = j + 1;
  }
}

bool emitBytes(Ctx &c, const void *src, uint32_t n) {
  uint32_t &pc = c.inText ? c.textPc : c.dataPc;
  const uint32_t limit = c.inText ? DATA_BASE : c.memSize;
  if (pc + n > limit) return fail(c, c.inText ? "code too large (max %u bytes)" : "data too large (max %u bytes)", limit);
  if (c.pass == 2) memcpy(c.mem + pc, src, n);  // memory is little-endian, like the hosts
  pc += n;
  return true;
}

bool emit(Ctx &c, uint32_t word) {
  if (!c.inText) return fail(c, "instruction outside .text");
  return emitBytes(c, &word, 4);
}

uint32_t rType(int rs, int rt, int rd, int sh, int funct) {
  return (uint32_t)rs << 21 | (uint32_t)rt << 16 | (uint32_t)rd << 11 | (uint32_t)sh << 6 | funct;
}
uint32_t iType(int op, int rs, int rt, uint32_t imm) {
  return (uint32_t)op << 26 | (uint32_t)rs << 21 | (uint32_t)rt << 16 | (imm & 0xFFFF);
}

bool branch(Ctx &c, int op, int rs, int rt, const std::string &label) {
  int64_t target;
  if (!parseValue(c, label, target, true)) return false;
  const int64_t off = (target - (int64_t)(c.textPc + 4)) / 4;
  if (c.pass == 2 && ((target & 3) || off < -32768 || off > 32767))
    return fail(c, "branch target '%s' out of range", label.c_str());
  return emit(c, iType(op, rs, rt, (uint32_t)off));
}

bool wantArgs(Ctx &c, const std::vector<std::string> &a, size_t n, const char *usage) {
  if (a.size() == n) return true;
  return fail(c, "expected: %s", usage);
}

// `offset(reg)`, `(reg)` or `offset` (base $zero).
bool parseMem(Ctx &c, const std::string &s, int &base, int64_t &off) {
  const size_t open = s.find('(');
  base = 0;
  off = 0;
  if (open == std::string::npos) return parseValue(c, s, off, false);
  const size_t close = s.find(')', open);
  if (close == std::string::npos) return fail(c, "missing ')' in '%s'", s.c_str());
  if (!parseReg(c, trim(s.substr(open + 1, close - open - 1)), base)) return false;
  const std::string o = trim(s.substr(0, open));
  return o.empty() || parseValue(c, o, off, false);
}

bool checkS16(Ctx &c, int64_t v) {
  if (v >= -32768 && v <= 32767) return true;
  return fail(c, "immediate %lld does not fit in 16 signed bits", (long long)v);
}
bool checkU16(Ctx &c, int64_t v) {
  if (v >= 0 && v <= 0xFFFF) return true;
  return fail(c, "immediate %lld does not fit in 16 unsigned bits", (long long)v);
}

bool pseudo(Ctx &c, const std::string &m, const std::vector<std::string> &a, bool &handled) {
  handled = true;
  int rd, rs, rt;
  if (m == "nop") return wantArgs(c, a, 0, "nop") && emit(c, 0);
  if (m == "move" || m == "not" || m == "neg") {
    if (!wantArgs(c, a, 2, "op rd, rs") || !parseReg(c, a[0], rd) || !parseReg(c, a[1], rs)) return false;
    if (m == "move") return emit(c, rType(rs, 0, rd, 0, 0x21));  // addu rd, rs, $zero
    if (m == "not") return emit(c, rType(rs, 0, rd, 0, 0x27));   // nor  rd, rs, $zero
    return emit(c, rType(0, rs, rd, 0, 0x22));                   // sub  rd, $zero, rs
  }
  if (m == "li") {
    int64_t v;
    if (!wantArgs(c, a, 2, "li rt, imm") || !parseReg(c, a[0], rt) || !parseValue(c, a[1], v, false)) return false;
    if (v < INT32_MIN || v > UINT32_MAX) return fail(c, "li value out of 32-bit range");
    if (v >= -32768 && v <= 32767) return emit(c, iType(0x09, 0, rt, (uint32_t)v));  // addiu
    if (v >= 0 && v <= 0xFFFF) return emit(c, iType(0x0D, 0, rt, (uint32_t)v));      // ori
    const uint32_t u = (uint32_t)v;
    return emit(c, iType(0x0F, 0, rt, u >> 16)) && emit(c, iType(0x0D, rt, rt, u));
  }
  if (m == "la") {
    int64_t v;
    if (!wantArgs(c, a, 2, "la rt, label") || !parseReg(c, a[0], rt) || !parseValue(c, a[1], v, true)) return false;
    const uint32_t u = (uint32_t)v;
    return emit(c, iType(0x0F, 0, rt, u >> 16)) && emit(c, iType(0x0D, rt, rt, u));  // always 2 words
  }
  if (m == "b") return wantArgs(c, a, 1, "b label") && branch(c, 0x04, 0, 0, a[0]);
  if (m == "beqz" || m == "bnez") {
    if (!wantArgs(c, a, 2, "op rs, label") || !parseReg(c, a[0], rs)) return false;
    return branch(c, m == "beqz" ? 0x04 : 0x05, rs, 0, a[1]);
  }
  if (m == "blt" || m == "bge" || m == "bgt" || m == "ble") {
    if (!wantArgs(c, a, 3, "op rs, rt, label") || !parseReg(c, a[0], rs) || !parseReg(c, a[1], rt)) return false;
    const bool swap = m == "bgt" || m == "ble";        // a > b  <=>  b < a
    const bool onSet = m == "blt" || m == "bgt";       // branch when slt gave 1
    if (!emit(c, rType(swap ? rt : rs, swap ? rs : rt, AT, 0, 0x2A))) return false;
    return branch(c, onSet ? 0x05 : 0x04, AT, 0, a[2]);
  }
  handled = false;
  return true;
}

bool instruction(Ctx &c, const std::string &m, const std::vector<std::string> &a) {
  bool handled;
  const bool ok = pseudo(c, m, a, handled);
  if (handled) return ok;

  const Op *op = nullptr;
  for (const Op &o : kOps)
    if (m == o.name) op = &o;
  if (!op) return fail(c, "unknown instruction '%s'", m.c_str());

  int rd = 0, rs = 0, rt = 0;
  int64_t v = 0;
  switch (op->fmt) {
    case R3:
    case SP2:
      if (!wantArgs(c, a, 3, "op rd, rs, rt") || !parseReg(c, a[0], rd) || !parseReg(c, a[1], rs) ||
          !parseReg(c, a[2], rt))
        return false;
      return emit(c, (uint32_t)op->opcode << 26 | rType(rs, rt, rd, 0, op->funct));
    case R3V:
      if (!wantArgs(c, a, 3, "op rd, rt, rs") || !parseReg(c, a[0], rd) || !parseReg(c, a[1], rt) ||
          !parseReg(c, a[2], rs))
        return false;
      return emit(c, rType(rs, rt, rd, 0, op->funct));
    case SHIFT:
      if (!wantArgs(c, a, 3, "op rd, rt, shamt") || !parseReg(c, a[0], rd) || !parseReg(c, a[1], rt) ||
          !parseValue(c, a[2], v, false))
        return false;
      if (v < 0 || v > 31) return fail(c, "shift amount must be 0-31");
      return emit(c, rType(0, rt, rd, (int)v, op->funct));
    case JR:
      return wantArgs(c, a, 1, "jr rs") && parseReg(c, a[0], rs) && emit(c, rType(rs, 0, 0, 0, op->funct));
    case JALR:
      rd = 31;
      if (a.size() == 1) {
        if (!parseReg(c, a[0], rs)) return false;
      } else if (!wantArgs(c, a, 2, "jalr rs | jalr rd, rs") || !parseReg(c, a[0], rd) || !parseReg(c, a[1], rs)) {
        return false;
      }
      return emit(c, rType(rs, 0, rd, 0, op->funct));
    case MULDIV:
      if (!wantArgs(c, a, 2, "op rs, rt") || !parseReg(c, a[0], rs) || !parseReg(c, a[1], rt)) return false;
      return emit(c, rType(rs, rt, 0, 0, op->funct));
    case MF:
      return wantArgs(c, a, 1, "op rd") && parseReg(c, a[0], rd) && emit(c, rType(0, 0, rd, 0, op->funct));
    case MT:
      return wantArgs(c, a, 1, "op rs") && parseReg(c, a[0], rs) && emit(c, rType(rs, 0, 0, 0, op->funct));
    case NOARG:
      return wantArgs(c, a, 0, "no operands") && emit(c, op->funct);
    case IMM_S:
    case IMM_U:
      if (!wantArgs(c, a, 3, "op rt, rs, imm") || !parseReg(c, a[0], rt) || !parseReg(c, a[1], rs) ||
          !parseValue(c, a[2], v, false))
        return false;
      if (!(op->fmt == IMM_S ? checkS16(c, v) : checkU16(c, v))) return false;
      return emit(c, iType(op->opcode, rs, rt, (uint32_t)v));
    case LUI:
      if (!wantArgs(c, a, 2, "lui rt, imm") || !parseReg(c, a[0], rt) || !parseValue(c, a[1], v, false) ||
          !checkU16(c, v))
        return false;
      return emit(c, iType(op->opcode, 0, rt, (uint32_t)v));
    case BR2:
      if (!wantArgs(c, a, 3, "op rs, rt, label") || !parseReg(c, a[0], rs) || !parseReg(c, a[1], rt)) return false;
      return branch(c, op->opcode, rs, rt, a[2]);
    case BR1:
      if (!wantArgs(c, a, 2, "op rs, label") || !parseReg(c, a[0], rs)) return false;
      return branch(c, op->opcode, rs, op->funct, a[1]);
    case MEM:
      if (!wantArgs(c, a, 2, "op rt, offset(rs)") || !parseReg(c, a[0], rt) || !parseMem(c, a[1], rs, v) ||
          !checkS16(c, v))
        return false;
      return emit(c, iType(op->opcode, rs, rt, (uint32_t)v));
    case JUMP: {
      if (!wantArgs(c, a, 1, "op label") || !parseValue(c, a[0], v, true)) return false;
      if (c.pass == 2 && ((v & 3) || ((uint32_t)v & 0xF0000000) != ((c.textPc + 4) & 0xF0000000)))
        return fail(c, "jump target out of range");
      return emit(c, (uint32_t)op->opcode << 26 | (((uint32_t)v >> 2) & 0x03FFFFFF));
    }
  }
  return fail(c, "internal error");
}

void align(Ctx &c, uint32_t to) {
  uint32_t &pc = c.inText ? c.textPc : c.dataPc;
  pc = (pc + to - 1) & ~(to - 1);
}

bool directive(Ctx &c, const std::string &d, const std::string &rest, const std::vector<std::string> &a) {
  if (d == ".text" || d == ".data") {
    c.inText = d == ".text";
    return true;
  }
  if (d == ".file") {  // ".file name": the following line is line 1 of that file
    c.file = trim(rest);
    c.line = 0;
    return true;
  }
  if (d == ".globl" || d == ".global" || d == ".ent" || d == ".end") return true;
  if (d == ".eqv") {
    // ".eqv NAME value": separated by whitespace, not a comma.
    const std::string r = trim(rest);
    size_t sp = 0;
    while (sp < r.size() && !isspace((unsigned char)r[sp])) sp++;
    const std::string name = r.substr(0, sp);
    if (!isIdent(name)) return fail(c, "expected: .eqv NAME value");
    if (c.pass == 2) return true;
    if (find(c.eqv, name)) return fail(c, "'%s' defined twice", name.c_str());
    int64_t v;
    if (!parseValue(c, r.substr(sp), v, false)) return false;
    c.eqv.push_back({name, (uint32_t)v});
    return true;
  }
  if (d == ".hex") {  // ".hex 7F00A5": packed bytes (tools/embed_asm.py writes these)
    const std::string h = trim(rest);
    if (h.empty() || h.size() % 2) return fail(c, ".hex needs an even number of hex digits");
    for (size_t i = 0; i < h.size(); i += 2) {
      if (!isxdigit((unsigned char)h[i]) || !isxdigit((unsigned char)h[i + 1])) return fail(c, "bad .hex digit");
      const uint8_t b = (uint8_t)strtoul(h.substr(i, 2).c_str(), nullptr, 16);
      if (!emitBytes(c, &b, 1)) return false;
    }
    return true;
  }
  if (d == ".word" || d == ".half" || d == ".byte") {
    const uint32_t size = d == ".word" ? 4 : d == ".half" ? 2 : 1;
    if (a.empty()) return fail(c, "%s needs at least one value", d.c_str());
    for (const std::string &s : a) {
      int64_t v;
      if (!parseValue(c, s, v, size == 4)) return false;
      const uint32_t u = (uint32_t)v;
      if (!emitBytes(c, &u, size)) return false;
    }
    return true;
  }
  if (d == ".space" || d == ".align") {
    int64_t v;
    if (!wantArgs(c, a, 1, "directive n") || !parseValue(c, a[0], v, false)) return false;
    if (d == ".align") {
      if (v < 0 || v > 12) return fail(c, ".align takes 0-12");
      align(c, 1u << v);
      return true;
    }
    if (v < 0) return fail(c, ".space needs a positive size");
    static const uint8_t zero[16] = {0};
    for (int64_t left = v; left > 0; left -= 16)
      if (!emitBytes(c, zero, left > 16 ? 16 : (uint32_t)left)) return false;
    return true;
  }
  return fail(c, "unsupported directive '%s'", d.c_str());
}

bool assembleLine(Ctx &c, std::string s) {
  // Strip the comment (a '#' inside a 'c' literal does not count).
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\'' && i + 2 < s.size()) i += 2;
    else if (s[i] == '#') {
      s.resize(i);
      break;
    }
  }
  s = trim(s);

  // Leading "label:" (possibly several).
  std::vector<std::string> labels;
  while (true) {
    const size_t colon = s.find(':');
    if (colon == std::string::npos || !isIdent(trim(s.substr(0, colon)))) break;
    labels.push_back(trim(s.substr(0, colon)));
    s = trim(s.substr(colon + 1));
  }

  std::string mnemonic, rest;
  {
    size_t sp = 0;
    while (sp < s.size() && !isspace((unsigned char)s[sp])) sp++;
    mnemonic = s.substr(0, sp);
    rest = s.substr(sp);
  }
  for (char &ch : mnemonic) ch = (char)tolower((unsigned char)ch);

  std::vector<std::string> args;
  if (!trim(rest).empty()) {
    size_t start = 0;
    for (size_t i = 0; i <= rest.size(); i++) {
      if (i == rest.size() || rest[i] == ',') {
        args.push_back(trim(rest.substr(start, i - start)));
        start = i + 1;
      } else if (rest[i] == '\'' && i + 2 < rest.size()) {
        i += 2;
      }
    }
  }

  // Data is aligned before its label is defined, so the label points at the aligned value.
  if (mnemonic == ".word") align(c, 4);
  if (mnemonic == ".half") align(c, 2);
  if (!c.inText && !mnemonic.empty() && mnemonic[0] != '.') return fail(c, "instruction outside .text");
  for (const std::string &l : labels) {
    if (c.pass == 2) continue;
    if (find(c.prog->labels, l) || find(c.eqv, l)) return fail(c, "'%s' defined twice", l.c_str());
    c.prog->labels.push_back({l, c.inText ? c.textPc : c.dataPc});
  }
  if (mnemonic.empty()) return true;
  if (mnemonic[0] == '.') return directive(c, mnemonic, rest, args);
  if (c.inText) align(c, 4);
  return instruction(c, mnemonic, args);
}

}  // namespace

bool assemble(const char *source, uint8_t *mem, uint32_t memSize, Program &out, char *err,
              size_t errLen) {
  out = Program();
  if (errLen) err[0] = 0;
  memset(mem, 0, memSize);
  Ctx c;
  c.mem = mem;
  c.memSize = memSize;
  c.prog = &out;
  c.err = err;
  c.errLen = errLen;
  for (c.pass = 1; c.pass <= 2; c.pass++) {
    c.inText = true;
    c.textPc = TEXT_BASE;
    c.dataPc = DATA_BASE;
    c.line = 0;
    c.file.clear();
    const char *p = source;
    while (*p) {
      const char *nl = strchr(p, '\n');
      const size_t n = nl ? (size_t)(nl - p) : strlen(p);
      c.line++;
      if (!assembleLine(c, std::string(p, n))) return false;
      p += n + (nl ? 1 : 0);
    }
  }
  out.textEnd = c.textPc;
  out.dataEnd = c.dataPc;
  return true;
}

bool findLabel(const Program &prog, const char *name, uint32_t &addr) {
  for (const Symbol &s : prog.labels) {
    if (s.name == name) {
      addr = s.value;
      return true;
    }
  }
  return false;
}

}  // namespace Mips
