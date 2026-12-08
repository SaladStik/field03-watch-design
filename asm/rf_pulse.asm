# rf_pulse.asm - raw OOK pulse-train processing, MIPS32.
#
# Called from src/rf_pulse.cpp through the emulator (src/mips_vm.h); same conventions as
# rf_codec.asm. For MARS, paste these constants first:
#   .eqv RF_RAW_MIN_PULSES 20
#   .eqv RF_RAW_MIN_PULSE_US 80

        .text

# ---------------------------------------------------------------------------------------------
# size_t rf_pulse_build(edgeUs* $a0 (u32), level* $a1 (u8), edges $a2, out* $a3 (u16),
#                       outMax 16($sp))
# Turns edge time-stamps into mark/space durations starting at the first rising edge. Stops at
# a missed edge (two equal levels in a row). Durations clamp to 65535. Drops a trailing space so
# the train ends on a mark. Returns the number of durations written.
# ---------------------------------------------------------------------------------------------
rf_pulse_build:
        lw    $t9, 16($sp)            # outMax
        move  $t0, $zero              # start
        li    $t7, 1
pb_find:
        sltu  $t1, $t0, $a2
        beqz  $t1, pb_found           # start >= edges
        addu  $t2, $a1, $t0
        lbu   $t3, 0($t2)
        beq   $t3, $t7, pb_found      # level[start] == 1
        addiu $t0, $t0, 1
        b     pb_find
pb_found:
        addiu $t1, $t0, 1
        sltu  $t2, $t1, $a2
        beqz  $t2, pb_zero            # start + 1 >= edges: nothing usable

        move  $t5, $zero              # n; $t0 is i
        li    $t8, 65535
pb_loop:
        addiu $t1, $t0, 1
        sltu  $t2, $t1, $a2
        beqz  $t2, pb_trim            # i + 1 >= edges
        sltu  $t2, $t5, $t9
        beqz  $t2, pb_trim            # n >= outMax
        addu  $t2, $a1, $t0
        lbu   $t3, 0($t2)
        lbu   $t4, 1($t2)
        beq   $t3, $t4, pb_trim       # missed edge: the rest is unreliable

        sll   $t2, $t0, 2
        addu  $t2, $a0, $t2
        lw    $t3, 0($t2)
        lw    $t4, 4($t2)
        subu  $t3, $t4, $t3           # d = edgeUs[i+1] - edgeUs[i]
        sltu  $t6, $t8, $t3
        beqz  $t6, pb_store
        move  $t3, $t8                # clamp to 65535
pb_store:
        sll   $t2, $t5, 1
        addu  $t2, $a3, $t2
        sh    $t3, 0($t2)
        addiu $t5, $t5, 1
        addiu $t0, $t0, 1
        b     pb_loop
pb_trim:
        beqz  $t5, pb_ret
        andi  $t1, $t5, 1
        bnez  $t1, pb_ret
        addiu $t5, $t5, -1            # even count ends on a space: drop it
pb_ret:
        move  $v0, $t5
        jr    $ra
pb_zero:
        move  $v0, $zero
        jr    $ra

# ---------------------------------------------------------------------------------------------
# bool rf_pulse_plausible(d* $a0 (u16), count $a1)
# At least RF_RAW_MIN_PULSES durations, and at least 70% of them >= RF_RAW_MIN_PULSE_US.
# ---------------------------------------------------------------------------------------------
rf_pulse_plausible:
        sltiu $t0, $a1, RF_RAW_MIN_PULSES
        bnez  $t0, pp_no
        move  $t1, $zero              # i
        move  $t2, $zero              # good
pp_loop:
        beq   $t1, $a1, pp_check
        sll   $t3, $t1, 1
        addu  $t3, $a0, $t3
        lhu   $t4, 0($t3)
        sltiu $t5, $t4, RF_RAW_MIN_PULSE_US
        bnez  $t5, pp_next
        addiu $t2, $t2, 1
pp_next:
        addiu $t1, $t1, 1
        b     pp_loop
pp_check:
        li    $t3, 10
        mul   $t2, $t2, $t3           # good * 10
        li    $t3, 7
        mul   $t3, $a1, $t3           # count * 7
        sltu  $v0, $t2, $t3
        xori  $v0, $v0, 1             # good*10 >= count*7
        jr    $ra
pp_no:
        move  $v0, $zero
        jr    $ra

# ---------------------------------------------------------------------------------------------
# uint32 rf_pulse_total(d* $a0 (u16), count $a1): sum of all durations in microseconds.
# ---------------------------------------------------------------------------------------------
rf_pulse_total:
        move  $v0, $zero
        move  $t0, $zero
pt_loop:
        beq   $t0, $a1, pt_done
        sll   $t1, $t0, 1
        addu  $t1, $a0, $t1
        lhu   $t2, 0($t1)
        addu  $v0, $v0, $t2
        addiu $t0, $t0, 1
        b     pt_loop
pt_done:
        jr    $ra
