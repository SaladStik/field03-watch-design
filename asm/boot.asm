# boot.asm - boot screens, MIPS32: the BIOS-style loading screen (load_frame), the animated 80s
# splash (boot_frame) and the warp + CRT power-on transition into the main menu (fx_transition).
# Splash timeline (frame t):
#   0-16   a striped synthwave sun rises over a scrolling perspective grid; stars twinkle
#   0-8    the logo drops in from the top; the whole screen flashes inverted as it lands
#   12-24  a chrome glint sweeps across the logo
#   28-44  the status line blinks in, then stays with a blinking block cursor
#
# The firmware calls boot_frame once per frame with t = 0, 1, 2, ... and sends the result to the
# panel (see Display::drawBoot / main.cpp). Everything about the animation lives here.
# Uses gfx.asm (gfx_clear, gfx_fill_rect, gfx_text, gfx_font_text) and the font_retro table.

        .eqv HORIZON 40               # y of the horizon line
        .eqv SUN_R 15                 # sun radius
        .eqv SUN_RISE 16              # frames the sun takes to rise
        .eqv GRID_SPREAD 24           # x distance between grid lines at the bottom row
        .eqv LOGO_Y 2                 # logo's resting y; it lands at frame (LOGO_Y + 14) / 2 = 8
        .eqv LAND_FRAME 8             # frame of the landing flash
        .eqv GLINT_AT 12              # first frame of the chrome glint
        .eqv STATUS_AT 28             # frame the status line appears
        .eqv STATUS_STEADY 44         # frame it stops blinking
        .eqv STATUS_Y 16
        .eqv STAR_COUNT 12

        .data
# Star positions (x, y): in the sky, clear of the logo's middle and the sun.
boot_stars:
        .byte 4, 3,   15, 9,   116, 4,   123, 11,   8, 27,   30, 21
        .byte 20, 34, 100, 23, 112, 31,  121, 25,   37, 31,  92, 35

        .text

# ---------------------------------------------------------------------------------------------
# void boot_frame(t $a0, title* $a1, status* $a2): draws boot frame t into the framebuffer.
# ---------------------------------------------------------------------------------------------
boot_frame:
        addiu $sp, $sp, -40           # 16 home + 4 arg5 + 4 saved regs + $ra, 8-aligned
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        move  $s0, $a0                # t
        move  $s1, $a1                # title
        move  $s2, $a2                # status
        jal   gfx_clear

        move  $a0, $s0
        jal   boot_stars_draw

        # Sun: its centre starts SUN_RISE px below the horizon and rises 1 px per frame.
        li    $t0, SUN_RISE
        subu  $a0, $t0, $s0
        bgez  $a0, bf_sun
        move  $a0, $zero
bf_sun:
        addiu $a0, $a0, HORIZON
        li    $a1, SUN_R
        jal   boot_sun

        # Grid: horizontal lines scroll towards the viewer, one step per frame (5-step cycle).
        li    $t0, 5
        divu  $s0, $t0
        mfhi  $a0                     # phase = t % 5
        jal   boot_grid

        # Logo: slides down 2 px per frame from above the screen, stopping at y = 2.
        sll   $s3, $s0, 1
        addiu $s3, $s3, -14
        li    $t0, LOGO_Y
        slt   $t1, $t0, $s3
        beqz  $t1, bf_logo
        move  $s3, $t0                # y = min(LOGO_Y, 2t - 14)
bf_logo:
        move  $a0, $s1
        la    $a1, font_retro
        jal   gfx_font_width
        li    $a0, OLED_W
        subu  $a0, $a0, $v0
        sra   $a0, $a0, 1             # centred
        move  $a1, $s3
        move  $a2, $s1
        li    $a3, 1
        la    $t0, font_retro
        sw    $t0, 16($sp)
        jal   gfx_font_text

        # Chrome glint: a dark diagonal slash sweeping left to right across the logo.
        addiu $a0, $s0, -GLINT_AT
        bltz  $a0, bf_glint_done
        jal   boot_glint
bf_glint_done:

        # Status: hidden before STATUS_AT, blinks (4 frames on, 4 off) until STATUS_STEADY,
        # then stays, followed by a blinking block cursor.
        sltiu $t0, $s0, STATUS_AT
        bnez  $t0, bf_flash
        sltiu $t0, $s0, STATUS_STEADY
        beqz  $t0, bf_status
        andi  $t0, $s0, 4
        bnez  $t0, bf_flash
bf_status:
        move  $a0, $s2
        la    $a1, font_title
        jal   gfx_font_width
        li    $a0, OLED_W-7           # centre text + 2 px gap + 5 px cursor
        subu  $a0, $a0, $v0
        sra   $a0, $a0, 1
        li    $a1, STATUS_Y
        move  $a2, $s2
        li    $a3, 1
        la    $t0, font_title
        sw    $t0, 16($sp)
        jal   gfx_font_text           # returns x after the text (incl. its 2 px gap)
        sltiu $t0, $s0, STATUS_STEADY
        bnez  $t0, bf_flash
        andi  $t0, $s0, 4
        bnez  $t0, bf_flash           # cursor blinks
        move  $a0, $v0
        li    $a1, STATUS_Y
        li    $a2, 5
        li    $a3, 7
        li    $t0, 1
        sw    $t0, 16($sp)
        jal   gfx_fill_rect

        # Landing flash: the whole screen inverted for one frame.
bf_flash:
        li    $t0, LAND_FRAME
        bne   $s0, $t0, bf_done
        move  $a0, $zero
        move  $a1, $zero
        li    $a2, OLED_W
        li    $a3, OLED_H
        li    $t0, 2                  # invert
        sw    $t0, 16($sp)
        jal   gfx_fill_rect
bf_done:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void boot_sun(cy $a0, r $a1): filled sun of radius r centred at (64, cy), only the part above
# the horizon, with horizontal gaps that get thicker towards its lower edge (synthwave style).
# ---------------------------------------------------------------------------------------------
boot_sun:
        addiu $sp, $sp, -40           # 16 home + 4 arg5 + 3 saved regs + $ra, 8-aligned
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        li    $t0, 1
        sw    $t0, 16($sp)            # colour for gfx_fill_rect
        move  $s0, $a0                # cy
        move  $s3, $a1                # r
        subu  $s1, $zero, $s3         # dy = -r .. -1 (upper half only)
bs_row:
        bgez  $s1, bs_done
        addu  $s2, $s0, $s1           # y = cy + dy
        slti  $t0, $s2, HORIZON
        beqz  $t0, bs_next            # at or below the horizon: hidden
        # Stripe gaps, measured up from the sun's middle: e = -dy - 1.
        subu  $t0, $zero, $s1
        addiu $t0, $t0, -1
        sltiu $t1, $t0, 12
        beqz  $t1, bs_draw            # upper part: solid
        andi  $t2, $t0, 3
        li    $t3, 1
        beq   $t2, $t3, bs_next       # gap every 4th row...
        sltiu $t1, $t0, 6
        beqz  $t1, bs_draw
        li    $t3, 2
        beq   $t2, $t3, bs_next       # ...doubled near the bottom
bs_draw:
        mul   $t0, $s1, $s1           # half-width w: largest with w*w + dy*dy <= r*r
        mul   $t1, $s3, $s3
        subu  $t1, $t1, $t0           # R*R - dy*dy
        move  $t2, $zero
bs_w:
        addiu $t3, $t2, 1
        mul   $t3, $t3, $t3
        sltu  $t3, $t1, $t3
        bnez  $t3, bs_w_done          # (w+1)^2 > limit
        addiu $t2, $t2, 1
        b     bs_w
bs_w_done:
        li    $a0, 64
        subu  $a0, $a0, $t2
        move  $a1, $s2
        sll   $a2, $t2, 1
        addiu $a2, $a2, 1
        li    $a3, 1
        jal   gfx_fill_rect
bs_next:
        addiu $s1, $s1, 1
        b     bs_row
bs_done:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void boot_grid(phase $a0): horizon line, 13 lines fanning out towards the viewer from just
# below the horizon, and horizontal lines at perspective depths d = 4 + 5i - phase (y = H + 96/d).
# ---------------------------------------------------------------------------------------------
boot_grid:
        addiu $sp, $sp, -48
        sw    $ra, 44($sp)
        sw    $s0, 40($sp)
        sw    $s1, 36($sp)
        sw    $s2, 32($sp)
        sw    $s3, 28($sp)
        sw    $s4, 24($sp)
        sw    $s5, 20($sp)
        move  $s5, $a0                # phase
        li    $t0, 1
        sw    $t0, 16($sp)            # colour for every gfx_fill_rect below

        move  $a0, $zero              # horizon
        li    $a1, HORIZON
        li    $a2, OLED_W
        li    $a3, 1
        jal   gfx_fill_rect

        li    $s0, -6                 # k: fan line -6..6
bg_fan:
        slti  $t0, $s0, 7
        beqz  $t0, bg_rows
        sll   $s1, $s0, 2
        addiu $s1, $s1, 64            # previous x: where the line meets the horizon
        li    $s2, HORIZON+1          # y
bg_fan_row:
        slti  $t0, $s2, OLED_H
        beqz  $t0, bg_fan_next
        # x = 64 + k * (4 + (GRID_SPREAD - 4) * (y - H) / (OLED_H - 1 - H)): lines start 4 px
        # apart at the horizon (not one point), so the far end doesn't smear into a blob.
        li    $t0, GRID_SPREAD-4
        addiu $t1, $s2, -HORIZON
        mul   $t0, $t0, $t1
        li    $t1, OLED_H-1-HORIZON
        divu  $t0, $t1
        mflo  $t0
        addiu $t0, $t0, 4
        mul   $s3, $t0, $s0
        addiu $s3, $s3, 64
        # Join to the previous row's x so shallow lines stay continuous.
        slt   $t0, $s3, $s1
        move  $a0, $s3                # a0 = min(x, prev)
        move  $t1, $s1                # t1 = max(x, prev)
        bnez  $t0, bg_seg
        move  $a0, $s1
        move  $t1, $s3
bg_seg:
        subu  $a2, $t1, $a0
        addiu $a2, $a2, 1
        move  $a1, $s2
        li    $a3, 1
        jal   gfx_fill_rect
        move  $s1, $s3
        addiu $s2, $s2, 1
        b     bg_fan_row
bg_fan_next:
        addiu $s0, $s0, 1
        b     bg_fan

bg_rows:
        move  $s4, $zero              # i
bg_row:
        sltiu $t0, $s4, 10
        beqz  $t0, bg_done
        li    $t0, 5
        mul   $t0, $t0, $s4
        addiu $t0, $t0, 4
        subu  $t0, $t0, $s5           # d = 4 + 5i - phase  (>= 0)
        slti  $t1, $t0, 2
        bnez  $t1, bg_row_next
        li    $t1, 96
        divu  $t1, $t0
        mflo  $t1
        addiu $a1, $t1, HORIZON       # y = H + 96 / d
        slti  $t0, $a1, OLED_H
        beqz  $t0, bg_row_next        # in front of the screen
        slti  $t0, $a1, HORIZON+3
        bnez  $t0, bg_row_next        # too close to the horizon to read
        move  $a0, $zero
        li    $a2, OLED_W
        li    $a3, 1
        jal   gfx_fill_rect
bg_row_next:
        addiu $s4, $s4, 1
        b     bg_row
bg_done:
        lw    $ra, 44($sp)
        lw    $s0, 40($sp)
        lw    $s1, 36($sp)
        lw    $s2, 32($sp)
        lw    $s3, 28($sp)
        lw    $s4, 24($sp)
        lw    $s5, 20($sp)
        addiu $sp, $sp, 48
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void boot_stars_draw(t $a0): the boot_stars, each twinkling on its own schedule: usually a
# dot, briefly a 3x3 sparkle (+), and briefly dark.
# ---------------------------------------------------------------------------------------------
boot_stars_draw:
        addiu $sp, $sp, -32
        sw    $ra, 28($sp)
        sw    $s0, 24($sp)
        sw    $s1, 20($sp)
        sw    $s2, 16($sp)            # (only gfx_pixel is called: no 5th argument needed)
        move  $s0, $a0                # t
        move  $s1, $zero              # star index
bsd_star:
        li    $t0, STAR_COUNT
        beq   $s1, $t0, bsd_done
        sll   $t0, $s1, 2
        addu  $t0, $t0, $s1
        addu  $s2, $s0, $t0
        andi  $s2, $s2, 7             # this star's phase = (t + 5i) % 8
        beqz  $s2, bsd_next           # phase 0: dark
        la    $t0, boot_stars
        sll   $t1, $s1, 1
        addu  $t0, $t0, $t1
        lbu   $a0, 0($t0)
        lbu   $a1, 1($t0)
        li    $a2, 1
        jal   gfx_pixel
        li    $t0, 4
        bne   $s2, $t0, bsd_next      # phase 4: sparkle
        la    $t0, boot_stars
        sll   $t1, $s1, 1
        addu  $t0, $t0, $t1
        lbu   $a0, 0($t0)
        lbu   $a1, 1($t0)
        addiu $a0, $a0, -1
        jal   gfx_pixel               # left (gfx_pixel leaves $a0-$a2 alone)
        addiu $a0, $a0, 2
        jal   gfx_pixel               # right
        addiu $a0, $a0, -1
        addiu $a1, $a1, -1
        jal   gfx_pixel               # up
        addiu $a1, $a1, 2
        jal   gfx_pixel               # down
bsd_next:
        addiu $s1, $s1, 1
        b     bsd_star
bsd_done:
        lw    $ra, 28($sp)
        lw    $s0, 24($sp)
        lw    $s1, 20($sp)
        lw    $s2, 16($sp)
        addiu $sp, $sp, 32
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void boot_glint(n $a0): frame n of the chrome glint - a 2 px dark slash leaning like the logo,
# moving 12 px per frame across the logo rows (it has passed by n = 12).
# ---------------------------------------------------------------------------------------------
boot_glint:
        addiu $sp, $sp, -40
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        li    $t0, 12
        sltu  $t0, $a0, $t0
        beqz  $t0, bgl_done           # sweep finished
        li    $t0, 12
        mul   $s0, $a0, $t0
        addiu $s0, $s0, 8             # slash x at the logo's bottom row
        li    $s1, LOGO_Y+10          # bottom row of the 11-row logo
        sw    $zero, 16($sp)          # colour 0: cut the slash out of the letters
bgl_row:
        slti  $t0, $s1, LOGO_Y
        bnez  $t0, bgl_done
        move  $a0, $s0
        move  $a1, $s1
        li    $a2, 2
        li    $a3, 1
        jal   gfx_fill_rect
        addiu $s0, $s0, 1             # one px right per row up (steeper than the 3/11 font slant)
        addiu $s1, $s1, -1
        b     bgl_row
bgl_done:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        addiu $sp, $sp, 40
        jr    $ra

# =============================================================================================
# Loading screen (BIOS-style system check), shown before the animation above.
# =============================================================================================
        .eqv LOAD_ROWS 5              # check lines visible at once (oldest scroll off the top)
        .eqv LOAD_BAR_Y 55

        .data
load_header:
        .byte 'M', 'I', 'M', 'I', 'C', ' ', 'B', 'I', 'O', 'S', ' ', 'V', '1', '.', '0', 0
load_pct_text:
        .space 8                      # "100%" + terminator

        .text

# ---------------------------------------------------------------------------------------------
# void load_frame(pct $a0, lines* $a1, count $a2, t $a3)
# Header, a rule, the last LOAD_ROWS of `count` 0-terminated strings packed back to back at
# `lines`, and a barber-pole progress bar filled to pct (0-100) with its percentage. `t` moves
# the bar's stripes.
# ---------------------------------------------------------------------------------------------
load_frame:
        addiu $sp, $sp, -48
        sw    $ra, 44($sp)
        sw    $s0, 40($sp)
        sw    $s1, 36($sp)
        sw    $s2, 32($sp)
        sw    $s3, 28($sp)
        sw    $s4, 24($sp)
        sw    $s5, 20($sp)
        move  $s0, $a0                # pct
        move  $s1, $a1                # lines
        move  $s2, $a2                # count
        move  $s3, $a3                # t
        jal   gfx_clear
        li    $t0, 1
        sw    $t0, 16($sp)            # colour "on" for the calls below unless changed

        li    $a0, 2                  # header in the bold display font
        li    $a1, 1
        la    $a2, load_header
        li    $a3, 1
        la    $t0, font_title
        sw    $t0, 16($sp)
        jal   gfx_font_text
        li    $t0, 1
        sw    $t0, 16($sp)
        move  $a0, $zero              # rule
        li    $a1, 10
        li    $a2, OLED_W
        li    $a3, 1
        jal   gfx_fill_rect

        # Skip the strings that have scrolled off: the first max(0, count - LOAD_ROWS).
        addiu $s4, $s2, -LOAD_ROWS
        blez  $s4, lf_lines
lf_skip:
        lbu   $t0, 0($s1)
        addiu $s1, $s1, 1
        bnez  $t0, lf_skip            # past this string's terminator
        addiu $s4, $s4, -1
        bnez  $s4, lf_skip
lf_lines:
        sltiu $t0, $s2, LOAD_ROWS+1
        bnez  $t0, lf_rows_set
        li    $s2, LOAD_ROWS          # rows to draw = min(count, LOAD_ROWS)
lf_rows_set:
        li    $s5, 13                 # y of the first row
lf_line:
        beqz  $s2, lf_bar
        move  $a0, $zero
        move  $a1, $s5
        move  $a2, $s1
        li    $a3, 1
        jal   gfx_text
lf_next_str:
        lbu   $t0, 0($s1)
        addiu $s1, $s1, 1
        bnez  $t0, lf_next_str
        addiu $s5, $s5, 8
        addiu $s2, $s2, -1
        b     lf_line

lf_bar:
        move  $a0, $zero              # outline 100 x 9
        li    $a1, LOAD_BAR_Y
        li    $a2, 100
        li    $a3, 9
        jal   gfx_draw_rect
        li    $t0, 96
        mul   $s4, $s0, $t0
        li    $t0, 100
        divu  $s4, $t0
        mflo  $s4                     # fill width = pct * 96 / 100
        li    $a0, 2
        li    $a1, LOAD_BAR_Y+2
        move  $a2, $s4
        li    $a3, 5
        jal   gfx_fill_rect
        # Barber-pole stripes: switch off pixels where (x + y - t) % 4 == 0, inside the fill.
        li    $s5, 0                  # column offset
lf_stripe_col:
        beq   $s5, $s4, lf_pct
        li    $s2, 0                  # row offset
lf_stripe_row:
        li    $t0, 5
        beq   $s2, $t0, lf_stripe_next
        addu  $t0, $s5, $s2
        subu  $t0, $t0, $s3
        andi  $t0, $t0, 3
        bnez  $t0, lf_stripe_skip
        addiu $a0, $s5, 2
        addiu $a1, $s2, LOAD_BAR_Y+2
        move  $a2, $zero
        jal   gfx_pixel
lf_stripe_skip:
        addiu $s2, $s2, 1
        b     lf_stripe_row
lf_stripe_next:
        addiu $s5, $s5, 1
        b     lf_stripe_col

lf_pct:
        # Percentage text: digits of pct written backwards into load_pct_text, then "%".
        la    $t0, load_pct_text
        li    $t2, '%'
        sb    $t2, 4($t0)
        sb    $zero, 5($t0)
        li    $t3, 10
        move  $t4, $s0
        addiu $t1, $t0, 4             # write position (just before '%')
lf_digit:
        divu  $t4, $t3
        mfhi  $t5                     # pct % 10
        mflo  $t4                     # pct / 10
        addiu $t5, $t5, '0'
        addiu $t1, $t1, -1
        sb    $t5, 0($t1)
        bnez  $t4, lf_digit
        move  $a2, $t1                # string starts at the most significant digit
        li    $a0, 104
        li    $a1, LOAD_BAR_Y+1
        li    $a3, 1
        jal   gfx_text

        lw    $ra, 44($sp)
        lw    $s0, 40($sp)
        lw    $s1, 36($sp)
        lw    $s2, 32($sp)
        lw    $s3, 28($sp)
        lw    $s4, 24($sp)
        lw    $s5, 20($sp)
        addiu $sp, $sp, 48
        jr    $ra

# =============================================================================================
# Boot -> main menu transition. fx_transition(k) draws frame k and returns 0 once it is over:
#   WARP   0-13   the camera flies into the scene: the grid speeds up, the sun swells to fill
#                 the screen, the logo shoots up off the top
#   FLASH 14-15   white
#   CRT   16-24   the new screen switches on like a CRT: a bright beam across the middle opens
#                 up to full height, its edges glowing as they sweep outward
# The new screen must be saved first with fx_save. The same CRT effects switch the screen off and
# on when it idles (fx_power_off / fx_power_on, at the end of this file).
# =============================================================================================
        .eqv WARP_FRAMES 14
        .eqv FLASH_END 16             # WARP_FRAMES + 2 white frames
        .eqv CRT_FRAMES 9

        .data
        .align 2
fx_to:
        .space 1024                   # the new screen (OLED_W * OLED_H / 8)
crt_heights:
        .byte 1, 2, 4, 8, 14, 24, 38, 54, 64    # visible height per CRT frame

        .text

# ---------------------------------------------------------------------------------------------
# void fx_save(): copies the framebuffer into fx_to. Leaf routine.
# ---------------------------------------------------------------------------------------------
fx_save:
        la    $t0, framebuffer
        la    $t1, fx_to
        addiu $t2, $t0, 1024
fxs_loop:
        lw    $t3, 0($t0)
        sw    $t3, 0($t1)
        addiu $t0, $t0, 4
        addiu $t1, $t1, 4
        bne   $t0, $t2, fxs_loop
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int fx_transition(k $a0, title* $a1): frame k of the transition; returns 1, or 0 when done.
# ---------------------------------------------------------------------------------------------
fx_transition:
        addiu $sp, $sp, -40
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        move  $s0, $a0                # k
        move  $s1, $a1                # title
        sltiu $t0, $s0, WARP_FRAMES
        beqz  $t0, fxt_flash

        # ---- warp ----
        jal   gfx_clear
        mul   $s2, $s0, $s0           # k*k: everything accelerates
        srl   $a1, $s2, 1
        addiu $a1, $a1, SUN_R         # sun radius = SUN_R + k*k/2
        li    $a0, HORIZON
        jal   boot_sun
        addiu $t0, $s0, 3
        mul   $t0, $t0, $s0
        srl   $t0, $t0, 1             # distance travelled ~ k*(k+3)/2
        li    $t1, 5
        divu  $t0, $t1
        mfhi  $a0                     # grid phase
        jal   boot_grid
        move  $a0, $s1                # logo, flying up 1, 2, 3... px per frame
        la    $a1, font_retro
        jal   gfx_font_width
        li    $a0, OLED_W
        subu  $a0, $a0, $v0
        sra   $a0, $a0, 1
        addiu $t0, $s0, 1
        mul   $t0, $t0, $s0
        srl   $t0, $t0, 1
        li    $a1, LOGO_Y
        subu  $a1, $a1, $t0           # y = LOGO_Y - k*(k+1)/2
        move  $a2, $s1
        li    $a3, 2                  # inverted, so it stays visible over the swelling sun
        la    $t0, font_retro
        sw    $t0, 16($sp)
        jal   gfx_font_text
        b     fxt_more

fxt_flash:
        sltiu $t0, $s0, FLASH_END
        beqz  $t0, fxt_crt
        move  $a0, $zero
        move  $a1, $zero
        li    $a2, OLED_W
        li    $a3, OLED_H
        li    $t0, 1
        sw    $t0, 16($sp)
        jal   gfx_fill_rect
        b     fxt_more

fxt_crt:
        addiu $a0, $s0, -FLASH_END
        sltiu $t0, $a0, CRT_FRAMES
        beqz  $t0, fxt_over
        jal   crt_on
fxt_more:
        li    $v0, 1
        b     fxt_ret
fxt_over:
        move  $v0, $zero
fxt_ret:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        addiu $sp, $sp, 40
        jr    $ra

# ---------------------------------------------------------------------------------------------
# void crt_on(n $a0): CRT power-on frame n: crt_band(crt_heights[n]).
# ---------------------------------------------------------------------------------------------
crt_on:
        la    $t0, crt_heights
        addu  $t0, $t0, $a0
        lbu   $a0, 0($t0)
        j     crt_band                # tail call: crt_band returns straight to our caller

# ---------------------------------------------------------------------------------------------
# void crt_band(h $a0): fx_to squeezed vertically into a band of height h (1-64) centred on the
# screen (nearest-row scaling), with a lit line just above and below the band unless it is full
# height (the CRT beam's glowing edges).
# ---------------------------------------------------------------------------------------------
crt_band:
        addiu $sp, $sp, -40
        sw    $ra, 36($sp)
        sw    $s0, 32($sp)
        sw    $s1, 28($sp)
        sw    $s2, 24($sp)
        sw    $s3, 20($sp)
        move  $s0, $a0                # h
        jal   gfx_clear
        li    $s1, OLED_H
        subu  $s1, $s1, $s0
        sra   $s1, $s1, 1             # top = (64 - h) / 2
        move  $s2, $zero              # row within the band
crt_row:
        beq   $s2, $s0, crt_edges
        li    $t0, OLED_H
        mul   $t0, $t0, $s2
        divu  $t0, $s0
        mflo  $t0                     # source row = row * 64 / h
        srl   $t1, $t0, 3
        sll   $t1, $t1, 7
        la    $t2, fx_to
        addu  $t1, $t1, $t2           # source page start
        andi  $t2, $t0, 7             # source bit
        addu  $t3, $s1, $s2           # destination row
        srl   $t4, $t3, 3
        sll   $t4, $t4, 7
        la    $t5, framebuffer
        addu  $t4, $t4, $t5           # destination page start
        andi  $t5, $t3, 7
        li    $t6, 1
        sllv  $t6, $t6, $t5           # destination bit mask
        move  $t7, $zero              # x
crt_px:
        li    $t8, OLED_W
        beq   $t7, $t8, crt_row_done
        addu  $t8, $t1, $t7
        lbu   $t8, 0($t8)
        srlv  $t8, $t8, $t2
        andi  $t8, $t8, 1
        beqz  $t8, crt_px_next
        addu  $t8, $t4, $t7
        lbu   $t9, 0($t8)
        or    $t9, $t9, $t6
        sb    $t9, 0($t8)
crt_px_next:
        addiu $t7, $t7, 1
        b     crt_px
crt_row_done:
        addiu $s2, $s2, 1
        b     crt_row
crt_edges:
        li    $t0, OLED_H
        beq   $s0, $t0, crt_done      # fully open: no beam edges
        li    $t0, 1
        sw    $t0, 16($sp)
        move  $a0, $zero              # glowing line above the band...
        addiu $a1, $s1, -1
        li    $a2, OLED_W
        li    $a3, 1
        jal   gfx_fill_rect
        move  $a0, $zero              # ...and below it
        addu  $a1, $s1, $s0
        li    $a2, OLED_W
        li    $a3, 1
        jal   gfx_fill_rect
crt_done:
        lw    $ra, 36($sp)
        lw    $s0, 32($sp)
        lw    $s1, 28($sp)
        lw    $s2, 24($sp)
        lw    $s3, 20($sp)
        addiu $sp, $sp, 40
        jr    $ra

# =============================================================================================
# Screen sleep: CRT switch-off and switch-on of whatever fx_save captured.
# =============================================================================================
        .eqv OFF_SQUASH 6             # frames squashing the picture into a line
        .eqv OFF_FRAMES 13            # total, ending on a black screen
        .eqv MID_ROW 31               # OLED_H / 2 - 1: the row the picture collapses onto

        .data
off_heights:
        .byte 48, 30, 16, 7, 3, 1     # picture height per squash frame
off_line:
        .byte 112, 80, 44, 16         # then the bright line's width per frame...
        .byte 3, 2                    # ...down to a dot (flaring 3x3 once), then black

        .text

# ---------------------------------------------------------------------------------------------
# int fx_power_off(n $a0): frame n of the switch-off; returns 1, or 0 when it is over (the
# screen is left black).
# ---------------------------------------------------------------------------------------------
fx_power_off:
        addiu $sp, $sp, -32
        sw    $ra, 28($sp)
        sw    $s0, 24($sp)
        move  $s0, $a0
        sltiu $t0, $s0, OFF_SQUASH
        beqz  $t0, fpo_line
        la    $t0, off_heights        # 1) the picture squashes into a bright line
        addu  $t0, $t0, $s0
        lbu   $a0, 0($t0)
        jal   crt_band
        b     fpo_more
fpo_line:
        sltiu $t0, $s0, OFF_FRAMES-1
        beqz  $t0, fpo_last
        jal   gfx_clear               # 2) the line shrinks to the centre, then a dot
        la    $t0, off_line
        addu  $t0, $t0, $s0
        lbu   $a2, -OFF_SQUASH($t0)   # width
        li    $a0, OLED_W
        subu  $a0, $a0, $a2
        sra   $a0, $a0, 1
        li    $a1, MID_ROW
        li    $a3, 1
        li    $t0, 1
        sw    $t0, 16($sp)
        li    $t1, 3
        bne   $a2, $t1, fpo_draw
        li    $a3, 3                  # the dot flares to 3x3 for a frame
        addiu $a1, $a1, -1
fpo_draw:
        jal   gfx_fill_rect
        b     fpo_more
fpo_last:
        sltiu $t0, $s0, OFF_FRAMES
        beqz  $t0, fpo_over
        jal   gfx_clear               # 3) black
fpo_more:
        li    $v0, 1
        b     fpo_ret
fpo_over:
        move  $v0, $zero
fpo_ret:
        lw    $ra, 28($sp)
        lw    $s0, 24($sp)
        addiu $sp, $sp, 32
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int fx_power_on(n $a0): frame n of the switch-on (the CRT beam opening); returns 1, or 0 when
# it is over (the last frame drawn was the whole picture).
# ---------------------------------------------------------------------------------------------
fx_power_on:
        sltiu $t0, $a0, CRT_FRAMES
        beqz  $t0, fpn_over
        addiu $sp, $sp, -24
        sw    $ra, 20($sp)
        jal   crt_on
        lw    $ra, 20($sp)
        addiu $sp, $sp, 24
        li    $v0, 1
        jr    $ra
fpn_over:
        move  $v0, $zero
        jr    $ra
