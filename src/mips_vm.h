#pragma once
#include <stddef.h>
#include <stdint.h>

#include <initializer_list>

#include "mips_asm.h"

// MIPS32 emulator (integer instructions, no delay slots, little-endian) plus the glue the
// firmware uses to call routines written in MIPS assembly.
//
// The program (mips_program.h) is assembled into the emulator's memory on first use. A C++
// caller copies its input buffers into emulator memory with put()/reserve(), then call()s a
// label with up to 8 word arguments using the standard O32 convention ($a0-$a3, then the stack
// at 16($sp)...); the routine returns in $v0 with `jr $ra`.
//
// Memory map (VM_MEM_SIZE bytes):
//   0x0000 code (.text)    0x2000 .data, then scratch buffers    top: stack (grows down)
namespace Mips {

constexpr uint32_t VM_MEM_SIZE = 24 * 1024;
constexpr uint32_t STACK_SIZE = 1024;
constexpr uint32_t RETURN_ADDR = 0xFFFFFFF0;  // $ra on entry: jumping here ends the call
constexpr uint32_t MAX_STEPS = 2000000;        // runaway-loop guard (~0.1-0.2 s on the ESP32)

enum class Fault : uint8_t {
  None,
  BadAddress,      // load/store/fetch outside memory, or fetch outside .text
  Unaligned,       // lw/sw/lh/sh/fetch on a misaligned address
  BadInstruction,  // unknown opcode (also syscall/break: there is no OS here)
  Overflow,        // add/addi/sub signed overflow trap
  StepLimit,       // ran more than MAX_STEPS instructions
};

const char *faultName(Fault f);

struct Cpu {
  uint32_t reg[32];
  uint32_t hi, lo, pc;
  uint8_t mem[VM_MEM_SIZE];
  uint32_t steps;       // instructions executed by the last run
  uint32_t faultPc;     // address of the faulting instruction
};

// Runs from cpu.pc until it reaches RETURN_ADDR or faults. Exposed for tests.
Fault run(Cpu &cpu);

// Assembles the built-in program on first call (logs any error to Serial). False if unusable.
bool ready();

// Copies `n` bytes into scratch memory; returns its emulator address, or 0 if scratch is full.
uint32_t put(const void *src, size_t n);
// Reserves `n` zeroed bytes of scratch; returns its emulator address, or 0 if scratch is full.
uint32_t reserve(size_t n);
// Copies `n` bytes out of emulator memory.
void get(uint32_t addr, void *dst, size_t n);

// Calls routine `label`. Scratch is released afterwards (its contents stay readable with get()
// until the next put()/reserve()). False, logging the reason, if the label is missing or the
// routine faulted.
bool call(const char *label, std::initializer_list<uint32_t> args, uint32_t &result);

// Address of a label (code or .data) in emulator memory. False if missing or not assembled.
bool addressOf(const char *label, uint32_t &addr);

// Instructions executed by the most recent call() (for logs and timing).
uint32_t lastSteps();

}  // namespace Mips
