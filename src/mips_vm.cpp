#include "mips_vm.h"

#include <Arduino.h>
#include <string.h>

#include "mips_program.h"

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__,
              "put()/get() copy host arrays as-is: the host must be little-endian like the emulator");

namespace Mips {

namespace {

uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
void wr32(uint8_t *p, uint32_t v) {
  p[0] = v;
  p[1] = v >> 8;
  p[2] = v >> 16;
  p[3] = v >> 24;
}

}  // namespace

const char *faultName(Fault f) {
  switch (f) {
    case Fault::None: return "none";
    case Fault::BadAddress: return "bad address";
    case Fault::Unaligned: return "unaligned access";
    case Fault::BadInstruction: return "bad instruction";
    case Fault::Overflow: return "arithmetic overflow";
    case Fault::StepLimit: return "step limit (infinite loop?)";
  }
  return "?";
}

Fault run(Cpu &c) {
  uint32_t *R = c.reg;
  c.steps = 0;
  while (c.pc != RETURN_ADDR) {
    const uint32_t pc = c.pc;
    c.faultPc = pc;
    if (++c.steps > MAX_STEPS) return Fault::StepLimit;
    if (pc & 3) return Fault::Unaligned;
    if (pc >= DATA_BASE) return Fault::BadAddress;  // only .text is executable

    const uint32_t ins = rd32(c.mem + pc);
    const uint32_t op = ins >> 26, rs = (ins >> 21) & 31, rt = (ins >> 16) & 31;
    const uint32_t rd = (ins >> 11) & 31, sh = (ins >> 6) & 31, fn = ins & 63;
    const uint32_t imm = ins & 0xFFFF;
    const int32_t simm = (int16_t)imm;
    const uint32_t S = R[rs], T = R[rt];
    const uint32_t branchTo = pc + 4 + (uint32_t)(simm * 4);
    uint32_t next = pc + 4;

    switch (op) {
      case 0x00:  // SPECIAL
        switch (fn) {
          case 0x00: R[rd] = T << sh; break;                          // sll
          case 0x02: R[rd] = T >> sh; break;                          // srl
          case 0x03: R[rd] = (uint32_t)((int32_t)T >> sh); break;     // sra
          case 0x04: R[rd] = T << (S & 31); break;                    // sllv
          case 0x06: R[rd] = T >> (S & 31); break;                    // srlv
          case 0x07: R[rd] = (uint32_t)((int32_t)T >> (S & 31)); break;  // srav
          case 0x08: next = S; break;                                 // jr
          case 0x09: R[rd] = pc + 4; next = S; break;                 // jalr (S read first)
          case 0x10: R[rd] = c.hi; break;                             // mfhi
          case 0x11: c.hi = S; break;                                 // mthi
          case 0x12: R[rd] = c.lo; break;                             // mflo
          case 0x13: c.lo = S; break;                                 // mtlo
          case 0x18: {                                                // mult
            const int64_t p = (int64_t)(int32_t)S * (int32_t)T;
            c.hi = (uint32_t)((uint64_t)p >> 32);
            c.lo = (uint32_t)p;
            break;
          }
          case 0x19: {                                                // multu
            const uint64_t p = (uint64_t)S * T;
            c.hi = (uint32_t)(p >> 32);
            c.lo = (uint32_t)p;
            break;
          }
          case 0x1A:                                                  // div (by 0: unpredictable, left as is)
            if (T == 0) break;
            if (S == 0x80000000u && T == 0xFFFFFFFFu) {
              c.lo = S;
              c.hi = 0;
            } else {
              c.lo = (uint32_t)((int32_t)S / (int32_t)T);
              c.hi = (uint32_t)((int32_t)S % (int32_t)T);
            }
            break;
          case 0x1B:                                                  // divu
            if (T == 0) break;
            c.lo = S / T;
            c.hi = S % T;
            break;
          case 0x20: {                                                // add (traps on overflow)
            const int64_t r = (int64_t)(int32_t)S + (int32_t)T;
            if (r != (int32_t)r) return Fault::Overflow;
            R[rd] = (uint32_t)r;
            break;
          }
          case 0x21: R[rd] = S + T; break;                            // addu
          case 0x22: {                                                // sub (traps on overflow)
            const int64_t r = (int64_t)(int32_t)S - (int32_t)T;
            if (r != (int32_t)r) return Fault::Overflow;
            R[rd] = (uint32_t)r;
            break;
          }
          case 0x23: R[rd] = S - T; break;                            // subu
          case 0x24: R[rd] = S & T; break;                            // and
          case 0x25: R[rd] = S | T; break;                            // or
          case 0x26: R[rd] = S ^ T; break;                            // xor
          case 0x27: R[rd] = ~(S | T); break;                         // nor
          case 0x2A: R[rd] = (int32_t)S < (int32_t)T; break;          // slt
          case 0x2B: R[rd] = S < T; break;                            // sltu
          default: return Fault::BadInstruction;                      // incl. syscall/break
        }
        break;
      case 0x01:  // REGIMM
        if (rt == 0) {
          if ((int32_t)S < 0) next = branchTo;                        // bltz
        } else if (rt == 1) {
          if ((int32_t)S >= 0) next = branchTo;                       // bgez
        } else {
          return Fault::BadInstruction;
        }
        break;
      case 0x02: next = ((pc + 4) & 0xF0000000) | (ins & 0x03FFFFFF) << 2; break;  // j
      case 0x03:                                                                  // jal
        R[31] = pc + 4;
        next = ((pc + 4) & 0xF0000000) | (ins & 0x03FFFFFF) << 2;
        break;
      case 0x04: if (S == T) next = branchTo; break;                  // beq
      case 0x05: if (S != T) next = branchTo; break;                  // bne
      case 0x06: if ((int32_t)S <= 0) next = branchTo; break;         // blez
      case 0x07: if ((int32_t)S > 0) next = branchTo; break;          // bgtz
      case 0x08: {                                                    // addi (traps on overflow)
        const int64_t r = (int64_t)(int32_t)S + simm;
        if (r != (int32_t)r) return Fault::Overflow;
        R[rt] = (uint32_t)r;
        break;
      }
      case 0x09: R[rt] = S + (uint32_t)simm; break;                   // addiu
      case 0x0A: R[rt] = (int32_t)S < simm; break;                    // slti
      case 0x0B: R[rt] = S < (uint32_t)simm; break;                   // sltiu
      case 0x0C: R[rt] = S & imm; break;                              // andi
      case 0x0D: R[rt] = S | imm; break;                              // ori
      case 0x0E: R[rt] = S ^ imm; break;                              // xori
      case 0x0F: R[rt] = imm << 16; break;                            // lui
      case 0x1C:                                                      // SPECIAL2
        if (fn != 0x02) return Fault::BadInstruction;
        R[rd] = (uint32_t)((int64_t)(int32_t)S * (int32_t)T);         // mul
        break;
      case 0x20: case 0x21: case 0x23: case 0x24: case 0x25:          // loads
      case 0x28: case 0x29: case 0x2B: {                              // stores
        const uint32_t size = (op & 3) == 0 ? 1 : (op & 3) == 1 ? 2 : 4;
        const uint32_t addr = S + (uint32_t)simm;
        if (addr > VM_MEM_SIZE - size) return Fault::BadAddress;
        if (addr & (size - 1)) return Fault::Unaligned;
        uint8_t *m = c.mem + addr;
        switch (op) {
          case 0x20: R[rt] = (uint32_t)(int8_t)m[0]; break;                   // lb
          case 0x21: R[rt] = (uint32_t)(int16_t)(m[0] | m[1] << 8); break;    // lh
          case 0x23: R[rt] = rd32(m); break;                                  // lw
          case 0x24: R[rt] = m[0]; break;                                     // lbu
          case 0x25: R[rt] = m[0] | m[1] << 8; break;                         // lhu
          case 0x28: m[0] = T; break;                                         // sb
          case 0x29: m[0] = T; m[1] = T >> 8; break;                          // sh
          case 0x2B: wr32(m, T); break;                                       // sw
        }
        break;
      }
      default: return Fault::BadInstruction;
    }
    R[0] = 0;
    c.pc = next;
  }
  return Fault::None;
}

namespace {

Cpu gCpu;
Program gProg;
enum class State : uint8_t { Unloaded, Ok, Failed } gState = State::Unloaded;
uint32_t gScratchBase = 0;  // first byte after .data
uint32_t gScratch = 0;      // next free scratch byte
constexpr uint32_t SCRATCH_END = VM_MEM_SIZE - STACK_SIZE;

}  // namespace

bool ready() {
  if (gState != State::Unloaded) return gState == State::Ok;
  const std::string src = programSource();
  char err[96];
  if (!assemble(src.c_str(), gCpu.mem, VM_MEM_SIZE, gProg, err, sizeof(err))) {
    Serial.printf("[mips] assembly failed: %s\n", err);
    gState = State::Failed;
    return false;
  }
  gScratchBase = gScratch = (gProg.dataEnd + 3) & ~3u;
  Serial.printf("[mips] program assembled: %u instructions, %u data bytes, %u scratch bytes\n",
                (unsigned)((gProg.textEnd - TEXT_BASE) / 4), (unsigned)(gProg.dataEnd - DATA_BASE),
                (unsigned)(SCRATCH_END - gScratchBase));
  gState = State::Ok;
  return true;
}

uint32_t reserve(size_t n) {
  if (!ready() || n > SCRATCH_END - gScratch) return 0;
  const uint32_t addr = gScratch;
  memset(gCpu.mem + addr, 0, n);
  gScratch = (uint32_t)((addr + n + 3) & ~(size_t)3);
  return addr;
}

uint32_t put(const void *src, size_t n) {
  const uint32_t addr = reserve(n);
  if (addr) memcpy(gCpu.mem + addr, src, n);
  return addr;
}

void get(uint32_t addr, void *dst, size_t n) {
  if (addr <= VM_MEM_SIZE && n <= VM_MEM_SIZE - addr) memcpy(dst, gCpu.mem + addr, n);
}

bool call(const char *label, std::initializer_list<uint32_t> args, uint32_t &result) {
  uint32_t entry;
  if (!ready()) return false;
  gScratch = gScratchBase;  // inputs already copied; outputs stay readable until the next put()
  if (!findLabel(gProg, label, entry) || args.size() > 8) {
    Serial.printf("[mips] cannot call '%s'\n", label);
    return false;
  }
  memset(gCpu.reg, 0, sizeof(gCpu.reg));
  gCpu.hi = gCpu.lo = 0;
  const uint32_t sp = VM_MEM_SIZE - 64;  // 16-byte home area + room for args 5-8, 8-aligned
  size_t i = 0;
  for (uint32_t a : args) {
    if (i < 4) gCpu.reg[4 + i] = a;
    else wr32(gCpu.mem + sp + 16 + 4 * (i - 4), a);
    i++;
  }
  gCpu.reg[29] = sp;
  gCpu.reg[31] = RETURN_ADDR;
  gCpu.pc = entry;
  const Fault f = run(gCpu);
  if (f != Fault::None) {
    Serial.printf("[mips] %s faulted: %s at pc=0x%04X after %u steps\n", label, faultName(f),
                  (unsigned)gCpu.faultPc, (unsigned)gCpu.steps);
    return false;
  }
  result = gCpu.reg[2];
  return true;
}

bool addressOf(const char *label, uint32_t &addr) { return ready() && findLabel(gProg, label, addr); }

uint32_t lastSteps() { return gCpu.steps; }

}  // namespace Mips
