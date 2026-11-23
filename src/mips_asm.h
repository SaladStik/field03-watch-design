#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

// Two-pass MIPS32 assembler: turns assembly text (MARS-style syntax) into machine code in a
// memory image the emulator in mips_vm.h runs. Runs on the ESP32 at boot and on the desktop.
//
// Supported:
//   - Real instructions: add addu sub subu and or xor nor slt sltu sllv srlv srav mul
//     sll srl sra jr jalr mult multu div divu mfhi mflo mthi mtlo syscall break
//     addi addiu slti sltiu andi ori xori lui beq bne blez bgtz bltz bgez
//     lb lbu lh lhu lw sb sh sw j jal
//   - Pseudo-instructions: nop move li la b beqz bnez blt bgt ble bge not neg
//     (blt/bgt/ble/bge use $at, like MARS)
//   - Directives: .text .data .globl .eqv .word .half .byte .space .align, and .file NAME
//     (restarts line numbering so errors read "NAME:line"; the build inserts it per .asm file),
//     and .hex DIGITS (packed bytes: the build packs generated .byte tables this way)
//   - Registers by name ($t0, $sp...) or number ($8), labels, '#' comments,
//     immediates in decimal, hex (0x..), 'c' character, or a .eqv name, plus "NAME+n" / "NAME-n".
// Not supported: delay slots (none are assumed, same as MARS's default), floating point,
// strings (.ascii/.asciiz), macros.
namespace Mips {

struct Symbol {
  std::string name;
  uint32_t value;
};

struct Program {
  std::vector<Symbol> labels;  // label -> address
  uint32_t textEnd = 0;        // first unused byte after the code
  uint32_t dataEnd = 0;        // first unused byte after the data segment
};

// Where the two segments start in the emulator's memory.
constexpr uint32_t TEXT_BASE = 0x0000;
constexpr uint32_t DATA_BASE = 0x2000;  // so code may be at most 2048 instructions

// Assembles `source` into `mem` (little-endian, `memSize` bytes). On failure returns false and
// writes "file:line: reason" (or "line N: reason") into `err`.
bool assemble(const char *source, uint8_t *mem, uint32_t memSize, Program &out, char *err,
              size_t errLen);

// Address of `name` in `prog`, or false if there is no such label.
bool findLabel(const Program &prog, const char *name, uint32_t &addr);

}  // namespace Mips
