"""Generates the proportional fonts drawn by gfx_font_text (asm/gfx.asm):

  asm/titlefont.asm  "MIMIC" display font: bold, wide, 7 px tall, hand-drawn below (no deps)
  asm/retrofont.asm  80s logo font for the name: Russo One (SIL OFL 1.1, tools/fonts/) rendered
                     at 11 px, slanted and cut by a horizontal stripe
  asm/bigfont.asm    24 px clock digits rendered from Aileron Regular (CC0), bundled with
                     Pillow >= 10.1
  (the last two are only regenerated when Pillow is installed)

Run:  python3 tools/make_fonts.py        (pip install pillow to also rebuild the clock digits)

Font layout in memory (all .byte):
  header   first char, glyph count, bytes per column (1-3), max columns, gap after a glyph
           (signed: negative lets slanted glyphs overlap their neighbours' empty corners)
  glyphs   `count` x (width byte + max columns * bytes per column); bit 0 = top row.
           A width of 0 means "no glyph": the character is skipped.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ---- MIMIC display font: 7 rows, 2-px stems, wide geometric shapes ----
TITLE_GLYPHS = {
    " ": ["...", "...", "...", "...", "...", "...", "..."],
    "-": ["....", "....", "....", "####", "....", "....", "...."],
    ".": ["..", "..", "..", "..", "..", "##", "##"],
    ":": ["..", "##", "##", "..", "##", "##", ".."],
    "/": ["....##", "....##", "...##.", "..##..", ".##...", "##....", "##...."],
    "0": [".####.", "##..##", "##.###", "######", "###.##", "##..##", ".####."],
    "1": [".##", "###", ".##", ".##", ".##", ".##", ".##"],
    "2": [".####.", "##..##", "....##", "..###.", ".##...", "##....", "######"],
    "3": ["#####.", "....##", "....##", ".####.", "....##", "....##", "#####."],
    "4": ["##..##", "##..##", "##..##", "######", "....##", "....##", "....##"],
    "5": ["######", "##....", "##....", "#####.", "....##", "....##", "#####."],
    "6": [".####.", "##....", "##....", "#####.", "##..##", "##..##", ".####."],
    "7": ["######", "....##", "...##.", "..##..", "..##..", "..##..", "..##.."],
    "8": [".####.", "##..##", "##..##", ".####.", "##..##", "##..##", ".####."],
    "9": [".####.", "##..##", "##..##", ".#####", "....##", "....##", ".####."],
    "A": [".####.", "##..##", "##..##", "######", "##..##", "##..##", "##..##"],
    "B": ["#####.", "##..##", "##..##", "#####.", "##..##", "##..##", "#####."],
    "C": [".#####", "##....", "##....", "##....", "##....", "##....", ".#####"],
    "D": ["#####.", "##..##", "##..##", "##..##", "##..##", "##..##", "#####."],
    "E": ["######", "##....", "##....", "#####.", "##....", "##....", "######"],
    "F": ["######", "##....", "##....", "#####.", "##....", "##....", "##...."],
    "G": [".#####", "##....", "##....", "##.###", "##..##", "##..##", ".#####"],
    "H": ["##..##", "##..##", "##..##", "######", "##..##", "##..##", "##..##"],
    "I": ["##", "##", "##", "##", "##", "##", "##"],
    "J": ["....##", "....##", "....##", "....##", "....##", "##..##", ".####."],
    "K": ["##..##", "##.##.", "####..", "###...", "####..", "##.##.", "##..##"],
    "L": ["##....", "##....", "##....", "##....", "##....", "##....", "######"],
    "M": ["##....##", "###..###", "########", "##.##.##", "##....##", "##....##", "##....##"],
    "N": ["##...##", "###..##", "####.##", "##.####", "##..###", "##...##", "##...##"],
    "O": [".####.", "##..##", "##..##", "##..##", "##..##", "##..##", ".####."],
    "P": ["#####.", "##..##", "##..##", "#####.", "##....", "##....", "##...."],
    "Q": [".####.", "##..##", "##..##", "##..##", "##.###", "##..##", ".#####"],
    "R": ["#####.", "##..##", "##..##", "#####.", "##.##.", "##..##", "##..##"],
    "S": [".#####", "##....", "##....", ".####.", "....##", "....##", "#####."],
    "T": ["######", "..##..", "..##..", "..##..", "..##..", "..##..", "..##.."],
    "U": ["##..##", "##..##", "##..##", "##..##", "##..##", "##..##", ".####."],
    "V": ["##..##", "##..##", "##..##", "##..##", "##..##", ".####.", "..##.."],
    "W": ["##....##", "##....##", "##....##", "##.##.##", "########", "###..###", "##....##"],
    "X": ["##..##", "##..##", ".####.", "..##..", ".####.", "##..##", "##..##"],
    "Y": ["##..##", "##..##", "##..##", ".####.", "..##..", "..##..", "..##.."],
    "Z": ["######", "....##", "...##.", "..##..", ".##...", "##....", "######"],
}


# ---- 80s logo font: Russo One (SIL OFL 1.1, tools/fonts/), slanted and cut by a stripe ----
RETRO_TTF = os.path.join(ROOT, "tools", "fonts", "RussoOne-Regular.ttf")
RETRO_SIZE = 15        # px; gives 11-row capitals
RETRO_STRIPES = {7}    # rows cut out, like an 80s chrome logo
RETRO_SLANT = 3        # pixels the top leans right of the bottom
RETRO_GAP = 1 - RETRO_SLANT  # negative: slanted glyphs tuck into each other's empty corners


def retro_glyphs():
    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.truetype(RETRO_TTF, RETRO_SIZE)

    def render(ch):
        img = Image.new("L", (40, 40), 0)
        ImageDraw.Draw(img).text((4, 4), ch, font=font, fill=255)
        return img.load()

    ref = render("H")  # capital height band: H's first to last inked row
    band = [y for y in range(40) if any(ref[x, y] >= 128 for x in range(40))]
    top, rows = band[0], band[-1] - band[0] + 1
    glyphs = {}
    for code in range(32, ord("Z") + 1):
        ch = chr(code)
        px = render(ch)
        cols = [x for x in range(40) if any(px[x, y] >= 128 for y in range(top, top + rows))]
        if not cols:  # space and anything without ink in the band
            glyphs[ch] = ["......."] * rows  # 7 columns: ~5 px of space after the negative gap
            continue
        out = []
        for y in range(rows):
            shift = (rows - 1 - y) * RETRO_SLANT // (rows - 1)
            line = "".join("#" if px[x, top + y] >= 128 else "." for x in range(cols[0], cols[-1] + 1))
            line = "." * shift + line + "." * (RETRO_SLANT - shift)
            out.append("." * len(line) if y in RETRO_STRIPES else line)
        glyphs[ch] = out
    return glyphs, rows


def emit(path, label, header_comment, glyphs, first, count, rows, gap):
    """glyphs: char -> list of `rows` strings ('#' = on). Writes one .asm font file."""
    bpc = (rows + 7) // 8
    maxw = max(len(g[0]) for g in glyphs.values())
    lines = [f"# {os.path.basename(path)} - {header_comment}", "#",
             "# GENERATED by tools/make_fonts.py - edit the glyphs there, not here.",
             "# Format: see tools/make_fonts.py (header, then width byte + column bytes per glyph).",
             "", "        .data", f"{label}:",
             f"        .byte {first}, {count}, {bpc}, {maxw}, {gap}    # first, count, bytes/column, max width, gap"]
    for code in range(first, first + count):
        ch = chr(code)
        g = glyphs.get(ch)
        if g is None:
            lines.append(f"        .byte 0{', 0' * (maxw * bpc)}    # {code} (none)")
            continue
        assert len(g) == rows and all(len(r) == len(g[0]) for r in g), ch
        width = len(g[0])
        data = [width]
        for x in range(maxw):
            bits = sum(1 << y for y in range(rows) if x < width and g[y][x] == "#")
            data += [(bits >> (8 * k)) & 0xFF for k in range(bpc)]
        lines.append(f"        # {code} '{ch}'")
        lines += [f"        #   {r}" for r in g]
        for i in range(0, len(data), 16):
            lines.append("        .byte " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]))
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", os.path.relpath(path, ROOT))


BIG_STRIPES = {15, 18, 20}  # rows cut out of the clock digits: the logo's / sun's 80s stripes,
                            # getting closer together towards the bottom


def big_digits():
    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.load_default(size=32)  # Aileron Regular
    top, rows = 9, 24

    def render(ch):
        img = Image.new("L", (40, 40), 0)
        ImageDraw.Draw(img).text((0, 0), ch, font=font, fill=255)
        px = img.load()
        cols = [x for x in range(40) if any(px[x, y] >= 128 for y in range(top, top + rows))]
        return px, cols[0], cols[-1]

    # Digits share one cell width (glyph centred) so the clock doesn't shift as the time changes.
    digit_w = max(render(d)[2] - render(d)[1] + 1 for d in "0123456789")
    glyphs = {}
    for ch in "0123456789:":
        px, x0, x1 = render(ch)
        width = x1 - x0 + 1
        if ch.isdigit():
            x0 -= (digit_w - width) // 2
            width = digit_w
        on = lambda x, y: 0 <= x0 + x < 40 and px[x0 + x, top + y] >= 128  # noqa: E731
        glyphs[ch] = ["".join("#" if on(x, y) and y not in BIG_STRIPES else "." for x in range(width))
                      for y in range(rows)]
    return glyphs


emit(os.path.join(ROOT, "asm", "titlefont.asm"), "font_title",
     "MIMIC display font (bold, wide, 7 px tall), ' ' to 'Z'",
     TITLE_GLYPHS, 32, ord("Z") - 32 + 1, 7, 2)
try:
    retro, retro_rows = retro_glyphs()
    emit(os.path.join(ROOT, "asm", "retrofont.asm"), "font_retro",
         f"80s logo font: Russo One (SIL OFL 1.1), slanted and striped, {retro_rows} px, ' ' to 'Z'",
         retro, 32, ord("Z") - 32 + 1, retro_rows, RETRO_GAP)
    emit(os.path.join(ROOT, "asm", "bigfont.asm"), "bigfont",
         "24 px clock digits '0'-'9' and ':' (Aileron Regular, CC0, via Pillow)",
         big_digits(), ord("0"), 11, 24, 3)
except ImportError:
    print("Pillow not installed: asm/retrofont.asm and asm/bigfont.asm left unchanged")
