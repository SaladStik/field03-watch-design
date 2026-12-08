# gfx.asm - OLED drawing, MIPS32. Everything on the screen is drawn by these routines into
# `framebuffer`; the C++ side (src/mips_gfx.cpp) only ships the finished buffer to the panel.
#
# framebuffer uses the SSD1306's own memory layout so it can be sent as-is: OLED_H/8 "pages"
# of OLED_W bytes; pixel (x, y) is bit (y % 8) of byte  x + (y / 8) * OLED_W.
#
# Colours: 0 = off, 1 = on, 2 = invert.  Anything outside the screen is clipped.
# Calling convention: O32 (args $a0-$a3, 5th arg at 16($sp), result in $v0). Routines that call
# others keep their state in $s registers and save/restore them, like compiled code would.
#
# Constants OLED_W / OLED_H are generated from config.h. For MARS:
#   .eqv OLED_W 128
#   .eqv OLED_H 64

        .data
        .align 2
framebuffer:
        .space 1024                   # OLED_W * OLED_H / 8

        .text

# ---------------------------------------------------------------------------------------------
# void gfx_clear(): every pixel off.
# ---------------------------------------------------------------------------------------------
gfx_clear:
        la    $t0, framebuffer
        addiu $t1, $t0, 1024
gc_loop:
        sw    $zero, 0($t0)
        addiu $t0, $t0, 4
        bne   $t0, $t1, gc_loop
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_pixel(x $a0, y $a1, color $a2)
# Leaf routine: only touches $t0-$t3 (callers may rely on $a0-$a2 surviving).
# ---------------------------------------------------------------------------------------------
gfx_pixel:
        sltiu $t0, $a0, OLED_W        # unsigned compare also rejects negative x
        beqz  $t0, px_done
        sltiu $t0, $a1, OLED_H
        beqz  $t0, px_done
        srl   $t0, $a1, 3             # page = y / 8
        sll   $t0, $t0, 7             # page * 128   (OLED_W)
        addu  $t0, $t0, $a0
        la    $t1, framebuffer
        addu  $t0, $t0, $t1           # byte address
        andi  $t1, $a1, 7
        li    $t2, 1
        sllv  $t2, $t2, $t1           # bit mask = 1 << (y % 8)
        lbu   $t1, 0($t0)
        beqz  $a2, px_off
        li    $t3, 2
        beq   $a2, $t3, px_invert
        or    $t1, $t1, $t2           # on
        sb    $t1, 0($t0)
        jr    $ra
px_off:
        nor   $t2, $t2, $zero
        and   $t1, $t1, $t2
        sb    $t1, 0($t0)
        jr    $ra
px_invert:
        xor   $t1, $t1, $t2
        sb    $t1, 0($t0)
px_done:
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_fill_rect(x $a0, y $a1, w $a2, h $a3, color 16($sp))
# Nothing is drawn if w or h is 0 or negative.
# ---------------------------------------------------------------------------------------------
gfx_fill_rect:
        lw    $t0, 16($sp)            # color (read before moving $sp)
        addiu $sp, $sp, -32
        sw    $ra, 28($sp)
        sw    $s0, 24($sp)
        sw    $s1, 20($sp)
        sw    $s2, 16($sp)
        sw    $s3, 12($sp)
        sw    $s4, 8($sp)
        sw    $s5, 4($sp)
        move  $s0, $a0                # x0
        move  $s1, $a1                # y (current row)
        addu  $s2, $a0, $a2           # x end (exclusive)
        addu  $s3, $a1, $a3           # y end (exclusive)
        move  $s4, $t0                # color
fr_row:
        slt   $t0, $s1, $s3
        beqz  $t0, fr_done
        move  $s5, $s0                # x (current column)
fr_col:
        slt   $t0, $s5, $s2
        beqz  $t0, fr_next
        move  $a0, $s5
        move  $a1, $s1
        move  $a2, $s4
        jal   gfx_pixel
        addiu $s5, $s5, 1
        b     fr_col
fr_next:
        addiu $s1, $s1, 1
        b     fr_row
fr_done:
        lw    $ra, 28($sp)
        lw    $s0, 24($sp)
        lw    $s1, 20($sp)
        lw    $s2, 16($sp)
        lw    $s3, 12($sp)
        lw    $s4, 8($sp)
        lw    $s5, 4($sp)
        addiu $sp, $sp, 32
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_draw_rect(x $a0, y $a1, w $a2, h $a3, color 16($sp)): 1-pixel outline.
# Drawn as top, bottom, left, right edges (the corners overlap, like Adafruit GFX).
# ---------------------------------------------------------------------------------------------
gfx_draw_rect:
        lw    $t0, 16($sp)            # color
        addiu $sp, $sp, -40           # 16 home + 4 arg5 + 5 saved regs, 8-aligned
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        move  $s0, $a0
        move  $s1, $a1
        move  $s2, $a2
        move  $s3, $a3
        sw    $t0, 16($sp)            # 5th argument for every gfx_fill_rect below

        move  $a0, $s0                # top
        move  $a1, $s1
        move  $a2, $s2
        li    $a3, 1
        jal   gfx_fill_rect
        move  $a0, $s0                # bottom
        addu  $a1, $s1, $s3
        addiu $a1, $a1, -1
        move  $a2, $s2
        li    $a3, 1
        jal   gfx_fill_rect
        move  $a0, $s0                # left
        move  $a1, $s1
        li    $a2, 1
        move  $a3, $s3
        jal   gfx_fill_rect
        addu  $a0, $s0, $s2           # right
        addiu $a0, $a0, -1
        move  $a1, $s1
        li    $a2, 1
        move  $a3, $s3
        jal   gfx_fill_rect

        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_char(x $a0, y $a1, c $a2, size $a3, color 16($sp))
# One 5x7 glyph from font5x7, scaled by `size` (each font pixel becomes size x size).
# Only the "on" pixels are drawn, so text over a filled bar keeps the bar as background.
# ---------------------------------------------------------------------------------------------
gfx_char:
        lw    $t0, 16($sp)            # color
        addiu $sp, $sp, -56           # 16 home + 4 arg5 + pad + 9 saved regs
        sw    $ra, 52($sp)
        sw    $s0, 48($sp)
        sw    $s1, 44($sp)
        sw    $s2, 40($sp)
        sw    $s3, 36($sp)
        sw    $s4, 32($sp)
        sw    $s5, 28($sp)
        sw    $s6, 24($sp)
        sw    $s7, 20($sp)
        move  $s0, $a0                # x
        move  $s1, $a1                # y
        andi  $a2, $a2, 0xFF
        sll   $t1, $a2, 2
        addu  $t1, $t1, $a2           # c * 5
        la    $s2, font5x7
        addu  $s2, $s2, $t1           # -> first column of the glyph
        move  $s3, $a3                # size
        move  $s4, $t0                # color
        sw    $t0, 16($sp)            # 5th argument for gfx_fill_rect
        move  $s5, $zero              # column i
gch_col:
        li    $t0, 5
        beq   $s5, $t0, gch_done
        addu  $t0, $s2, $s5
        lbu   $s6, 0($t0)             # column bits, bit 0 = top
        move  $s7, $zero              # row j
gch_row:
        beqz  $s6, gch_next_col       # no more "on" pixels in this column
        andi  $t0, $s6, 1
        beqz  $t0, gch_skip
        li    $t0, 1
        bne   $s3, $t0, gch_big
        addu  $a0, $s0, $s5           # size 1: single pixel
        addu  $a1, $s1, $s7
        move  $a2, $s4
        jal   gfx_pixel
        b     gch_skip
gch_big:
        mul   $a0, $s5, $s3           # size n: n x n block at (x + i*n, y + j*n)
        addu  $a0, $a0, $s0
        mul   $a1, $s7, $s3
        addu  $a1, $a1, $s1
        move  $a2, $s3
        move  $a3, $s3
        jal   gfx_fill_rect
gch_skip:
        srl   $s6, $s6, 1
        addiu $s7, $s7, 1
        b     gch_row
gch_next_col:
        addiu $s5, $s5, 1
        b     gch_col
gch_done:
        lw    $ra, 52($sp)
        lw    $s0, 48($sp)
        lw    $s1, 44($sp)
        lw    $s2, 40($sp)
        lw    $s3, 36($sp)
        lw    $s4, 32($sp)
        lw    $s5, 28($sp)
        lw    $s6, 24($sp)
        lw    $s7, 20($sp)
        addiu $sp, $sp, 56
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int gfx_text(x $a0, y $a1, str* $a2, size $a3, color 16($sp))
# Draws a 0-terminated string on one line (6*size pixels per character, no wrapping).
# Returns the x position after the last character.
# ---------------------------------------------------------------------------------------------
gfx_text:
        lw    $t0, 16($sp)            # color
        addiu $sp, $sp, -40
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        move  $s0, $a0                # x
        move  $s1, $a1                # y
        move  $s2, $a2                # str
        move  $s3, $a3                # size
        sw    $t0, 16($sp)            # 5th argument for gfx_char
gt_loop:
        lbu   $a2, 0($s2)
        beqz  $a2, gt_done
        move  $a0, $s0
        move  $a1, $s1
        move  $a3, $s3
        jal   gfx_char
        li    $t0, 6
        mul   $t0, $t0, $s3
        addu  $s0, $s0, $t0           # x += 6 * size
        addiu $s2, $s2, 1
        b     gt_loop
gt_done:
        move  $v0, $s0
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int gfx_font_text(x $a0, y $a1, str* $a2, color $a3, font* 16($sp))
# Draws a string in a proportional font (bigfont, font_title... - layout in tools/make_fonts.py):
#   font+0 first char, +1 glyph count, +2 bytes per column, +3 max columns, +4 gap (signed),
#   then per glyph: a width byte and (max columns * bytes per column) column bytes.
# Characters the font doesn't have are skipped. Returns the x after the text.
# ---------------------------------------------------------------------------------------------
gfx_font_text:
        lw    $t0, 16($sp)            # font (read before moving $sp)
        addiu $sp, $sp, -48
        sw    $ra, 44($sp)
        sw    $s0, 40($sp)
        sw    $s1, 36($sp)
        sw    $s2, 32($sp)
        sw    $s3, 28($sp)
        sw    $s4, 24($sp)
        sw    $s5, 20($sp)
        sw    $s6, 16($sp)
        sw    $s7, 12($sp)
        sw    $fp, 8($sp)
        sw    $t0, 4($sp)             # font
        move  $s0, $a0                # x of the next glyph
        move  $s1, $a1                # y (top)
        move  $s2, $a2                # str
        move  $s3, $a3                # color
gft_char:
        lbu   $t0, 0($s2)
        beqz  $t0, gft_done
        addiu $s2, $s2, 1
        lw    $t5, 4($sp)             # font
        lbu   $t1, 0($t5)
        subu  $t0, $t0, $t1           # glyph index = c - first
        lbu   $t1, 1($t5)
        sltu  $t1, $t0, $t1
        beqz  $t1, gft_char           # not in the font: skip
        lbu   $t6, 2($t5)             # bytes per column
        sw    $t6, 0($sp)
        lbu   $t1, 3($t5)
        mul   $t1, $t1, $t6
        addiu $t1, $t1, 1             # glyph stride = 1 + max columns * bytes per column
        mul   $t0, $t0, $t1
        addu  $s4, $t5, $t0
        addiu $s4, $s4, 5             # -> this glyph's width byte (after the 5-byte header)
        lbu   $t0, 0($s4)
        beqz  $t0, gft_char           # width 0: no glyph
        addiu $s4, $s4, 1             # -> first column
        mul   $t1, $t0, $t6
        addu  $s5, $s4, $t1           # end of the used columns
        move  $s6, $s0                # x of the current column
gft_col:
        beq   $s4, $s5, gft_next
        lw    $t6, 0($sp)             # bytes per column
        move  $s7, $zero              # the column's row bits, bit 0 = top
        move  $t1, $zero              # byte k
gft_load:
        addu  $t2, $s4, $t1
        lbu   $t2, 0($t2)
        sll   $t3, $t1, 3
        sllv  $t2, $t2, $t3           # byte k holds rows 8k..8k+7
        or    $s7, $s7, $t2
        addiu $t1, $t1, 1
        bne   $t1, $t6, gft_load
        addu  $s4, $s4, $t6           # next column
        move  $fp, $zero              # row
gft_row:
        beqz  $s7, gft_col_done       # no more "on" pixels below
        andi  $t0, $s7, 1
        beqz  $t0, gft_skip
        move  $a0, $s6
        addu  $a1, $s1, $fp
        move  $a2, $s3
        jal   gfx_pixel
gft_skip:
        srl   $s7, $s7, 1
        addiu $fp, $fp, 1
        b     gft_row
gft_col_done:
        addiu $s6, $s6, 1
        b     gft_col
gft_next:
        lw    $t5, 4($sp)
        lb    $t0, 4($t5)             # gap (signed: may be negative for slanted fonts)
        addu  $s0, $s6, $t0
        b     gft_char
gft_done:
        move  $v0, $s0
        lw    $ra, 44($sp)
        lw    $s0, 40($sp)
        lw    $s1, 36($sp)
        lw    $s2, 32($sp)
        lw    $s3, 28($sp)
        lw    $s4, 24($sp)
        lw    $s5, 20($sp)
        lw    $s6, 16($sp)
        lw    $s7, 12($sp)
        lw    $fp, 8($sp)
        addiu $sp, $sp, 48
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int gfx_font_width(str* $a0, font* $a1): width in pixels gfx_font_text would use for `str`
# (glyph widths plus the gaps between them, no trailing gap). Leaf routine: $t0-$t6 only.
# ---------------------------------------------------------------------------------------------
gfx_font_width:
        move  $v0, $zero
        lbu   $t4, 1($a1)             # glyph count
        lbu   $t1, 2($a1)
        lbu   $t2, 3($a1)
        mul   $t5, $t1, $t2
        addiu $t5, $t5, 1             # glyph stride
        lb    $t6, 4($a1)             # gap (signed)
        move  $t3, $zero              # 1 once a glyph has been counted
gfw_char:
        lbu   $t0, 0($a0)
        beqz  $t0, gfw_done
        addiu $a0, $a0, 1
        lbu   $t1, 0($a1)
        subu  $t0, $t0, $t1           # glyph index
        sltu  $t1, $t0, $t4
        beqz  $t1, gfw_char           # not in the font
        mul   $t0, $t0, $t5
        addu  $t0, $t0, $a1
        lbu   $t0, 5($t0)             # width
        beqz  $t0, gfw_char
        beqz  $t3, gfw_first
        addu  $v0, $v0, $t6           # gap before every glyph but the first
gfw_first:
        li    $t3, 1
        addu  $v0, $v0, $t0
        b     gfw_char
gfw_done:
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_bitmap(x $a0, y $a1, bitmap* $a2, color $a3)
# 1-bit bitmap: width byte, bytes-per-column byte, then the columns (bit 0 = top row). Only set
# bits are drawn (in `color`), so it can be layered over anything.
# ---------------------------------------------------------------------------------------------
gfx_bitmap:
        addiu $sp, $sp, -40
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        sw    $s4, 16($sp)
        sw    $s5, 12($sp)
        sw    $s6, 8($sp)
        sw    $s7, 4($sp)
        move  $s0, $a0                # x of the current column
        move  $s1, $a1                # y (top)
        move  $s3, $a3                # color
        lbu   $s4, 0($a2)             # columns left
        lbu   $s5, 1($a2)             # bytes per column
        addiu $s2, $a2, 2             # -> current column's first byte
gbm_col:
        beqz  $s4, gbm_done
        move  $s6, $zero              # byte k of this column
gbm_byte:
        beq   $s6, $s5, gbm_next_col
        addu  $t0, $s2, $s6
        lbu   $s7, 0($t0)             # 8 rows, bit 0 = row 8k
        sll   $t9, $s6, 3             # row of bit 0 (gfx_pixel keeps $t9)
gbm_bit:
        beqz  $s7, gbm_next_byte      # no more set bits in this byte
        andi  $t0, $s7, 1
        beqz  $t0, gbm_skip
        move  $a0, $s0
        addu  $a1, $s1, $t9
        move  $a2, $s3
        jal   gfx_pixel
gbm_skip:
        srl   $s7, $s7, 1
        addiu $t9, $t9, 1
        b     gbm_bit
gbm_next_byte:
        addiu $s6, $s6, 1
        b     gbm_byte
gbm_next_col:
        addu  $s2, $s2, $s5
        addiu $s0, $s0, 1
        addiu $s4, $s4, -1
        b     gbm_col
gbm_done:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        lw    $s4, 16($sp)
        lw    $s5, 12($sp)
        lw    $s6, 8($sp)
        lw    $s7, 4($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void gfx_dotted_hline(x $a0, y $a1, w $a2, color $a3): every other pixel of a horizontal line,
# on even screen columns (so the dots stay put however the line's start moves).
# ---------------------------------------------------------------------------------------------
gfx_dotted_hline:
        addiu $sp, $sp, -32
        sw    $ra, 28($sp)
        sw    $s0, 24($sp)
        sw    $s1, 20($sp)
        addu  $s1, $a0, $a2           # end x (exclusive)
        addiu $s0, $a0, 1
        li    $t0, -2
        and   $s0, $s0, $t0           # first even x >= start
        move  $t9, $a1                # y (kept: gfx_pixel only touches $t0-$t3)
        move  $t8, $a3                # color
gdh_loop:
        slt   $t0, $s0, $s1
        beqz  $t0, gdh_done
        move  $a0, $s0
        move  $a1, $t9
        move  $a2, $t8
        jal   gfx_pixel
        addiu $s0, $s0, 2
        b     gdh_loop
gdh_done:
        lw    $ra, 28($sp)
        lw    $s0, 24($sp)
        lw    $s1, 20($sp)
        addiu $sp, $sp, 32
        jr    $ra
