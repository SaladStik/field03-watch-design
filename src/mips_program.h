#pragma once
#include <stdio.h>

#include <string>

#include "config.h"
#include "mips_program_gen.h"  // asm/*.asm, embedded by tools/embed_asm.py at build time
#include "rf_codec.h"

// The program the emulator runs: every file in asm/ (font.asm, gfx.asm, rf_codec.asm, rf_pulse.asm), after a
// generated block of .eqv constants taken from config.h / rf_codec.h so the C++ and the
// assembly can't disagree. `.file` markers make assembler errors name the .asm file and line.
namespace Mips {

inline std::string programSource() {
  char eqv[320];
  snprintf(eqv, sizeof(eqv),
           ".file <constants>\n"
           ".eqv MAGIC %u\n.eqv VERSION %u\n.eqv HEADER_LEN %u\n.eqv OVERHEAD %u\n"
           ".eqv RF_MAX_PACKET %u\n.eqv RF_RAW_MIN_PULSES %u\n.eqv RF_RAW_MIN_PULSE_US %u\n"
           ".eqv OLED_W %d\n.eqv OLED_H %d\n",
           RfCodec::MAGIC, RfCodec::VERSION, (unsigned)RfCodec::HEADER_LEN,
           (unsigned)RfCodec::OVERHEAD, RF_MAX_PACKET, RF_RAW_MIN_PULSES, RF_RAW_MIN_PULSE_US,
           OLED_WIDTH, OLED_HEIGHT);
  std::string src = eqv;
  for (const AsmFile &f : kAsmFiles) {
    src += ".text\n.file ";  // each file starts in .text, as it would in MARS
    src += f.name;
    src += "\n";
    src += f.text;
    src += "\n";
  }
  return src;
}

}  // namespace Mips
