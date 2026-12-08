# rf_codec.asm - RF packet frame format (encode / decode), MIPS32.
#
# Called from src/rf_codec.cpp through the emulator (src/mips_vm.h). Calling convention is
# standard O32: args in $a0-$a3 then 16($sp), 20($sp)...; result in $v0; return with jr $ra.
# The caller saves nothing, so use $t/$v registers freely (save $s registers if you use them).
#
# Constants (MAGIC, VERSION, HEADER_LEN, OVERHEAD, RF_MAX_PACKET, ...) are .eqv lines the
# firmware generates from config.h / rf_codec.h. To run this file in MARS, paste these first:
#   .eqv MAGIC 0xA5
#   .eqv VERSION 1
#   .eqv HEADER_LEN 5
#   .eqv OVERHEAD 6
#   .eqv RF_MAX_PACKET 60

        .text

# ---------------------------------------------------------------------------------------------
# size_t rf_encode(type $a0, seq $a1, payload* $a2, len $a3, out* 16($sp), outMax 20($sp))
# Builds  MAGIC VERSION type seq len payload... checksum  into out. The checksum is the 8-bit
# two's complement of the sum of every other byte. Returns the byte count, or 0 if it won't fit.
# ---------------------------------------------------------------------------------------------
rf_encode:
        lw    $t8, 16($sp)            # out
        lw    $t9, 20($sp)            # outMax
        addiu $t0, $a3, OVERHEAD      # total = len + header + checksum
        sltu  $t1, $t9, $t0
        bnez  $t1, enc_fail           # total > outMax
        li    $t1, RF_MAX_PACKET
        sltu  $t1, $t1, $t0
        bnez  $t1, enc_fail           # total > RF_MAX_PACKET

        li    $t1, MAGIC
        sb    $t1, 0($t8)
        li    $t1, VERSION
        sb    $t1, 1($t8)
        sb    $a0, 2($t8)
        sb    $a1, 3($t8)
        sb    $a3, 4($t8)

        move  $t2, $zero              # i = 0: copy the payload after the header
enc_copy:
        beq   $t2, $a3, enc_sum
        addu  $t3, $a2, $t2
        lbu   $t4, 0($t3)
        addu  $t3, $t8, $t2
        sb    $t4, HEADER_LEN($t3)
        addiu $t2, $t2, 1
        b     enc_copy

enc_sum:
        addiu $t5, $t0, -1            # sum bytes [0, total-1)
        move  $t2, $zero
        move  $t6, $zero
enc_sum_loop:
        beq   $t2, $t5, enc_done
        addu  $t3, $t8, $t2
        lbu   $t4, 0($t3)
        addu  $t6, $t6, $t4
        addiu $t2, $t2, 1
        b     enc_sum_loop
enc_done:
        subu  $t6, $zero, $t6         # 0 - sum; sb keeps the low 8 bits
        addu  $t3, $t8, $t5
        sb    $t6, 0($t3)
        move  $v0, $t0
        jr    $ra
enc_fail:
        move  $v0, $zero
        jr    $ra

# ---------------------------------------------------------------------------------------------
# bool rf_decode(data* $a0, len $a1, frame* $a2)
# Validates a frame (magic, version, exact length, checksum). On success writes
#   frame[0]=type frame[1]=seq frame[2]=payload length frame[3..]=payload  and returns 1.
# ---------------------------------------------------------------------------------------------
rf_decode:
        sltiu $t0, $a1, OVERHEAD
        bnez  $t0, dec_fail           # too short for header + checksum
        lbu   $t0, 0($a0)
        li    $t1, MAGIC
        bne   $t0, $t1, dec_fail
        lbu   $t0, 1($a0)
        li    $t1, VERSION
        bne   $t0, $t1, dec_fail
        lbu   $t2, 4($a0)             # n = payload length
        addiu $t0, $t2, OVERHEAD
        bne   $t0, $a1, dec_fail      # len must be exactly OVERHEAD + n
        li    $t1, RF_MAX_PACKET
        sltu  $t1, $t1, $t2
        bnez  $t1, dec_fail           # n > RF_MAX_PACKET

        move  $t3, $zero              # i
        move  $t4, $zero              # sum of all bytes, checksum included
dec_sum:
        beq   $t3, $a1, dec_check
        addu  $t5, $a0, $t3
        lbu   $t5, 0($t5)
        addu  $t4, $t4, $t5
        addiu $t3, $t3, 1
        b     dec_sum
dec_check:
        andi  $t4, $t4, 0xFF
        bnez  $t4, dec_fail           # must be 0 mod 256

        lbu   $t0, 2($a0)
        sb    $t0, 0($a2)             # type
        lbu   $t0, 3($a0)
        sb    $t0, 1($a2)             # seq
        sb    $t2, 2($a2)             # len
        move  $t3, $zero
dec_copy:
        beq   $t3, $t2, dec_ok
        addu  $t5, $a0, $t3
        lbu   $t5, HEADER_LEN($t5)
        addu  $t6, $a2, $t3
        sb    $t5, 3($t6)
        addiu $t3, $t3, 1
        b     dec_copy
dec_ok:
        li    $v0, 1
        jr    $ra
dec_fail:
        move  $v0, $zero
        jr    $ra
