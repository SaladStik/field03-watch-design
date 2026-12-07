# nfc.asm - NFC card processing (UID text, card type, NDEF record decode), MIPS32.
#
# Called from src/nfc_card.cpp through the emulator (src/mips_vm.h). O32 convention: args in
# $a0-$a3, result in $v0, return with jr $ra. All three routines are leaves using $t registers.

        .text

# ---------------------------------------------------------------------------------------------
# int nfc_uid_hex(uid* $a0, len $a1, out* $a2)
# Writes the UID as "04:A2:3B" (2 hex digits per byte, ':' between) plus a 0 terminator.
# Returns the character count. out needs 3 * len bytes.
# ---------------------------------------------------------------------------------------------
nfc_uid_hex:
        move  $t0, $zero              # i
        move  $t1, $a2                # write pointer
        la    $t9, nfc_hex_digits
uh_loop:
        beq   $t0, $a1, uh_done
        beqz  $t0, uh_byte            # no ':' before the first byte
        li    $t2, ':'
        sb    $t2, 0($t1)
        addiu $t1, $t1, 1
uh_byte:
        addu  $t3, $a0, $t0
        lbu   $t4, 0($t3)
        srl   $t5, $t4, 4             # high nibble
        addu  $t5, $t9, $t5
        lbu   $t5, 0($t5)
        sb    $t5, 0($t1)
        andi  $t5, $t4, 15            # low nibble
        addu  $t5, $t9, $t5
        lbu   $t5, 0($t5)
        sb    $t5, 1($t1)
        addiu $t1, $t1, 2
        addiu $t0, $t0, 1
        b     uh_loop
uh_done:
        sb    $zero, 0($t1)
        subu  $v0, $t1, $a2
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int nfc_classify(uidLen $a0, ccSize $a1)
# Card type from what a PN532 can see without SAK: the UID length, and byte 2 of the NFC Forum
# capability container (page 3; 0 if that read failed, so not an NTAG/Ultralight).
# Returns a NFC_TYPE_* code (src/nfc_card.h keeps the same order):
#   0 unknown, 1 MIFARE Classic (4-byte UID), 2 Ultralight, 3 NTAG213, 4 NTAG215, 5 NTAG216,
#   6 other NFC Forum type 2 tag
# ---------------------------------------------------------------------------------------------
nfc_classify:
        bnez  $a1, cl_type2
        li    $t0, 4
        bne   $a0, $t0, cl_unknown
        li    $v0, 1                  # 4-byte UID, not a type 2 tag: MIFARE Classic family
        jr    $ra
cl_unknown:
        move  $v0, $zero
        jr    $ra
cl_type2:
        li    $v0, 2
        li    $t0, 0x06               # 48 bytes of data area
        beq   $a1, $t0, cl_done
        li    $v0, 3
        li    $t0, 0x12               # 144 bytes
        beq   $a1, $t0, cl_done
        li    $v0, 4
        li    $t0, 0x3E               # 496 bytes
        beq   $a1, $t0, cl_done
        li    $v0, 5
        li    $t0, 0x6D               # 872 bytes
        beq   $a1, $t0, cl_done
        li    $v0, 6
cl_done:
        jr    $ra

# ---------------------------------------------------------------------------------------------
# int nfc_ndef_text(data* $a0, len $a1, out* $a2, max $a3)
# Decodes the first NDEF record in a type 2 tag's data area (page 4 onward) into printable text:
# a URI record ('U') with its prefix expanded, or a text record ('T') without its language code.
# Writes at most max - 1 characters plus a 0 terminator. Returns the length, or 0 if there is no
# short URI/text record (other record types, long records, or a blank tag). Never reads past len.
# ---------------------------------------------------------------------------------------------
nfc_ndef_text:
        sb    $zero, 0($a2)
        move  $v0, $zero
        blez  $a3, nd_ret
        move  $t0, $zero              # i: position in data
nd_tlv:
        sltu  $t1, $t0, $a1
        beqz  $t1, nd_ret             # ran off the end
        addu  $t1, $a0, $t0
        lbu   $t2, 0($t1)             # TLV tag
        beqz  $t2, nd_null
        li    $t3, 0xFE
        beq   $t2, $t3, nd_ret        # terminator TLV: no NDEF message
        addiu $t4, $t0, 1
        sltu  $t5, $t4, $a1
        beqz  $t5, nd_ret
        addu  $t5, $a0, $t4
        lbu   $t5, 0($t5)             # TLV length (1-byte form only; 0xFF means 3-byte form)
        li    $t3, 0xFF
        beq   $t5, $t3, nd_ret
        li    $t3, 0x03
        beq   $t2, $t3, nd_record
        addiu $t0, $t0, 2             # skip any other TLV (lock / memory control)
        addu  $t0, $t0, $t5
        b     nd_tlv
nd_null:
        addiu $t0, $t0, 1
        b     nd_tlv

nd_record:                            # NDEF message starts at i + 2
        addiu $t0, $t0, 2
        addiu $t1, $t0, 3             # need header, type length, payload length
        sltu  $t1, $a1, $t1
        bnez  $t1, nd_ret
        addu  $t1, $a0, $t0
        lbu   $t2, 0($t1)             # record header
        andi  $t3, $t2, 0x10          # SR: short record (1-byte payload length)
        beqz  $t3, nd_ret
        lbu   $t6, 1($t1)             # type length
        lbu   $t7, 2($t1)             # payload length
        addiu $t0, $t0, 3
        andi  $t3, $t2, 0x08          # IL: an ID length byte follows
        beqz  $t3, nd_type
        sltu  $t3, $t0, $a1
        beqz  $t3, nd_ret
        addu  $t3, $a0, $t0
        lbu   $t8, 0($t3)             # ID length, skipped with the ID after the type
        addiu $t0, $t0, 1
        b     nd_type_check
nd_type:
        move  $t8, $zero
nd_type_check:
        li    $t3, 1
        bne   $t6, $t3, nd_ret        # only 1-character types: 'U' and 'T'
        sltu  $t3, $t0, $a1
        beqz  $t3, nd_ret
        addu  $t3, $a0, $t0
        lbu   $t9, 0($t3)             # type
        addiu $t0, $t0, 1
        addu  $t0, $t0, $t8           # skip the ID
        addu  $t2, $t0, $t7           # payload end
        sltu  $t3, $a1, $t2
        beqz  $t3, nd_payload
        move  $t2, $a1                # payload cut short by what was read: decode what is there
nd_payload:
        sltu  $t3, $t0, $t2
        beqz  $t3, nd_ret             # empty payload
        addu  $t3, $a0, $t0
        lbu   $t4, 0($t3)             # first payload byte: URI prefix code / text status
        addiu $t0, $t0, 1
        move  $t1, $a2                # write pointer
        addu  $t5, $a2, $a3
        addiu $t5, $t5, -1            # last byte kept for the terminator
        li    $t3, 'U'
        beq   $t9, $t3, nd_uri
        li    $t3, 'T'
        bne   $t9, $t3, nd_ret
        andi  $t4, $t4, 0x3F          # text: skip the language code
        addu  $t0, $t0, $t4
        b     nd_copy

nd_uri:                               # copy the prefix for codes 1-6, if any
        sltiu $t3, $t4, 7
        beqz  $t3, nd_copy
        beqz  $t4, nd_copy
        la    $t3, nfc_uri_prefixes
nd_find:                              # walk to string number $t4 (1-based)
        addiu $t4, $t4, -1
        beqz  $t4, nd_prefix
nd_skip:
        lbu   $t6, 0($t3)
        addiu $t3, $t3, 1
        bnez  $t6, nd_skip
        b     nd_find
nd_prefix:
        lbu   $t6, 0($t3)
        beqz  $t6, nd_copy
        sltu  $t7, $t1, $t5
        beqz  $t7, nd_end
        sb    $t6, 0($t1)
        addiu $t1, $t1, 1
        addiu $t3, $t3, 1
        b     nd_prefix

nd_copy:                              # payload bytes, non-printables shown as '.'
        sltu  $t3, $t0, $t2
        beqz  $t3, nd_end
        sltu  $t3, $t1, $t5
        beqz  $t3, nd_end
        addu  $t3, $a0, $t0
        lbu   $t6, 0($t3)
        sltiu $t7, $t6, 32
        bnez  $t7, nd_dot
        sltiu $t7, $t6, 127
        bnez  $t7, nd_put
nd_dot:
        li    $t6, '.'
nd_put:
        sb    $t6, 0($t1)
        addiu $t1, $t1, 1
        addiu $t0, $t0, 1
        b     nd_copy
nd_end:
        sb    $zero, 0($t1)
        subu  $v0, $t1, $a2
nd_ret:
        jr    $ra

        .data
nfc_hex_digits:
        .byte '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
nfc_uri_prefixes:                     # NDEF URI prefix codes 1-6, each 0-terminated
        .byte 'h', 't', 't', 'p', ':', '/', '/', 'w', 'w', 'w', '.', 0
        .byte 'h', 't', 't', 'p', 's', ':', '/', '/', 'w', 'w', 'w', '.', 0
        .byte 'h', 't', 't', 'p', ':', '/', '/', 0
        .byte 'h', 't', 't', 'p', 's', ':', '/', '/', 0
        .byte 't', 'e', 'l', ':', 0
        .byte 'm', 'a', 'i', 'l', 't', 'o', ':', 0
