# whale.asm - the home screen whale's animation, MIPS32. The frames are data generated from
# the art (sprites_whale.asm, made by tools/make_sprites.py); this sequences them.
#
# Time is in ticks (the firmware passes millis() / WHALE_TICK_MS, 100 ms by default):
#   breathing  upper body 1 px lower for half of every 16 ticks (tail stays planted)
#   spout      the water drops play once every SPOUT_EVERY ticks
#   glint      a shine sweeps across his sunglasses once every GLINT_EVERY ticks

        .eqv BREATH_EVERY 16
        .eqv BREATH_HALF 8            # (the assembler has no * or /: keep this BREATH_EVERY / 2)
        .eqv SPOUT_EVERY 30
        .eqv GLINT_EVERY 47           # not a multiple of the others, so the beats drift apart

        .text

# ---------------------------------------------------------------------------------------------
# void whale_draw(x $a0, y $a1, tick $a2): the whale with his top-left canvas corner at (x, y).
# ---------------------------------------------------------------------------------------------
whale_draw:
        addiu $sp, $sp, -32
        sw    $ra, 28($sp)
        sw    $s0, 24($sp)
        sw    $s1, 20($sp)
        sw    $s2, 16($sp)
        sw    $s3, 12($sp)
        move  $s0, $a0                # x
        move  $s1, $a1                # y
        move  $s2, $a2                # tick

        # Breathing: frame 1 (upper body down 1 px) during the second half of each cycle.
        li    $t0, BREATH_EVERY
        divu  $s2, $t0
        mfhi  $t0
        sltiu $t1, $t0, BREATH_HALF
        xori  $s3, $t1, 1             # bob = 0 or 1
        move  $a0, $s0
        move  $a1, $s1
        la    $a2, whale_body
        li    $t0, WHALE_BODY_STRIDE
        mul   $t0, $t0, $s3
        addu  $a2, $a2, $t0
        li    $a3, 1
        jal   gfx_bitmap

        # Spout: frame (tick % SPOUT_EVERY) while that is < WHALE_SPOUT_FRAMES; rides the bob.
        li    $t0, SPOUT_EVERY
        divu  $s2, $t0
        mfhi  $t0
        sltiu $t1, $t0, WHALE_SPOUT_FRAMES
        beqz  $t1, wd_glint
        li    $t1, WHALE_SPOUT_STRIDE
        mul   $t0, $t0, $t1
        la    $a2, whale_spout
        addu  $a2, $a2, $t0
        addiu $a0, $s0, WHALE_SPOUT_X
        addiu $a1, $s1, WHALE_SPOUT_Y
        addu  $a1, $a1, $s3
        li    $a3, 1
        jal   gfx_bitmap

wd_glint:
        # Glint: frame (tick % GLINT_EVERY) while that is < WHALE_GLINT_FRAMES.
        li    $t0, GLINT_EVERY
        divu  $s2, $t0
        mfhi  $t0
        sltiu $t1, $t0, WHALE_GLINT_FRAMES
        beqz  $t1, wd_done
        li    $t1, WHALE_GLINT_STRIDE
        mul   $t0, $t0, $t1
        la    $a2, whale_glint
        addu  $a2, $a2, $t0
        addiu $a0, $s0, WHALE_GLINT_X
        addiu $a1, $s1, WHALE_GLINT_Y
        addu  $a1, $a1, $s3
        li    $a3, 1
        jal   gfx_bitmap
wd_done:
        lw    $ra, 28($sp)
        lw    $s0, 24($sp)
        lw    $s1, 20($sp)
        lw    $s2, 16($sp)
        lw    $s3, 12($sp)
        addiu $sp, $sp, 32
        jr    $ra
