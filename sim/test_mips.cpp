// Checks the MIPS assembler + emulator, and that the MIPS versions of rf_codec / rf_pulse give
// exactly the same results as the original C++ implementations (copied below as references).
#include <Arduino.h>

#include <memory>
#include <random>

#include <Adafruit_GFX.h>

#include "mips_gfx.h"
#include "mips_vm.h"
#include "nfc_card.h"
#include "rf_codec.h"
#include "rf_pulse.h"

HardwareSerial Serial;

static int gFails = 0;
#define CHECK(cond, ...)                                  \
  do {                                                    \
    if (!(cond)) {                                        \
      gFails++;                                           \
      printf("FAIL %s:%d: ", __FILE__, __LINE__);         \
      printf(__VA_ARGS__);                                \
      printf("\n");                                       \
    }                                                     \
  } while (0)

// ---- reference implementations: the pre-MIPS C++ ----
namespace Ref {
size_t encode(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t len, uint8_t *out, size_t outMax) {
  const size_t total = RfCodec::OVERHEAD + len;
  if (total > outMax || total > RF_MAX_PACKET) return 0;
  out[0] = RfCodec::MAGIC;
  out[1] = RfCodec::VERSION;
  out[2] = type;
  out[3] = seq;
  out[4] = len;
  for (uint8_t i = 0; i < len; i++) out[RfCodec::HEADER_LEN + i] = payload[i];
  uint8_t sum = 0;
  for (size_t i = 0; i < total - 1; i++) sum += out[i];
  out[total - 1] = (uint8_t)(0 - sum);
  return total;
}
bool decode(const uint8_t *data, size_t len, RfCodec::Frame &out) {
  if (len < RfCodec::OVERHEAD) return false;
  if (data[0] != RfCodec::MAGIC || data[1] != RfCodec::VERSION) return false;
  const uint8_t n = data[4];
  if (len != RfCodec::OVERHEAD + n || n > RF_MAX_PACKET) return false;
  uint8_t sum = 0;
  for (size_t i = 0; i < len; i++) sum += data[i];
  if (sum != 0) return false;
  out.type = data[2];
  out.seq = data[3];
  out.len = n;
  for (uint8_t i = 0; i < n; i++) out.payload[i] = data[RfCodec::HEADER_LEN + i];
  return true;
}
size_t build(const uint32_t *edgeUs, const uint8_t *level, size_t edges, uint16_t *out, size_t outMax) {
  size_t start = 0;
  while (start < edges && level[start] != 1) start++;
  if (start + 1 >= edges) return 0;
  size_t n = 0;
  for (size_t i = start; i + 1 < edges && n < outMax; i++) {
    if (level[i + 1] == level[i]) break;
    const uint32_t d = edgeUs[i + 1] - edgeUs[i];
    out[n++] = d > 65535 ? 65535 : (uint16_t)d;
  }
  if (n > 0 && (n & 1) == 0) n--;
  return n;
}
bool plausible(const uint16_t *d, size_t count) {
  if (count < RF_RAW_MIN_PULSES) return false;
  size_t good = 0;
  for (size_t i = 0; i < count; i++)
    if (d[i] >= RF_RAW_MIN_PULSE_US) good++;
  return good * 10 >= count * 7;
}
uint32_t totalUs(const uint16_t *d, size_t count) {
  uint32_t sum = 0;
  for (size_t i = 0; i < count; i++) sum += d[i];
  return sum;
}
}  // namespace Ref

// Assembles `src` into a fresh CPU and runs from `entry` with $a0/$a1 set; returns $v0.
static uint32_t runSnippet(const char *src, uint32_t a0 = 0, uint32_t a1 = 0, Mips::Fault *fault = nullptr) {
  auto cpu = std::make_unique<Mips::Cpu>();
  Mips::Program prog;
  char err[96];
  if (!Mips::assemble(src, cpu->mem, Mips::VM_MEM_SIZE, prog, err, sizeof(err))) {
    CHECK(false, "assemble: %s", err);
    return 0;
  }
  uint32_t entry = 0;
  Mips::findLabel(prog, "main", entry);
  memset(cpu->reg, 0, sizeof(cpu->reg));
  cpu->reg[4] = a0;
  cpu->reg[5] = a1;
  cpu->reg[29] = Mips::VM_MEM_SIZE - 64;
  cpu->reg[31] = Mips::RETURN_ADDR;
  cpu->pc = entry;
  const Mips::Fault f = Mips::run(*cpu);
  if (fault) *fault = f;
  else CHECK(f == Mips::Fault::None, "fault %s", Mips::faultName(f));
  return cpu->reg[2];
}

static void testEncodings() {
  // Known-good MIPS32 machine code (as produced by GNU as / MARS).
  struct { const char *src; uint32_t word; } cases[] = {
      {"addiu $sp, $sp, -16", 0x27BDFFF0}, {"jr $ra", 0x03E00008},
      {"lw $t0, 4($sp)", 0x8FA80004},      {"sw $ra, 12($sp)", 0xAFBF000C},
      {"addu $v0, $a0, $a1", 0x00851021},  {"sll $t1, $t2, 3", 0x000A48C0},
      {"lui $at, 0x1001", 0x3C011001},     {"ori $t0, $t0, 0xFFFF", 0x3508FFFF},
      {"mul $t2, $t2, $t3", 0x714B5002},   {"mflo $v0", 0x00001012},
      {"sllv $t0, $t1, $t2", 0x01494004},  {"bltz $a0, 0", 0x0480FFFF},
      {"sb $t4, 5($t3)", 0xA16C0005},      {"lhu $t4, 0($t3)", 0x956C0000},
      {"jalr $t9", 0x0320F809},            {"nop", 0x00000000},
  };
  for (auto &c : cases) {
    uint8_t mem[Mips::VM_MEM_SIZE];
    Mips::Program prog;
    char err[96];
    const bool ok = Mips::assemble(c.src, mem, sizeof(mem), prog, err, sizeof(err));
    uint32_t w;
    memcpy(&w, mem, 4);
    CHECK(ok && w == c.word, "'%s' -> 0x%08X, want 0x%08X %s", c.src, w, c.word, ok ? "" : err);
  }
  // Labels, j/jal encoding and branch offsets.
  uint8_t mem[Mips::VM_MEM_SIZE];
  Mips::Program prog;
  char err[96];
  CHECK(Mips::assemble("top: beq $0, $0, top\n j top\n jal end\nend: bne $t0, $t1, top", mem, sizeof(mem), prog,
                       err, sizeof(err)), "%s", err);
  uint32_t w[4];
  memcpy(w, mem, sizeof(w));
  CHECK(w[0] == 0x1000FFFF && w[1] == 0x08000000 && w[2] == 0x0C000003 && w[3] == 0x1509FFFC,
        "label encodings %08X %08X %08X %08X", w[0], w[1], w[2], w[3]);
  // .hex packs bytes.
  CHECK(Mips::assemble(".data\nx: .hex 7F00A5\n", mem, sizeof(mem), prog, err, sizeof(err)) &&
            mem[Mips::DATA_BASE] == 0x7F && mem[Mips::DATA_BASE + 1] == 0x00 && mem[Mips::DATA_BASE + 2] == 0xA5,
        ".hex: %s", err);
  CHECK(!Mips::assemble(".data\n.hex 7F0\n", mem, sizeof(mem), prog, err, sizeof(err)), ".hex odd digits accepted");
  // Errors name the line.
  CHECK(!Mips::assemble("nop\n addi $t0, $t0, 40000\n", mem, sizeof(mem), prog, err, sizeof(err)) &&
            strncmp(err, "line 2:", 7) == 0, "range error: %s", err);
  CHECK(!Mips::assemble(".file a.asm\nnop\n.text\n.file b.asm\nnop\nbad $t0\n", mem, sizeof(mem), prog, err,
                        sizeof(err)) && strncmp(err, "b.asm:2:", 8) == 0, "file:line error: %s", err);
  CHECK(!Mips::assemble("bogus $t0\n", mem, sizeof(mem), prog, err, sizeof(err)) && strstr(err, "bogus"),
        "unknown op error: %s", err);
  CHECK(!Mips::assemble("b nowhere\n", mem, sizeof(mem), prog, err, sizeof(err)) && strstr(err, "nowhere"),
        "missing label error: %s", err);
}

static void testExecution() {
  // Recursive factorial: jal, stack frames, mul, pseudo branches.
  const char *fact = R"(
main:   addiu $sp, $sp, -8
        sw    $ra, 4($sp)
        sw    $a0, 0($sp)
        li    $v0, 1
        ble   $a0, $v0, done      # n <= 1 -> 1
        addiu $a0, $a0, -1
        jal   main
        lw    $a0, 0($sp)
        mul   $v0, $v0, $a0
done:   lw    $ra, 4($sp)
        addiu $sp, $sp, 8
        jr    $ra
)";
  CHECK(runSnippet(fact, 10) == 3628800, "10! = %u", runSnippet(fact, 10));

  // .data, la, .word, lw loop, div/mfhi, li with a 32-bit value, signed compare.
  const char *data = R"(
        .data
nums:   .word 7, -3, 100000, 0x7FFFFFFF
        .eqv COUNT 4
        .text
main:   la    $t0, nums
        li    $t1, COUNT
        move  $v0, $zero
loop:   lw    $t2, 0($t0)
        addu  $v0, $v0, $t2
        addiu $t0, $t0, 4
        addiu $t1, $t1, -1
        bnez  $t1, loop
        li    $t3, 0x12345678
        divu  $t3, $a0
        mfhi  $t4                 # 0x12345678 % a0
        addu  $v0, $v0, $t4
        li    $t5, -1
        slt   $t6, $t5, $zero     # 1 (signed)
        sltu  $t7, $t5, $zero     # 0 (unsigned)
        addu  $v0, $v0, $t6
        addu  $v0, $v0, $t7
        jr    $ra
)";
  const uint32_t want = 7u - 3u + 100000u + 0x7FFFFFFFu + (0x12345678u % 1000u) + 1u;
  CHECK(runSnippet(data, 1000) == want, "data test %u want %u", runSnippet(data, 1000), want);

  // Faults are caught, not crashes.
  Mips::Fault f;
  runSnippet("main: lw $t0, 0x7FF0($zero)\n lw $v0, 0x7FF0($t0)\n jr $ra", 0, 0, &f);
  CHECK(f == Mips::Fault::BadAddress, "out-of-range load gave %s", Mips::faultName(f));
  runSnippet("main: b main", 0, 0, &f);
  CHECK(f == Mips::Fault::StepLimit, "infinite loop gave %s", Mips::faultName(f));
  runSnippet("main: li $t0, 0x7FFFFFFF\n addi $v0, $t0, 1\n jr $ra", 0, 0, &f);
  CHECK(f == Mips::Fault::Overflow, "overflow gave %s", Mips::faultName(f));
  runSnippet("main: lw $v0, 2($sp)\n jr $ra", 0, 0, &f);
  CHECK(f == Mips::Fault::Unaligned, "unaligned gave %s", Mips::faultName(f));
}

static void testCodec(std::mt19937 &rng) {
  CHECK(Mips::ready(), "built-in program did not assemble");
  for (int iter = 0; iter < 3000; iter++) {
    uint8_t payload[255];
    const uint8_t len = rng() % 70;  // crosses the RF_MAX_PACKET limit
    for (int i = 0; i < len; i++) payload[i] = rng();
    const uint8_t type = rng(), seq = rng();
    const size_t outMax = rng() % 80;
    uint8_t a[RF_MAX_PACKET + 8] = {0}, b[RF_MAX_PACKET + 8] = {0};
    const size_t na = RfCodec::encode(type, seq, payload, len, a, outMax);
    const size_t nb = Ref::encode(type, seq, payload, len, b, outMax);
    CHECK(na == nb && memcmp(a, b, nb) == 0, "encode len=%u outMax=%zu: %zu vs %zu", len, outMax, na, nb);

    // Decode valid frames and corrupted / random ones.
    uint8_t pkt[RF_MAX_PACKET + 8];
    size_t plen = nb;
    memcpy(pkt, b, nb);
    switch (rng() % 4) {
      case 0: break;
      case 1: if (plen) pkt[rng() % plen] ^= 1 << (rng() % 8); break;
      case 2: plen = rng() % sizeof(pkt); for (size_t i = 0; i < plen; i++) pkt[i] = rng(); break;
      case 3: if (plen) plen--; break;
    }
    RfCodec::Frame fa, fb;
    const bool da = RfCodec::decode(pkt, plen, fa), db = Ref::decode(pkt, plen, fb);
    CHECK(da == db, "decode result %d vs %d (len %zu)", da, db, plen);
    if (da && db)
      CHECK(fa.type == fb.type && fa.seq == fb.seq && fa.len == fb.len && !memcmp(fa.payload, fb.payload, fa.len),
            "decode fields differ");
  }
}

static void testPulse(std::mt19937 &rng) {
  static uint32_t edgeUs[RF_RAW_MAX_PULSES + 1];
  static uint8_t level[RF_RAW_MAX_PULSES + 1];
  static uint16_t a[RF_RAW_MAX_PULSES], b[RF_RAW_MAX_PULSES];
  uint32_t maxSteps = 0;
  for (int iter = 0; iter < 2000; iter++) {
    const size_t edges = rng() % (RF_RAW_MAX_PULSES + 2);
    uint32_t t = rng();  // includes micros() wrap-around
    uint8_t lv = rng() % 2;
    for (size_t i = 0; i < edges; i++) {
      edgeUs[i] = t;
      level[i] = lv;
      const int kind = rng() % 20;
      t += kind == 0 ? 70000 + rng() % 100000 : kind < 4 ? rng() % 80 : 80 + rng() % 2000;
      if (rng() % 300) lv ^= 1;  // occasionally a "missed" edge
    }
    const size_t outMax = rng() % 3 ? RF_RAW_MAX_PULSES : rng() % 50;
    const size_t na = RfPulse::build(edgeUs, level, edges, a, outMax);
    maxSteps = Mips::lastSteps() > maxSteps ? Mips::lastSteps() : maxSteps;
    const size_t nb = Ref::build(edgeUs, level, edges, b, outMax);
    CHECK(na == nb && memcmp(a, b, nb * 2) == 0, "build edges=%zu outMax=%zu: %zu vs %zu", edges, outMax, na, nb);
    CHECK(RfPulse::plausible(b, nb) == Ref::plausible(b, nb), "plausible differs (count %zu)", nb);
    CHECK(RfPulse::totalUs(b, nb) == Ref::totalUs(b, nb), "totalUs differs");
  }
  printf("worst-case rf_pulse_build: %u MIPS instructions\n", maxSteps);
}

// Reference renderer: the Adafruit GFX library the firmware used before, drawing into the same
// SSD1306 page layout the MIPS framebuffer uses.
class RefPanel : public Adafruit_GFX {
 public:
  uint8_t buf[MipsGfx::FRAME_BYTES] = {0};
  RefPanel() : Adafruit_GFX(OLED_WIDTH, OLED_HEIGHT) { setTextWrap(false); }
  void drawPixel(int16_t x, int16_t y, uint16_t c) override {
    if (x < 0 || y < 0 || x >= OLED_WIDTH || y >= OLED_HEIGHT) return;
    uint8_t &b = buf[x + (y / 8) * OLED_WIDTH];
    const uint8_t m = 1 << (y & 7);
    b = c == 2 ? b ^ m : c ? b | m : b & ~m;
  }
  // Adafruit_SSD1306 overrides these: a zero/negative length draws nothing (plain GFX would
  // draw a 2-pixel stub via writeLine).
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) override {
    for (int i = 0; i < w; i++) drawPixel(x + i, y, c);
  }
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) override {
    for (int i = 0; i < h; i++) drawPixel(x, y + i, c);
  }
};

static void testGfx(std::mt19937 &rng) {
  auto ref = std::make_unique<RefPanel>();
  uint8_t got[MipsGfx::FRAME_BYTES];
  MipsGfx::clear();
  uint32_t worst = 0;
  for (int iter = 0; iter < 600; iter++) {
    const int x = (int)(rng() % 160) - 16, y = (int)(rng() % 90) - 13;
    const int w = rng() % 140, h = rng() % 70;
    const uint8_t color = rng() % 3;
    switch (rng() % 5) {
      case 0: MipsGfx::fillRect(x, y, w, h, color); ref->fillRect(x, y, w, h, color); break;
      case 1: MipsGfx::drawRect(x, y, w, h, color); ref->drawRect(x, y, w, h, color); break;
      case 2: MipsGfx::fillRect(x, y, w, 1, color); ref->drawFastHLine(x, y, w, color); break;
      case 3: {
        if (rng() % 50 == 0) {
          MipsGfx::clear();
          ref->fillScreen(0);
          break;
        }
        char str[24];
        const int n = rng() % 23;
        for (int i = 0; i < n; i++) str[i] = 32 + rng() % 95;  // printable ASCII
        str[n] = 0;
        const int size = 1 + rng() % 3;  // the home-screen clock uses size 3
        const uint8_t c = rng() % 2;  // text is only ever drawn white or black
        const int endX = MipsGfx::text(x, y, str, size, c);
        worst = Mips::lastSteps() > worst ? Mips::lastSteps() : worst;
        ref->setCursor(x, y);
        ref->setTextSize(size);
        ref->setTextColor(c);
        ref->print(str);
        CHECK(endX == ref->getCursorX(), "text end x %d vs %d", endX, ref->getCursorX());
        break;
      }
      case 4: MipsGfx::fillRect(x, y, 1, h, color); ref->drawFastVLine(x, y, h, color); break;
    }
    MipsGfx::copyFrame(got);
    if (memcmp(got, ref->buf, sizeof(got)) != 0) {
      CHECK(false, "framebuffer differs from Adafruit GFX after op %d", iter);
      return;
    }
  }
  // Proportional fonts: every set bit of each glyph column becomes exactly one lit pixel, and
  // the returned x is the sum of glyph widths + gaps. Unknown characters are skipped.
  for (const char *font : {MipsGfx::FONT_BIG, MipsGfx::FONT_TITLE, MipsGfx::FONT_RETRO}) {
    const char *text = font == MipsGfx::FONT_BIG ? "10:08" : "MIMIC MK1 ~";
    MipsGfx::clear();
    const int endX = MipsGfx::fontText(3, 5, text, 1, font);
    MipsGfx::copyFrame(got);
    uint32_t base = 0;
    CHECK(Mips::addressOf(font, base), "no %s label", font);
    uint8_t hdr[5];
    Mips::get(base, hdr, sizeof(hdr));
    const int stride = 1 + hdr[2] * hdr[3];
    int want = 0, wantX = 3;
    for (const char *c = text; *c; c++) {
      const int idx = (uint8_t)*c - hdr[0];
      if (idx < 0 || idx >= hdr[1]) continue;
      uint8_t g[1 + 3 * 32];
      Mips::get(base + 5 + idx * stride, g, stride);
      if (!g[0]) continue;
      for (int i = 0; i < g[0] * hdr[2]; i++) want += __builtin_popcount(g[1 + i]);
      wantX += g[0] + (int8_t)hdr[4];
    }
    int lit = 0;
    for (uint8_t b : got) lit += __builtin_popcount(b);
    CHECK(lit == want && endX == wantX, "%s: %d px (want %d), end x %d (want %d)", font, lit, want, endX, wantX);
    CHECK(lit > 0, "%s drew nothing", font);
  }
  CHECK((got[3 + 5 / 8 * OLED_WIDTH] & 0x1F) == 0 && got[2] == 0, "big text drew left of/above its origin");

  printf("worst-case gfx_text call: %u MIPS instructions\n", worst);
}

// asm/nfc.asm: UID text, card type, NDEF URI/text decode, and staying inside its buffers.
static void testNfc() {
  NfcCard c;
  const uint8_t uid[] = {0x04, 0xA2, 0x3B, 0x5C, 0x6D, 0x7E, 0x80};
  memcpy(c.uid, uid, 7);
  c.uidLen = 7;
  char hex[24];
  CHECK(NfcCardInfo::uidText(c, hex, sizeof(hex)) && !strcmp(hex, "04:A2:3B:5C:6D:7E:80"), "uid hex: %s", hex);

  struct { uint8_t len, cc, want; } kTypes[] = {{4, 0, NFC_TYPE_CLASSIC}, {7, 0, NFC_TYPE_UNKNOWN},
      {7, 0x06, NFC_TYPE_ULTRALIGHT}, {7, 0x12, NFC_TYPE_NTAG213}, {7, 0x3E, NFC_TYPE_NTAG215},
      {7, 0x6D, NFC_TYPE_NTAG216}, {7, 0x7F, NFC_TYPE_TYPE2}};
  for (auto &t : kTypes) {
    c.uidLen = t.len;
    CHECK(NfcCardInfo::process(c, t.cc, nullptr, 0) && c.type == t.want, "classify %u/%02X -> %u", t.len, t.cc, c.type);
  }

  // Lock-control TLV, then an NDEF URI record (https://) with an ID field, then the terminator.
  const uint8_t uri[] = {0x01, 0x03, 0xA0, 0x0C, 0x34, 0x03, 0x0C, 0xD9, 0x01, 0x06, 0x01, 'U', 0x07,
                         0x04, 'a', '.', 'b', '/', 'c', 0xFE};
  CHECK(NfcCardInfo::process(c, 0x12, uri, sizeof(uri)) && !strcmp(c.ndef, "https://a.b/c"), "uri: %s", c.ndef);
  // Text record "en" + "Hi\x01" (control byte shown as '.').
  const uint8_t text[] = {0x00, 0x03, 0x0A, 0xD1, 0x01, 0x06, 'T', 0x02, 'e', 'n', 'H', 'i', 0x01, 0xFE};
  CHECK(NfcCardInfo::process(c, 0x12, text, sizeof(text)) && !strcmp(c.ndef, "Hi."), "text: %s", c.ndef);
  // Blank tag, unsupported type, long (non-SR) record: no text.
  const uint8_t blank[] = {0x03, 0x00, 0xFE, 0, 0, 0, 0, 0};
  const uint8_t mime[] = {0x03, 0x08, 0xD2, 0x03, 0x01, 'a', '/', 'b', 'x', 0xFE};
  const uint8_t lng[] = {0x03, 0x0A, 0xC1, 0x01, 0, 0, 0, 2, 'U', 0x04, 'x', 0xFE};
  for (auto *d : {blank, mime, lng}) {
    CHECK(NfcCardInfo::process(c, 0x12, d, 8) && c.ndef[0] == 0, "no-ndef case gave: %s", c.ndef);
  }
  // Payload longer than what was read, and longer than the output: cut, still terminated.
  uint8_t big[60] = {0x03, 0xFE - 1, 0xD1, 0x01, 0xFA, 'U', 0x00};
  for (int i = 7; i < 60; i++) big[i] = 'a' + i % 26;
  CHECK(NfcCardInfo::process(c, 0x12, big, sizeof(big)) && strlen(c.ndef) == NFC_NDEF_MAX, "cut: %zu", strlen(c.ndef));
}

int main() {
  std::mt19937 rng(12345);
  testEncodings();
  testExecution();
  testCodec(rng);
  testPulse(rng);
  testGfx(rng);
  testNfc();
  if (gFails) {
    printf("%d check(s) FAILED\n", gFails);
    return 1;
  }
  puts("all MIPS tests passed");
  return 0;
}
