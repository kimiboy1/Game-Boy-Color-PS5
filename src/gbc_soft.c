/* Game Boy / GBC soft core — compact CPU + PPU (alpha, freestanding). */
#include "gbc_soft.h"
#include "gbc_config.h"
#include "core.h"
#include "libc_stubs.h"
typedef signed char s8;

#define GBC_W 160
#define GBC_H 144
#define ROM_CAP (4 * 1024 * 1024)

static u8 rom[ROM_CAP];
static int rom_len;
static u8 vram[0x4000]; /* 2 banks x 0x2000 CGB */
static u8 vbk;
static u8 bgpi, obpi;
static u8 bg_pal[64]; /* 8*4*2 bytes RGB555 little */
static u8 ob_pal[64];
static int cgb_mode;
static int hdma_active;
static u16 hdma_src;
static u16 hdma_dst;
static int hdma_len; /* bytes remaining */
static u8 joyp_prev;
static int rom_bank_mask;
static int apu_sample_phase;
static int apu_vol;
static int apu_period;
static int apu_ch1_on;
static int apu_ch2_on;
static int apu_ch2_phase;
static int apu_ch2_period;
static int apu_ch2_vol;
static int apu_master;
static int apu_wave_on;
static int apu_wave_phase;
static int apu_wave_period;
static int apu_wave_vol_code; /* 0 silent,1 full,2 half,3 quarter */
static u8  wave_ram[16];
static int apu_noise_on;
static int apu_noise_vol;
static u16 apu_lfsr;
static int apu_noise_period;
static int apu_noise_phase;

static u8 wram[0x8000]; /* 8 x 0x1000 CGB */
static u8 svbk;
static u8 oam[0xA0];
static u8 hram[0x80];
static u8 io[0x80];
static u8 ie_reg;
static u8 ime;
static u8 halt;

static u16 AF, BC, DE, HL, SP, PC;
static int cycles;
static int frame_done;
static int frame_cyc;
static int key1_armed;
static u16 div_counter;
static u16 tima_counter;
static u8 joyp_buttons;
static u8 joyp_dpad;
static int banking_mode;

static u32 fb32[GBC_W * GBC_H];
static char rom_title[17];

#define A  ((u8)(AF >> 8))
#define F  ((u8)(AF & 0xFF))
#define B  ((u8)(BC >> 8))
#define C  ((u8)(BC & 0xFF))
#define D  ((u8)(DE >> 8))
#define E  ((u8)(DE & 0xFF))
#define H  ((u8)(HL >> 8))
#define L  ((u8)(HL & 0xFF))
#define SETA(v) (AF = (u16)(((v) << 8) | (AF & 0xFF)))
#define SETF(v) (AF = (u16)((AF & 0xFF00) | ((v) & 0xFF)))
#define SETB(v) (BC = (u16)(((v) << 8) | (BC & 0xFF)))
#define SETC(v) (BC = (u16)((BC & 0xFF00) | ((v) & 0xFF)))
#define SETD(v) (DE = (u16)(((v) << 8) | (DE & 0xFF)))
#define SETE(v) (DE = (u16)((DE & 0xFF00) | ((v) & 0xFF)))
#define SETH(v) (HL = (u16)(((v) << 8) | (HL & 0xFF)))
#define SETL(v) (HL = (u16)((HL & 0xFF00) | ((v) & 0xFF)))

#define ZF 0x80
#define NF 0x40
#define HF 0x20
#define CF 0x10

/* MBC1-ish */
static int mbc_type;
static int rom_bank = 1;
static int ram_bank;
static int ram_enable;
static u8 eram[0x8000];


static u8 mem_read(u16 addr);
static void mem_write(u16 addr, u8 v);

static void read_title(void)
{
  int i, j = 0;
  rom_title[0] = 0;
  if (rom_len < 0x144) return;
  for (i = 0; i < 15 && j < 15; i++) {
    char c = (char)rom[0x134 + i];
    if (!c) break;
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      rom_title[j++] = c;
    else if (c == ' ' || c == '-')
      rom_title[j++] = ' ';
  }
  rom_title[j] = 0;
}

static u8 mem_read(u16 addr)
{
  if (addr < 0x4000) return rom[addr];
  if (addr < 0x8000) {
    int bank = rom_bank & (rom_bank_mask ? rom_bank_mask : 0x1FF);
    int off;
    /* MBC1-3: bank 0 in 4000-7FFF maps to 1; MBC5 allows 0 */
    if (mbc_type < 5 && bank == 0) bank = 1;
    off = bank * 0x4000 + (addr - 0x4000);
    if (off >= 0 && off < rom_len) return rom[off];
    if (off >= 0 && off < ROM_CAP) return rom[off];
    return 0xFF;
  }
  if (addr < 0xA000) return vram[(vbk & 1) * 0x2000 + (addr - 0x8000)];
  if (addr < 0xC000) {
    if (!ram_enable && mbc_type == 0) return 0xFF;
    return eram[(ram_bank * 0x2000 + (addr - 0xA000)) & 0x7FFF];
  }
  if (addr < 0xD000) return wram[addr - 0xC000]; /* bank 0 */
  if (addr < 0xE000) {
    int b = svbk & 7; if (b == 0) b = 1;
    return wram[b * 0x1000 + (addr - 0xD000)];
  }
  if (addr < 0xFE00) return wram[addr - 0xE000]; /* echo bank0 */
  if (addr < 0xFEA0) return oam[addr - 0xFE00];
  if (addr < 0xFF00) return 0xFF;
  if (addr < 0xFF80) {
    if (addr == 0xFF00) {
      u8 sel = io[0x00] | 0xC0;
      u8 out = 0xCF;
      if (!(sel & 0x20)) out = (u8)(0xC0 | 0x20 | (joyp_buttons & 0x0F));
      if (!(sel & 0x10)) out = (u8)(0xC0 | 0x10 | (joyp_dpad & 0x0F));
      if ((sel & 0x30) == 0x30) out = 0xFF;
      return out;
    }
    return io[addr - 0xFF00];
  }
  if (addr < 0xFFFF) return hram[addr - 0xFF80];
  return ie_reg;
}

static void hdma_gdma(void)
{
  while (hdma_len > 0) {
    int i, n = hdma_len > 16 ? 16 : hdma_len;
    for (i = 0; i < n; i++) {
      u8 v = mem_read(hdma_src);
      if (hdma_dst >= 0x8000 && hdma_dst < 0xA000)
        vram[(vbk & 1) * 0x2000 + (hdma_dst - 0x8000)] = v;
      else if (hdma_dst >= 0x8000 && hdma_dst < 0xA000)
        vram[hdma_dst - 0x8000] = v;
      else {
        /* only VRAM targets expected */
      }
      hdma_src++;
      hdma_dst++;
      if (hdma_dst >= 0xA000) hdma_dst = 0x8000;
    }
    hdma_len -= n;
  }
  hdma_active = 0;
  io[0x55] = 0xFF;
}

static void hdma_hblank_tick(void)
{
  int i, n;
  if (!hdma_active || hdma_len <= 0) return;
  n = hdma_len > 16 ? 16 : hdma_len;
  for (i = 0; i < n; i++) {
    u8 v = mem_read(hdma_src);
    if (hdma_dst >= 0x8000 && hdma_dst < 0xA000)
      vram[(vbk & 1) * 0x2000 + (hdma_dst - 0x8000)] = v;
    hdma_src++;
    hdma_dst++;
    if (hdma_dst >= 0xA000) hdma_dst = 0x8000;
  }
  hdma_len -= n;
  if (hdma_len <= 0) {
    hdma_active = 0;
    io[0x55] = 0xFF;
  } else {
    io[0x55] = (u8)((hdma_len / 16) - 1);
  }
}

static void mem_write(u16 addr, u8 v)
{
  if (addr < 0x2000) {
    /* any 0x0A in low nibble enables; 0x00 disables */
    if ((v & 0x0F) == 0x0A) ram_enable = 1;
    else if ((v & 0x0F) == 0x00) ram_enable = 0;
    return;
  }
  if (addr < 0x3000) {
    /* ROM bank low */
    if (mbc_type >= 5) {
      /* MBC5: full 8-bit low, bank 0 allowed */
      rom_bank = (rom_bank & 0x100) | v;
      rom_bank &= rom_bank_mask ? rom_bank_mask : 0x1FF;
    } else {
      v &= 0x1F;
      if (v == 0) v = 1;
      rom_bank = (rom_bank & 0x60) | v;
      rom_bank &= rom_bank_mask ? rom_bank_mask : 0x7F;
      if ((rom_bank & 0x1F) == 0) rom_bank = (rom_bank & ~0x1F) | 1;
    }
    return;
  }
  if (addr < 0x4000) {
    /* MBC5 ROM bank high bit; MBC1 ignores / treated as low on some carts */
    if (mbc_type >= 5) {
      rom_bank = (rom_bank & 0xFF) | ((v & 1) << 8);
      rom_bank &= rom_bank_mask ? rom_bank_mask : 0x1FF;
    } else {
      v &= 0x1F;
      if (v == 0) v = 1;
      rom_bank = (rom_bank & 0x60) | v;
    }
    return;
  }
  if (addr < 0x6000) {
    if (mbc_type >= 5) {
      ram_bank = v & 0x0F;
    } else if (mbc_type) {
      if (banking_mode == 0)
        rom_bank = (rom_bank & 0x1F) | ((v & 3) << 5);
      else
        ram_bank = v & 3;
      if (mbc_type >= 3) ram_bank = v & 3;
    }
    return;
  }
  if (addr < 0x8000) {
    if (mbc_type == 1) banking_mode = v & 1;
    return;
  }
  if (addr < 0xA000) { vram[(vbk & 1) * 0x2000 + (addr - 0x8000)] = v; return; }
  if (addr < 0xC000) {
    if (ram_enable || mbc_type != 0)
      eram[(ram_bank * 0x2000 + (addr - 0xA000)) & 0x7FFF] = v;
    return;
  }
  if (addr < 0xD000) { wram[addr - 0xC000] = v; return; }
  if (addr < 0xE000) {
    int b = svbk & 7; if (b == 0) b = 1;
    wram[b * 0x1000 + (addr - 0xD000)] = v; return;
  }
  if (addr < 0xFE00) { wram[addr - 0xE000] = v; return; }
  if (addr < 0xFEA0) { oam[addr - 0xFE00] = v; return; }
  if (addr < 0xFF00) return;
  if (addr < 0xFF80) {
    if (addr == 0xFF04) { io[0x04] = 0; return; } /* DIV */
    if (addr == 0xFF46) { /* DMA */
      u16 src = (u16)(v << 8);
      int i;
      for (i = 0; i < 0xA0; i++) oam[i] = mem_read((u16)(src + i));
    }
    if (addr == 0xFF4D) {
      io[0x4D] = (u8)((io[0x4D] & 0x80) | (v & 1));
      key1_armed = (v & 1) ? 1 : 0;
      return;
    }
    if (addr == 0xFF4F) { vbk = v & 1; io[0x4F] = vbk; return; }
    if (addr == 0xFF70) { svbk = v & 7; io[0x70] = svbk; return; }
    if (addr == 0xFF51) { io[0x51] = v; return; }
    if (addr == 0xFF52) { io[0x52] = v & 0xF0; return; }
    if (addr == 0xFF53) { io[0x53] = v & 0x1F; return; }
    if (addr == 0xFF54) { io[0x54] = v & 0xF0; return; }
    if (addr == 0xFF55) {
      hdma_src = (u16)((io[0x51] << 8) | io[0x52]);
      hdma_dst = (u16)(0x8000 | ((io[0x53] & 0x1F) << 8) | io[0x54]);
      hdma_len = ((v & 0x7F) + 1) * 16;
      if (v & 0x80) {
        /* H-blank DMA */
        hdma_active = 1;
        io[0x55] = v & 0x7F;
      } else {
        /* General DMA - immediate */
        hdma_active = 0;
        hdma_gdma();
      }
      return;
    }
    if (addr == 0xFF68) { bgpi = v; io[0x68] = v; return; }
    if (addr == 0xFF69) {
      bg_pal[bgpi & 0x3F] = v;
      if (bgpi & 0x80) bgpi = (u8)(((bgpi + 1) & 0x3F) | 0x80);
      io[0x68] = bgpi; io[0x69] = v; return;
    }
    if (addr == 0xFF6A) { obpi = v; io[0x6A] = v; return; }
    if (addr == 0xFF6B) {
      ob_pal[obpi & 0x3F] = v;
      if (obpi & 0x80) obpi = (u8)(((obpi + 1) & 0x3F) | 0x80);
      io[0x6A] = obpi; io[0x6B] = v; return;
    }
    /* APU: track channel triggers (NR14/NR24 bit7 write-only) */
    if (addr == 0xFF14) {
      io[0x14] = (u8)(v & 0x7F);
      if (v & 0x80) {
        int freq = ((v & 7) << 8) | io[0x13];
        int hz;
        apu_ch1_on = 1;
        if (freq >= 2047) freq = 2046;
        hz = 131072 / (2048 - freq);
        if (hz < 20) hz = 20;
        if (hz > 12000) hz = 12000;
        apu_period = 48000 / hz;
        if (apu_period < 2) apu_period = 2;
        apu_vol = ((io[0x12] >> 4) & 0x0F) * 1200;
        if (apu_vol == 0) apu_ch1_on = 0;
      }
      return;
    }
    if (addr == 0xFF12) {
      io[0x12] = v;
      apu_vol = ((v >> 4) & 0x0F) * 1200;
      if (((v >> 4) & 0x0F) == 0) apu_ch1_on = 0;
      return;
    }
    if (addr == 0xFF13) { io[0x13] = v; return; }
    if (addr == 0xFF19) {
      io[0x19] = (u8)(v & 0x7F);
      if (v & 0x80) {
        int freq = ((v & 7) << 8) | io[0x18];
        int hz;
        apu_ch2_on = 1;
        if (freq >= 2047) freq = 2046;
        hz = 131072 / (2048 - freq);
        if (hz < 20) hz = 20;
        if (hz > 12000) hz = 12000;
        apu_ch2_period = 48000 / hz;
        if (apu_ch2_period < 2) apu_ch2_period = 2;
        apu_ch2_vol = ((io[0x17] >> 4) & 0x0F) * 1200;
        if (apu_ch2_vol == 0) apu_ch2_on = 0;
      }
      return;
    }
    if (addr == 0xFF17) {
      io[0x17] = v;
      apu_ch2_vol = ((v >> 4) & 0x0F) * 1200;
      if (((v >> 4) & 0x0F) == 0) apu_ch2_on = 0;
      return;
    }
    if (addr == 0xFF26) {
      io[0x26] = v;
      apu_master = (v & 0x80) ? 1 : 0;
      if (!apu_master) {
        apu_ch1_on = 0; apu_ch2_on = 0;
        apu_wave_on = 0; apu_noise_on = 0;
      }
      return;
    }
    /* Wave channel NR30-NR34 + wave table */
    if (addr == 0xFF1A) {
      io[0x1A] = v;
      if (!(v & 0x80)) apu_wave_on = 0;
      return;
    }
    if (addr == 0xFF1C) {
      io[0x1C] = v;
      apu_wave_vol_code = (v >> 5) & 3;
      return;
    }
    if (addr == 0xFF1D) { io[0x1D] = v; return; }
    if (addr == 0xFF1E) {
      io[0x1E] = (u8)(v & 0x7F);
      if (v & 0x80) {
        int freq = ((v & 7) << 8) | io[0x1D];
        int hz;
        if (freq >= 2047) freq = 2046;
        hz = 65536 / (2048 - freq);
        if (hz < 20) hz = 20;
        if (hz > 16000) hz = 16000;
        apu_wave_period = 48000 / hz;
        if (apu_wave_period < 2) apu_wave_period = 2;
        apu_wave_on = (io[0x1A] & 0x80) ? 1 : 0;
        apu_wave_phase = 0;
      }
      return;
    }
    if (addr >= 0xFF30 && addr <= 0xFF3F) {
      wave_ram[addr - 0xFF30] = v;
      io[addr - 0xFF00] = v;
      return;
    }
    /* Noise NR41-NR44 */
    if (addr == 0xFF21) {
      io[0x21] = v;
      apu_noise_vol = ((v >> 4) & 0x0F) * 300;
      if (((v >> 4) & 0x0F) == 0) apu_noise_on = 0;
      return;
    }
    if (addr == 0xFF22) {
      io[0x22] = v;
      {
        int r = v & 7;
        int s = (v >> 4) & 0x0F;
        int div_ = (r == 0) ? 8 : (r * 16);
        int rate = div_ << (s + 1);
        if (rate < 8) rate = 8;
        apu_noise_period = 48000 / (524288 / rate);
        if (apu_noise_period < 1) apu_noise_period = 1;
        if (apu_noise_period > 4000) apu_noise_period = 4000;
      }
      return;
    }
    if (addr == 0xFF23) {
      io[0x23] = (u8)(v & 0x7F);
      if (v & 0x80) {
        apu_noise_on = 1;
        apu_lfsr = 0x7FFF;
        apu_noise_phase = 0;
        apu_noise_vol = ((io[0x21] >> 4) & 0x0F) * 900;
        if (apu_noise_vol == 0) apu_noise_on = 0;
      }
      return;
    }
    io[addr - 0xFF00] = v;
    return;
  }
  if (addr < 0xFFFF) { hram[addr - 0xFF80] = v; return; }
  ie_reg = v;
}

static u8 fetch8(void) { u8 v = mem_read(PC); PC++; return v; }
static u16 fetch16(void) { u8 l = fetch8(); u8 h = fetch8(); return (u16)(l | (h << 8)); }

static void push16(u16 v)
{
  SP--; mem_write(SP, (u8)(v >> 8));
  SP--; mem_write(SP, (u8)(v & 0xFF));
}
static u16 pop16(void)
{
  u8 l = mem_read(SP); SP++;
  u8 h = mem_read(SP); SP++;
  return (u16)(l | (h << 8));
}

static void set_znhc(int z, int n, int h, int c)
{
  u8 f = 0;
  if (z) f |= ZF;
  if (n) f |= NF;
  if (h) f |= HF;
  if (c) f |= CF;
  SETF(f);
}

static void op_add(u8 v)
{
  u16 r = (u16)(A + v);
  set_znhc((r & 0xFF) == 0, 0, ((A & 0xF) + (v & 0xF)) > 0xF, r > 0xFF);
  SETA((u8)r);
}
static void op_adc(u8 v)
{
  u8 cy = (F & CF) ? 1 : 0;
  u16 r = (u16)(A + v + cy);
  set_znhc((r & 0xFF) == 0, 0, ((A & 0xF) + (v & 0xF) + cy) > 0xF, r > 0xFF);
  SETA((u8)r);
}
static void op_sub(u8 v)
{
  u16 r = (u16)(A - v);
  set_znhc((r & 0xFF) == 0, 1, ((A & 0xF) - (v & 0xF)) < 0, v > A);
  SETA((u8)r);
}
static void op_sbc(u8 v)
{
  u8 cy = (F & CF) ? 1 : 0;
  int r = A - v - cy;
  set_znhc((r & 0xFF) == 0, 1, ((A & 0xF) - (v & 0xF) - cy) < 0, r < 0);
  SETA((u8)r);
}
static void op_and(u8 v) { SETA(A & v); set_znhc(A == 0, 0, 1, 0); }
static void op_xor(u8 v) { SETA(A ^ v); set_znhc(A == 0, 0, 0, 0); }
static void op_or(u8 v)  { SETA(A | v); set_znhc(A == 0, 0, 0, 0); }
static void op_cp(u8 v)
{
  u16 r = (u16)(A - v);
  set_znhc((r & 0xFF) == 0, 1, ((A & 0xF) - (v & 0xF)) < 0, v > A);
}

static u8 op_inc8(u8 v)
{
  u8 r = (u8)(v + 1);
  set_znhc(r == 0, 0, (v & 0xF) == 0xF, F & CF);
  return r;
}
static u8 op_dec8(u8 v)
{
  u8 r = (u8)(v - 1);
  set_znhc(r == 0, 1, (v & 0xF) == 0, F & CF);
  return r;
}

static void cpu_cb(u8 op)
{
  u8 tmp = 0;
  int reg = op & 7;
  int top = op >> 6;
  switch (reg) {
    case 0: tmp = B; break; case 1: tmp = C; break; case 2: tmp = D; break;
    case 3: tmp = E; break; case 4: tmp = H; break; case 5: tmp = L; break;
    case 6: tmp = mem_read(HL); break; case 7: tmp = A; break;
  }
  if (top == 0) {
    int mid = (op >> 3) & 7;
    if (mid == 0) { u8 c = (tmp >> 7) & 1; tmp = (u8)((tmp << 1) | c); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 1) { u8 c = tmp & 1; tmp = (u8)((tmp >> 1) | (c << 7)); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 2) { u8 c = (tmp >> 7) & 1; tmp = (u8)((tmp << 1) | ((F & CF) ? 1 : 0)); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 3) { u8 c = tmp & 1; tmp = (u8)((tmp >> 1) | ((F & CF) ? 0x80 : 0)); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 4) { u8 c = (tmp >> 7) & 1; tmp = (u8)(tmp << 1); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 5) { u8 c = tmp & 1; tmp = (u8)((tmp >> 1) | (tmp & 0x80)); set_znhc(tmp == 0, 0, 0, c); }
    else if (mid == 6) { tmp = (u8)((tmp << 4) | (tmp >> 4)); set_znhc(tmp == 0, 0, 0, 0); }
    else { u8 c = tmp & 1; tmp = (u8)(tmp >> 1); set_znhc(tmp == 0, 0, 0, c); }
  } else if (top == 1) {
    int bit = (op >> 3) & 7;
    set_znhc(!(tmp & (1 << bit)), 0, 1, F & CF);
    return;
  } else if (top == 2) {
    int bit = (op >> 3) & 7;
    tmp = (u8)(tmp & ~(1 << bit));
  } else {
    int bit = (op >> 3) & 7;
    tmp = (u8)(tmp | (1 << bit));
  }
  switch (reg) {
    case 0: SETB(tmp); break; case 1: SETC(tmp); break; case 2: SETD(tmp); break;
    case 3: SETE(tmp); break; case 4: SETH(tmp); break; case 5: SETL(tmp); break;
    case 6: mem_write(HL, tmp); break; case 7: SETA(tmp); break;
  }
}

static int cpu_step(void)
{
  u8 op;
  if (halt) { cycles += 4; return 4; }
  op = fetch8();
  switch (op) {
    case 0x00: cycles += 4; return 4; /* NOP */
    case 0x01: BC = fetch16(); cycles += 12; return 12;
    case 0x02: mem_write(BC, A); cycles += 8; return 8;
    case 0x03: BC++; cycles += 8; return 8;
    case 0x04: SETB(op_inc8(B)); cycles += 4; return 4;
    case 0x05: SETB(op_dec8(B)); cycles += 4; return 4;
    case 0x06: SETB(fetch8()); cycles += 8; return 8;
    case 0x07: { u8 c = (A >> 7) & 1; SETA((u8)((A << 1) | c)); set_znhc(0, 0, 0, c); cycles += 4; return 4; }
    case 0x08: { u16 a = fetch16(); mem_write(a, (u8)(SP & 0xFF)); mem_write((u16)(a + 1), (u8)(SP >> 8)); cycles += 20; return 20; }
    case 0x09: { u32 r = (u32)HL + BC; set_znhc(F & ZF, 0, ((HL & 0xFFF) + (BC & 0xFFF)) > 0xFFF, r > 0xFFFF); HL = (u16)r; cycles += 8; return 8; }
    case 0x0A: SETA(mem_read(BC)); cycles += 8; return 8;
    case 0x0B: BC--; cycles += 8; return 8;
    case 0x0C: SETC(op_inc8(C)); cycles += 4; return 4;
    case 0x0D: SETC(op_dec8(C)); cycles += 4; return 4;
    case 0x0E: SETC(fetch8()); cycles += 8; return 8;
    case 0x0F: { u8 c = A & 1; SETA((u8)((A >> 1) | (c << 7))); set_znhc(0, 0, 0, c); cycles += 4; return 4; }
    case 0x10: {
      fetch8();
      if (key1_armed) {
        io[0x4D] ^= 0x80; /* toggle speed */
        key1_armed = 0;
      }
      cycles += 4; return 4;
    }
    case 0x11: DE = fetch16(); cycles += 12; return 12;
    case 0x12: mem_write(DE, A); cycles += 8; return 8;
    case 0x13: DE++; cycles += 8; return 8;
    case 0x14: SETD(op_inc8(D)); cycles += 4; return 4;
    case 0x15: SETD(op_dec8(D)); cycles += 4; return 4;
    case 0x16: SETD(fetch8()); cycles += 8; return 8;
    case 0x17: { u8 c = (A >> 7) & 1; SETA((u8)((A << 1) | ((F & CF) ? 1 : 0))); set_znhc(0, 0, 0, c); cycles += 4; return 4; }
    case 0x18: { s8 o = (s8)fetch8(); PC = (u16)(PC + o); cycles += 12; return 12; }
    case 0x19: { u32 r = (u32)HL + DE; set_znhc(F & ZF, 0, ((HL & 0xFFF) + (DE & 0xFFF)) > 0xFFF, r > 0xFFFF); HL = (u16)r; cycles += 8; return 8; }
    case 0x1A: SETA(mem_read(DE)); cycles += 8; return 8;
    case 0x1B: DE--; cycles += 8; return 8;
    case 0x1C: SETE(op_inc8(E)); cycles += 4; return 4;
    case 0x1D: SETE(op_dec8(E)); cycles += 4; return 4;
    case 0x1E: SETE(fetch8()); cycles += 8; return 8;
    case 0x1F: { u8 c = A & 1; SETA((u8)((A >> 1) | ((F & CF) ? 0x80 : 0))); set_znhc(0, 0, 0, c); cycles += 4; return 4; }
    case 0x20: { s8 o = (s8)fetch8(); if (!(F & ZF)) { PC = (u16)(PC + o); cycles += 12; return 12; } cycles += 8; return 8; }
    case 0x21: HL = fetch16(); cycles += 12; return 12;
    case 0x22: mem_write(HL, A); HL++; cycles += 8; return 8;
    case 0x23: HL++; cycles += 8; return 8;
    case 0x24: SETH(op_inc8(H)); cycles += 4; return 4;
    case 0x25: SETH(op_dec8(H)); cycles += 4; return 4;
    case 0x26: SETH(fetch8()); cycles += 8; return 8;
    case 0x27: { /* DAA */
      u8 a = A; u8 f = F;
      if (!(f & NF)) {
        if ((f & CF) || a > 0x99) { a += 0x60; f |= CF; }
        if ((f & HF) || (a & 0x0F) > 0x09) a += 0x06;
      } else {
        if (f & CF) a -= 0x60;
        if (f & HF) a -= 0x06;
      }
      f &= (u8)~(HF | ZF);
      if (a == 0) f |= ZF;
      SETA(a); SETF(f);
      cycles += 4; return 4;
    }
    case 0x28: { s8 o = (s8)fetch8(); if (F & ZF) { PC = (u16)(PC + o); cycles += 12; return 12; } cycles += 8; return 8; }
    case 0x29: { u32 r = (u32)HL + HL; set_znhc(F & ZF, 0, ((HL & 0xFFF) + (HL & 0xFFF)) > 0xFFF, r > 0xFFFF); HL = (u16)r; cycles += 8; return 8; }
    case 0x2A: SETA(mem_read(HL)); HL++; cycles += 8; return 8;
    case 0x2B: HL--; cycles += 8; return 8;
    case 0x2C: SETL(op_inc8(L)); cycles += 4; return 4;
    case 0x2D: SETL(op_dec8(L)); cycles += 4; return 4;
    case 0x2E: SETL(fetch8()); cycles += 8; return 8;
    case 0x2F: SETA((u8)(~A)); SETF((u8)((F & (ZF | CF)) | NF | HF)); cycles += 4; return 4;
    case 0x30: { s8 o = (s8)fetch8(); if (!(F & CF)) { PC = (u16)(PC + o); cycles += 12; return 12; } cycles += 8; return 8; }
    case 0x31: SP = fetch16(); cycles += 12; return 12;
    case 0x32: mem_write(HL, A); HL--; cycles += 8; return 8;
    case 0x33: SP++; cycles += 8; return 8;
    case 0x34: mem_write(HL, op_inc8(mem_read(HL))); cycles += 12; return 12;
    case 0x35: mem_write(HL, op_dec8(mem_read(HL))); cycles += 12; return 12;
    case 0x36: mem_write(HL, fetch8()); cycles += 12; return 12;
    case 0x37: SETF((u8)((F & ZF) | CF)); cycles += 4; return 4;
    case 0x38: { s8 o = (s8)fetch8(); if (F & CF) { PC = (u16)(PC + o); cycles += 12; return 12; } cycles += 8; return 8; }
    case 0x39: { u32 r = (u32)HL + SP; set_znhc(F & ZF, 0, ((HL & 0xFFF) + (SP & 0xFFF)) > 0xFFF, r > 0xFFFF); HL = (u16)r; cycles += 8; return 8; }
    case 0x3A: SETA(mem_read(HL)); HL--; cycles += 8; return 8;
    case 0x3B: SP--; cycles += 8; return 8;
    case 0x3C: SETA(op_inc8(A)); cycles += 4; return 4;
    case 0x3D: SETA(op_dec8(A)); cycles += 4; return 4;
    case 0x3E: SETA(fetch8()); cycles += 8; return 8;
    case 0x3F: SETF((u8)((F & ZF) | ((F & CF) ? 0 : CF))); cycles += 4; return 4;
    case 0x40: SETB(B); cycles += 4; return 4;
    case 0x41: SETB(C); cycles += 4; return 4;
    case 0x42: SETB(D); cycles += 4; return 4;
    case 0x43: SETB(E); cycles += 4; return 4;
    case 0x44: SETB(H); cycles += 4; return 4;
    case 0x45: SETB(L); cycles += 4; return 4;
    case 0x46: SETB(mem_read(HL)); cycles += 8; return 8;
    case 0x47: SETB(A); cycles += 4; return 4;
    case 0x48: SETC(B); cycles += 4; return 4;
    case 0x49: SETC(C); cycles += 4; return 4;
    case 0x4A: SETC(D); cycles += 4; return 4;
    case 0x4B: SETC(E); cycles += 4; return 4;
    case 0x4C: SETC(H); cycles += 4; return 4;
    case 0x4D: SETC(L); cycles += 4; return 4;
    case 0x4E: SETC(mem_read(HL)); cycles += 8; return 8;
    case 0x4F: SETC(A); cycles += 4; return 4;
    case 0x50: SETD(B); cycles += 4; return 4;
    case 0x51: SETD(C); cycles += 4; return 4;
    case 0x52: SETD(D); cycles += 4; return 4;
    case 0x53: SETD(E); cycles += 4; return 4;
    case 0x54: SETD(H); cycles += 4; return 4;
    case 0x55: SETD(L); cycles += 4; return 4;
    case 0x56: SETD(mem_read(HL)); cycles += 8; return 8;
    case 0x57: SETD(A); cycles += 4; return 4;
    case 0x58: SETE(B); cycles += 4; return 4;
    case 0x59: SETE(C); cycles += 4; return 4;
    case 0x5A: SETE(D); cycles += 4; return 4;
    case 0x5B: SETE(E); cycles += 4; return 4;
    case 0x5C: SETE(H); cycles += 4; return 4;
    case 0x5D: SETE(L); cycles += 4; return 4;
    case 0x5E: SETE(mem_read(HL)); cycles += 8; return 8;
    case 0x5F: SETE(A); cycles += 4; return 4;
    case 0x60: SETH(B); cycles += 4; return 4;
    case 0x61: SETH(C); cycles += 4; return 4;
    case 0x62: SETH(D); cycles += 4; return 4;
    case 0x63: SETH(E); cycles += 4; return 4;
    case 0x64: SETH(H); cycles += 4; return 4;
    case 0x65: SETH(L); cycles += 4; return 4;
    case 0x66: SETH(mem_read(HL)); cycles += 8; return 8;
    case 0x67: SETH(A); cycles += 4; return 4;
    case 0x68: SETL(B); cycles += 4; return 4;
    case 0x69: SETL(C); cycles += 4; return 4;
    case 0x6A: SETL(D); cycles += 4; return 4;
    case 0x6B: SETL(E); cycles += 4; return 4;
    case 0x6C: SETL(H); cycles += 4; return 4;
    case 0x6D: SETL(L); cycles += 4; return 4;
    case 0x6E: SETL(mem_read(HL)); cycles += 8; return 8;
    case 0x6F: SETL(A); cycles += 4; return 4;
    case 0x70: mem_write(HL, B); cycles += 8; return 8;
    case 0x71: mem_write(HL, C); cycles += 8; return 8;
    case 0x72: mem_write(HL, D); cycles += 8; return 8;
    case 0x73: mem_write(HL, E); cycles += 8; return 8;
    case 0x74: mem_write(HL, H); cycles += 8; return 8;
    case 0x75: mem_write(HL, L); cycles += 8; return 8;
    case 0x76: halt = 1; cycles += 4; return 4;
    case 0x77: mem_write(HL, A); cycles += 8; return 8;
    case 0x78: SETA(B); cycles += 4; return 4;
    case 0x79: SETA(C); cycles += 4; return 4;
    case 0x7A: SETA(D); cycles += 4; return 4;
    case 0x7B: SETA(E); cycles += 4; return 4;
    case 0x7C: SETA(H); cycles += 4; return 4;
    case 0x7D: SETA(L); cycles += 4; return 4;
    case 0x7E: SETA(mem_read(HL)); cycles += 8; return 8;
    case 0x7F: SETA(A); cycles += 4; return 4;
    case 0x80: op_add(B); cycles += 4; return 4;
    case 0x81: op_add(C); cycles += 4; return 4;
    case 0x82: op_add(D); cycles += 4; return 4;
    case 0x83: op_add(E); cycles += 4; return 4;
    case 0x84: op_add(H); cycles += 4; return 4;
    case 0x85: op_add(L); cycles += 4; return 4;
    case 0x86: op_add(mem_read(HL)); cycles += 8; return 8;
    case 0x87: op_add(A); cycles += 4; return 4;
    case 0x88: op_adc(B); cycles += 4; return 4;
    case 0x89: op_adc(C); cycles += 4; return 4;
    case 0x8A: op_adc(D); cycles += 4; return 4;
    case 0x8B: op_adc(E); cycles += 4; return 4;
    case 0x8C: op_adc(H); cycles += 4; return 4;
    case 0x8D: op_adc(L); cycles += 4; return 4;
    case 0x8E: op_adc(mem_read(HL)); cycles += 8; return 8;
    case 0x8F: op_adc(A); cycles += 4; return 4;
    case 0x90: op_sub(B); cycles += 4; return 4;
    case 0x91: op_sub(C); cycles += 4; return 4;
    case 0x92: op_sub(D); cycles += 4; return 4;
    case 0x93: op_sub(E); cycles += 4; return 4;
    case 0x94: op_sub(H); cycles += 4; return 4;
    case 0x95: op_sub(L); cycles += 4; return 4;
    case 0x96: op_sub(mem_read(HL)); cycles += 8; return 8;
    case 0x97: op_sub(A); cycles += 4; return 4;
    case 0x98: op_sbc(B); cycles += 4; return 4;
    case 0x99: op_sbc(C); cycles += 4; return 4;
    case 0x9A: op_sbc(D); cycles += 4; return 4;
    case 0x9B: op_sbc(E); cycles += 4; return 4;
    case 0x9C: op_sbc(H); cycles += 4; return 4;
    case 0x9D: op_sbc(L); cycles += 4; return 4;
    case 0x9E: op_sbc(mem_read(HL)); cycles += 8; return 8;
    case 0x9F: op_sbc(A); cycles += 4; return 4;
    case 0xA0: op_and(B); cycles += 4; return 4;
    case 0xA1: op_and(C); cycles += 4; return 4;
    case 0xA2: op_and(D); cycles += 4; return 4;
    case 0xA3: op_and(E); cycles += 4; return 4;
    case 0xA4: op_and(H); cycles += 4; return 4;
    case 0xA5: op_and(L); cycles += 4; return 4;
    case 0xA6: op_and(mem_read(HL)); cycles += 8; return 8;
    case 0xA7: op_and(A); cycles += 4; return 4;
    case 0xA8: op_xor(B); cycles += 4; return 4;
    case 0xA9: op_xor(C); cycles += 4; return 4;
    case 0xAA: op_xor(D); cycles += 4; return 4;
    case 0xAB: op_xor(E); cycles += 4; return 4;
    case 0xAC: op_xor(H); cycles += 4; return 4;
    case 0xAD: op_xor(L); cycles += 4; return 4;
    case 0xAE: op_xor(mem_read(HL)); cycles += 8; return 8;
    case 0xAF: op_xor(A); cycles += 4; return 4;
    case 0xB0: op_or(B); cycles += 4; return 4;
    case 0xB1: op_or(C); cycles += 4; return 4;
    case 0xB2: op_or(D); cycles += 4; return 4;
    case 0xB3: op_or(E); cycles += 4; return 4;
    case 0xB4: op_or(H); cycles += 4; return 4;
    case 0xB5: op_or(L); cycles += 4; return 4;
    case 0xB6: op_or(mem_read(HL)); cycles += 8; return 8;
    case 0xB7: op_or(A); cycles += 4; return 4;
    case 0xB8: op_cp(B); cycles += 4; return 4;
    case 0xB9: op_cp(C); cycles += 4; return 4;
    case 0xBA: op_cp(D); cycles += 4; return 4;
    case 0xBB: op_cp(E); cycles += 4; return 4;
    case 0xBC: op_cp(H); cycles += 4; return 4;
    case 0xBD: op_cp(L); cycles += 4; return 4;
    case 0xBE: op_cp(mem_read(HL)); cycles += 8; return 8;
    case 0xBF: op_cp(A); cycles += 4; return 4;
    case 0xC0: if (!(F & ZF)) { PC = pop16(); cycles += 20; return 20; } cycles += 8; return 8;
    case 0xC1: BC = pop16(); cycles += 12; return 12;
    case 0xC2: { u16 a = fetch16(); if (!(F & ZF)) { PC = a; cycles += 16; return 16; } cycles += 12; return 12; }
    case 0xC3: PC = fetch16(); cycles += 16; return 16;
    case 0xC4: { u16 a = fetch16(); if (!(F & ZF)) { push16(PC); PC = a; cycles += 24; return 24; } cycles += 12; return 12; }
    case 0xC5: push16(BC); cycles += 16; return 16;
    case 0xC6: op_add(fetch8()); cycles += 8; return 8;
    case 0xC7: push16(PC); PC = 0x00; cycles += 16; return 16;
    case 0xC8: if (F & ZF) { PC = pop16(); cycles += 20; return 20; } cycles += 8; return 8;
    case 0xC9: PC = pop16(); cycles += 16; return 16;
    case 0xCA: { u16 a = fetch16(); if (F & ZF) { PC = a; cycles += 16; return 16; } cycles += 12; return 12; }
    case 0xCB: cpu_cb(fetch8()); cycles += 8; return 8;
    case 0xCC: { u16 a = fetch16(); if (F & ZF) { push16(PC); PC = a; cycles += 24; return 24; } cycles += 12; return 12; }
    case 0xCD: { u16 a = fetch16(); push16(PC); PC = a; cycles += 24; return 24; }
    case 0xCE: op_adc(fetch8()); cycles += 8; return 8;
    case 0xCF: push16(PC); PC = 0x08; cycles += 16; return 16;
    case 0xD0: if (!(F & CF)) { PC = pop16(); cycles += 20; return 20; } cycles += 8; return 8;
    case 0xD1: DE = pop16(); cycles += 12; return 12;
    case 0xD2: { u16 a = fetch16(); if (!(F & CF)) { PC = a; cycles += 16; return 16; } cycles += 12; return 12; }
    case 0xD4: { u16 a = fetch16(); if (!(F & CF)) { push16(PC); PC = a; cycles += 24; return 24; } cycles += 12; return 12; }
    case 0xD5: push16(DE); cycles += 16; return 16;
    case 0xD6: op_sub(fetch8()); cycles += 8; return 8;
    case 0xD7: push16(PC); PC = 0x10; cycles += 16; return 16;
    case 0xD8: if (F & CF) { PC = pop16(); cycles += 20; return 20; } cycles += 8; return 8;
    case 0xD9: PC = pop16(); ime = 1; cycles += 16; return 16;
    case 0xDA: { u16 a = fetch16(); if (F & CF) { PC = a; cycles += 16; return 16; } cycles += 12; return 12; }
    case 0xDC: { u16 a = fetch16(); if (F & CF) { push16(PC); PC = a; cycles += 24; return 24; } cycles += 12; return 12; }
    case 0xDE: op_sbc(fetch8()); cycles += 8; return 8;
    case 0xDF: push16(PC); PC = 0x18; cycles += 16; return 16;
    case 0xE0: mem_write((u16)(0xFF00 + fetch8()), A); cycles += 12; return 12;
    case 0xE1: HL = pop16(); cycles += 12; return 12;
    case 0xE2: mem_write((u16)(0xFF00 + C), A); cycles += 8; return 8;
    case 0xE5: push16(HL); cycles += 16; return 16;
    case 0xE6: op_and(fetch8()); cycles += 8; return 8;
    case 0xE7: push16(PC); PC = 0x20; cycles += 16; return 16;
    case 0xE8: { s8 o = (s8)fetch8(); u16 r = (u16)(SP + o); set_znhc(0, 0, ((SP & 0xF) + (o & 0xF)) > 0xF, ((SP & 0xFF) + (o & 0xFF)) > 0xFF); SP = r; cycles += 16; return 16; }
    case 0xE9: PC = HL; cycles += 4; return 4;
    case 0xEA: mem_write(fetch16(), A); cycles += 16; return 16;
    case 0xEE: op_xor(fetch8()); cycles += 8; return 8;
    case 0xEF: push16(PC); PC = 0x28; cycles += 16; return 16;
    case 0xF0: SETA(mem_read((u16)(0xFF00 + fetch8()))); cycles += 12; return 12;
    case 0xF1: AF = (u16)(pop16() & 0xFFF0); cycles += 12; return 12;
    case 0xF2: SETA(mem_read((u16)(0xFF00 + C))); cycles += 8; return 8;
    case 0xF3: ime = 0; cycles += 4; return 4;
    case 0xF5: push16(AF); cycles += 16; return 16;
    case 0xF6: op_or(fetch8()); cycles += 8; return 8;
    case 0xF7: push16(PC); PC = 0x30; cycles += 16; return 16;
    case 0xF8: { s8 o = (s8)fetch8(); u16 r = (u16)(SP + o); set_znhc(0, 0, ((SP & 0xF) + (o & 0xF)) > 0xF, ((SP & 0xFF) + (o & 0xFF)) > 0xFF); HL = r; cycles += 12; return 12; }
    case 0xF9: SP = HL; cycles += 8; return 8;
    case 0xFA: SETA(mem_read(fetch16())); cycles += 16; return 16;
    case 0xFB: ime = 1; cycles += 4; return 4;
    case 0xFE: op_cp(fetch8()); cycles += 8; return 8;
    case 0xFF: push16(PC); PC = 0x38; cycles += 16; return 16;
    default: cycles += 4; return 4;
  }
}

/* ---- PPU: BG + window + simple OBJ ---- */
static const u32 dmg_pal[4] = {
  0xFFE0F8D0u, 0xFF88C070u, 0xFF346856u, 0xFF081820u
};

static u8 ppu_get_color(u8 pal_reg, u8 color_id)
{
  return (u8)((io[pal_reg] >> (color_id * 2)) & 3);
}

static u32 cgb_color(const u8 *pal, int pal_idx, int ci)
{
  int o = (pal_idx * 4 + ci) * 2;
  u16 raw = (u16)(pal[o] | (pal[o + 1] << 8));
  u32 r = (raw & 0x1F) * 255 / 31;
  u32 g = ((raw >> 5) & 0x1F) * 255 / 31;
  u32 b = ((raw >> 10) & 0x1F) * 255 / 31;
  /* soft: distinguish tile intensity if palette stuck white */
  if (raw >= 0x7FF0 && ci > 0) {
    u32 dim = (u32)(ci * 60);
    if (r > dim) r -= dim;
    if (g > dim) g -= dim;
    if (b > dim) b -= dim;
  }
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void ppu_render_line(int ly)
{
  u8 lcdc = io[0x40];
  int x;
  if (!(lcdc & 0x80)) {
    for (x = 0; x < GBC_W; x++) fb32[ly * GBC_W + x] = 0xFF000000u;
    return;
  }
  {
    int map_base = (lcdc & 0x08) ? 0x1C00 : 0x1800;
    int tile_base = (lcdc & 0x10) ? 0x0000 : 0x0800;
    int scx = io[0x43], scy = io[0x42];
    int y = (ly + scy) & 255;
    int ty = y >> 3, yi = y & 7;
    for (x = 0; x < GBC_W; x++) {
      int xx = (x + scx) & 255;
      int tx = xx >> 3, xi = xx & 7;
      int map_i = map_base + ty * 32 + tx;
      int tidx = vram[map_i]; /* bank 0 tile id */
      u8 attr = cgb_mode ? vram[0x2000 + map_i] : 0;
      int tbank = (attr & 0x08) ? 0x2000 : 0;
      int pal_i = attr & 7;
      int toff, yii = yi;
      u8 b0, b1, ci;
      if (attr & 0x40) yii = 7 - yi;
      if (lcdc & 0x10) toff = tile_base + tidx * 16;
      else toff = 0x1000 + ((s8)tidx) * 16;
      b0 = vram[tbank + toff + yii * 2];
      b1 = vram[tbank + toff + yii * 2 + 1];
      {
        int bit = (attr & 0x20) ? xi : (7 - xi);
        ci = (u8)(((b1 >> bit) & 1) << 1 | ((b0 >> bit) & 1));
      }
      {
        static const u32 force_g[4] = { 0xFFFFFFFFu, 0xFFAAAAAAu, 0xFF555555u, 0xFF000000u };
        if (cgb_mode)
          fb32[ly * GBC_W + x] = cgb_color(bg_pal, pal_i, ci);
        else
          fb32[ly * GBC_W + x] = dmg_pal[ppu_get_color(0x47, ci)];
        (void)force_g;
      }
    }
  }
  /* Window layer (soft) */
  if ((lcdc & 0x20) && (lcdc & 0x80)) {
    int wy = io[0x4A], wx = (int)io[0x4B] - 7;
    if (ly >= wy) {
      int map_base = (lcdc & 0x40) ? 0x1C00 : 0x1800;
      int tile_base = (lcdc & 0x10) ? 0x0000 : 0x0800;
      int wline = ly - wy;
      int ty = wline >> 3, yi = wline & 7;
      int x;
      for (x = 0; x < GBC_W; x++) {
        int wx_x = x - wx;
        int tx, xi, map_i, tidx, toff;
        u8 attr, b0, b1, ci;
        int tbank, pal_i;
        if (wx_x < 0) continue;
        tx = wx_x >> 3; xi = wx_x & 7;
        map_i = map_base + ty * 32 + tx;
        tidx = vram[map_i];
        attr = cgb_mode ? vram[0x2000 + map_i] : 0;
        tbank = (attr & 0x08) ? 0x2000 : 0;
        pal_i = attr & 7;
        if (lcdc & 0x10) toff = tile_base + tidx * 16;
        else toff = 0x1000 + ((s8)tidx) * 16;
        b0 = vram[tbank + toff + yi * 2];
        b1 = vram[tbank + toff + yi * 2 + 1];
        ci = (u8)(((b1 >> (7 - xi)) & 1) << 1 | ((b0 >> (7 - xi)) & 1));
        {
          static const u32 force_g[4] = { 0xFFFFFFFFu, 0xFFAAAAAAu, 0xFF555555u, 0xFF000000u };
          u32 col = force_g[ci & 3];
          if (cgb_mode) {
            u32 pc = cgb_color(bg_pal, pal_i, ci);
            if ((pc & 0x00FFFFFF) <= 0x00F0F0F0u) col = pc;
          } else col = dmg_pal[ppu_get_color(0x47, ci)];
          fb32[ly * GBC_W + x] = col;
        }
      }
    }
  }
  if (lcdc & 0x02) {
    int i, tall = (lcdc & 0x04) ? 16 : 8;
    for (i = 0; i < 40; i++) {
      int sy = oam[i * 4] - 16;
      int sx = oam[i * 4 + 1] - 8;
      int til = oam[i * 4 + 2];
      int flg = oam[i * 4 + 3];
      int row, px;
      if (ly < sy || ly >= sy + tall) continue;
      row = ly - sy;
      if (flg & 0x40) row = tall - 1 - row;
      if (tall == 16) til &= 0xFE;
      {
        int tbank = (cgb_mode && (flg & 0x08)) ? 0x2000 : 0;
        int toff = til * 16 + (row & 7) * 2 + ((row >= 8) ? 16 : 0);
        u8 b0 = vram[tbank + toff], b1 = vram[tbank + toff + 1];
        for (px = 0; px < 8; px++) {
          int bit = (flg & 0x20) ? px : (7 - px);
          u8 ci = (u8)(((b1 >> bit) & 1) << 1 | ((b0 >> bit) & 1));
          int dx;
          if (!ci) continue;
          dx = sx + px;
          if (dx < 0 || dx >= GBC_W) continue;
          if (cgb_mode)
            fb32[ly * GBC_W + dx] = cgb_color(ob_pal, flg & 7, ci);
          else
            fb32[ly * GBC_W + dx] = dmg_pal[ppu_get_color((flg & 0x10) ? 0x49 : 0x48, ci)];
        }
      }
    }
  }
}

static void ppu_step_line(int ly)
{
  u8 stat = io[0x41];
  io[0x44] = (u8)ly; /* LY */
  if (ly < 144) {
    ppu_render_line(ly);
    /* mode 0 HBlank-ish + HDMA chunk */
    hdma_hblank_tick();
    stat = (u8)((stat & 0xFC) | 0x00);
  } else {
    /* VBlank mode 1 */
    stat = (u8)((stat & 0xFC) | 0x01);
  }
  /* LYC=LY */
  if (io[0x44] == io[0x45]) {
    stat |= 0x04;
    if (stat & 0x40) io[0x0F] = (u8)(io[0x0F] | 0x02);
  } else {
    stat = (u8)(stat & ~0x04);
  }
  io[0x41] = stat;
  if (ly == 144) {
    io[0x0F] = (u8)(io[0x0F] | 0x01);
    frame_done = 1;
  }
}

static void service_interrupts(void)
{
  u8 fired;
  if (!ime && !halt) return;
  fired = (u8)(ie_reg & io[0x0F]);
  if (!fired) return;
  halt = 0;
  if (!ime) return;
  ime = 0;
  if (fired & 1) { io[0x0F] = (u8)(io[0x0F] & ~1); push16(PC); PC = 0x40; }
  else if (fired & 2) { io[0x0F] = (u8)(io[0x0F] & ~2); push16(PC); PC = 0x48; }
  else if (fired & 4) { io[0x0F] = (u8)(io[0x0F] & ~4); push16(PC); PC = 0x50; }
  else if (fired & 8) { io[0x0F] = (u8)(io[0x0F] & ~8); push16(PC); PC = 0x58; }
  else if (fired & 16) { io[0x0F] = (u8)(io[0x0F] & ~16); push16(PC); PC = 0x60; }
}


static void timer_tick(int add_cycles)
{
  int i;
  for (i = 0; i < add_cycles; i++) {
    u16 old = div_counter;
    div_counter++;
    io[0x04] = (u8)(div_counter >> 8);
    {
      u8 tac = io[0x07];
      int period;
      if (!(tac & 4)) continue;
      switch (tac & 3) {
        case 0: period = 1024; break;
        case 1: period = 16; break;
        case 2: period = 64; break;
        default: period = 256; break;
      }
      if ((div_counter / period) != (old / period)) {
        u8 tima = io[0x05];
        if (tima == 0xFF) {
          io[0x05] = io[0x06];
          io[0x0F] = (u8)(io[0x0F] | 0x04);
        } else {
          io[0x05] = (u8)(tima + 1);
        }
      }
    }
  }
}

static void run_frame(void)
{
  int ly;
  static int halt_streak;
  static u16 last_pc;
  static int same_pc_frames;
  frame_done = 0;
  frame_cyc = 0;
  for (ly = 0; ly < 154; ly++) {
    int budget = 456;
    io[0x44] = (u8)ly;
    {
      u8 st = (u8)(io[0x41] & 0xF8);
      if (ly >= 144) st |= 1;
      else st |= 3;
      if ((u8)ly == io[0x45]) {
        st = (u8)(st | 4);
        if (io[0x41] & 0x40) io[0x0F] = (u8)(io[0x0F] | 2);
      }
      io[0x41] = st;
    }
    if (halt && !(ie_reg & io[0x0F])) {
      /* HALT with nothing pending: skip line CPU */
      frame_cyc += 456;
      cycles += 456;
      timer_tick(456);
    } else {
      while (budget > 0) {
        int c = cpu_step();
        if (c <= 0) c = 4;
        budget -= c;
        frame_cyc += c;
        cycles += c;
        if (halt) {
          budget = 0;
          halt_streak++;
          if (halt_streak > 64) { halt = 0; halt_streak = 0; }
        } else halt_streak = 0;
      }
      timer_tick(456);
      service_interrupts();
    }
    if (ly < 144) {
      ppu_render_line(ly);
      if (hdma_active) hdma_hblank_tick();
    }
    if (ly == 144)
      io[0x0F] = (u8)(io[0x0F] | 1);
  }
  frame_done = 1;
  io[0x0F] = (u8)(io[0x0F] | 1);
  service_interrupts();
  if (PC == last_pc) same_pc_frames++;
  else same_pc_frames = 0;
  last_pc = PC;
  if (same_pc_frames > 180) {
    ime = 1;
    ie_reg |= 1;
    io[0x0F] |= 1;
    same_pc_frames = 0;
  }
}




/* Minimal 5x7 glyphs for A-Z 0-9 : space */
static const u8 FONT5[][5] = {
  {0x0E,0x11,0x1F,0x11,0x11}, /* A0 */
  {0x1E,0x11,0x1E,0x11,0x1E},
  {0x0E,0x11,0x10,0x11,0x0E},
  {0x1E,0x11,0x11,0x11,0x1E},
  {0x1F,0x10,0x1E,0x10,0x1F},
  {0x1F,0x10,0x1E,0x10,0x10},
  {0x0E,0x10,0x13,0x11,0x0E},
  {0x11,0x11,0x1F,0x11,0x11},
  {0x0E,0x04,0x04,0x04,0x0E},
  {0x01,0x01,0x01,0x11,0x0E},
  {0x11,0x12,0x1C,0x12,0x11},
  {0x10,0x10,0x10,0x10,0x1F},
  {0x11,0x1B,0x15,0x11,0x11},
  {0x11,0x19,0x15,0x13,0x11},
  {0x0E,0x11,0x11,0x11,0x0E},
  {0x1E,0x11,0x1E,0x10,0x10},
  {0x0E,0x11,0x15,0x12,0x0D},
  {0x1E,0x11,0x1E,0x12,0x11},
  {0x0F,0x10,0x0E,0x01,0x1E},
  {0x1F,0x04,0x04,0x04,0x04},
  {0x11,0x11,0x11,0x11,0x0E},
  {0x11,0x11,0x11,0x0A,0x04},
  {0x11,0x11,0x15,0x1B,0x11},
  {0x11,0x0A,0x04,0x0A,0x11},
  {0x11,0x0A,0x04,0x04,0x04},
  {0x1F,0x02,0x04,0x08,0x1F}, /* Z25 */
  {0x0E,0x11,0x11,0x11,0x0E}, /* 0 =26 */
  {0x04,0x0C,0x04,0x04,0x0E},
  {0x0E,0x01,0x0E,0x10,0x1F},
  {0x1E,0x01,0x0E,0x01,0x1E},
  {0x11,0x11,0x1F,0x01,0x01},
  {0x1F,0x10,0x1E,0x01,0x1E},
  {0x0E,0x10,0x1E,0x11,0x0E},
  {0x1F,0x01,0x02,0x04,0x04},
  {0x0E,0x11,0x0E,0x11,0x0E},
  {0x0E,0x11,0x0F,0x01,0x0E}, /* 9 =35 */
};
static void draw_char5(u32 *dst, int dw, int x, int y, char ch, u32 col, int sc)
{
  int idx, row, colb, sx, sy, ox, oy;
  if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
  if (ch == ' ') return;
  if (ch >= 'A' && ch <= 'Z') idx = ch - 'A';
  else if (ch >= '0' && ch <= '9') idx = 26 + (ch - '0');
  else if (ch == ':' || ch == '-') idx = 26; /* reuse 0 shape thin */
  else return;
  if (sc < 2) sc = 2;
  for (row = 0; row < 6; row++) {
    u8 bits = FONT5[idx][row];
    for (colb = 0; colb < 5; colb++) {
      if (bits & (0x10 >> colb)) {
        for (sy = 0; sy < sc; sy++)
          for (sx = 0; sx < sc; sx++) {
            int px = x + colb * sc + sx;
            int py = y + row * sc + sy;
            /* 1px black outline for readability at 720 */
            for (oy = -1; oy <= 1; oy++)
              for (ox = -1; ox <= 1; ox++) {
                int qx = px + ox, qy = py + oy;
                if ((unsigned)qx < (unsigned)dw && (unsigned)qy < (unsigned)SCR_H)
                  if (ox || oy) dst[qy * dw + qx] = 0xFF000000u;
              }
            if ((unsigned)px < (unsigned)dw && (unsigned)py < (unsigned)SCR_H)
              dst[py * dw + px] = col;
          }
      }
    }
  }
}
static int hud_scale(void)
{
  /* clearer text on 720p viewport */
  if (g_gbc_cfg.res == 0) return 3; /* 720 */
  if (g_gbc_cfg.res == 1) return 3; /* 1080 */
  return 4;
}
static void draw_str5(u32 *dst, int dw, int x, int y, const char *s, u32 col, int sc)
{
  int cx = x;
  if (sc < 2) sc = 2;
  while (*s) {
    draw_char5(dst, dw, cx, y, *s, col, sc);
    cx += 6 * sc + 1;
    s++;
  }
}


static void sram_path_from_rom(const char *rom_path, char *out, int out_max)
{
  const char *base = "/av_contents/content_tmp/saves/";
  int i = 0, j = 0;
  const char *name = rom_path ? rom_path : "game";
  while (rom_path && rom_path[j]) {
    if (rom_path[j] == '/') name = rom_path + j + 1;
    j++;
  }
  while (base[i] && i < out_max - 12) { out[i] = base[i]; i++; }
  j = 0;
  while (name[j] && i < out_max - 5) {
    char c = name[j++];
    if (c == '.') break;
    /* keep only safe path chars */
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '_' || c == '-')
      out[i++] = c;
    else if (c == ' ')
      out[i++] = '_';
  }
  if (i < 5) { out[i++] = 'g'; out[i++] = 'b'; out[i++] = 'c'; }
  out[i++] = '.'; out[i++] = 's'; out[i++] = 'a'; out[i++] = 'v';
  out[i] = 0;
}

static void sram_load(struct platform *plt, const char *rom_path)
{
  char path[192];
  s32 fd, n;
  if (!plt || !rom_path) return;
  sram_path_from_rom(rom_path, path, 192);
  if (!plt->kopen || !plt->kread) return;
  fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, 0, 0, 0, 0, 0);
  if (fd < 0) return;
  n = (s32)NC(plt->gadget, plt->kread, (u64)fd, (u64)eram, (u64)sizeof(eram), 0, 0, 0);
  NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
  if (n > 0) plt_log(plt, "[GBC] SRAM loaded\n");
}

static void sram_save_ex(struct platform *plt, const char *rom_path, int force)
{
  char path[192];
  s32 fd;
  int nwrite = 0x2000; /* 8KB typical cart RAM */
  int i, any = 0;
  if (!plt || !rom_path) return;
  for (i = 0; i < nwrite; i++) {
    if (eram[i]) { any = 1; break; }
  }
  if (!any && !force) {
    plt_log(plt, "[GBC] SRAM empty — skip save\n");
    return;
  }
  sram_path_from_rom(rom_path, path, 192);
  if (plt->kmkdir)
    NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/saves", (u64)0777, 0, 0, 0, 0);
  if (!plt->kopen || !plt->kwrite) return;
  /* O_WRONLY|O_CREAT|O_TRUNC variants */
  fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x601, (u64)0666, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x602, (u64)0666, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x0201, (u64)0666, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x0202, (u64)0666, 0, 0, 0);
  if (fd < 0) {
    plt_log(plt, "[GBC] SRAM save open fail\n");
    return;
  }
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)eram, (u64)nwrite, 0, 0, 0);
  NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
  plt_log(plt, "[GBC] SRAM saved\n");
}
static void sram_save(struct platform *plt, const char *rom_path)
{
  sram_save_ex(plt, rom_path, 0);
}
static void sram_save_force(struct platform *plt, const char *rom_path)
{
  sram_save_ex(plt, rom_path, 1);
}

/* (unused state snapshot kept below) */
static void state_path_from_rom(const char *rom_path, char *out, int out_max)
{
  const char *base = "/av_contents/content_tmp/saves/";
  int i = 0, j = 0;
  const char *name = rom_path ? rom_path : "game";
  while (rom_path && rom_path[j]) {
    if (rom_path[j] == '/') name = rom_path + j + 1;
    j++;
  }
  while (base[i] && i < out_max - 12) { out[i] = base[i]; i++; }
  j = 0;
  while (name[j] && i < out_max - 8) {
    char c = name[j++];
    if (c == '.') break;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '_' || c == '-')
      out[i++] = c;
    else if (c == ' ') out[i++] = '_';
  }
  if (i < 5) { out[i++] = 'g'; out[i++] = 'b'; out[i++] = 'c'; }
  out[i++] = '.'; out[i++] = 's'; out[i++] = 't';
  out[i] = 0;
}

static int save_state(struct platform *plt, const char *rom_path)
{
  char path[192];
  s32 fd;
  /* header: GBST + ver */
  u8 hdr[8];
  if (!plt || !rom_path || !plt->kopen || !plt->kwrite) return -1;
  state_path_from_rom(rom_path, path, 192);
  if (plt->kmkdir)
    NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/saves", (u64)0777, 0, 0, 0, 0);
  fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x601, (u64)0666, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x602, (u64)0666, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)0x0202, (u64)0666, 0, 0, 0);
  if (fd < 0) {
    plt_log(plt, "[GBC] STATE open fail\n");
    return -1;
  }
  hdr[0]='G'; hdr[1]='B'; hdr[2]='S'; hdr[3]='T';
  hdr[4]=1; hdr[5]=0; hdr[6]=0; hdr[7]=0;
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)hdr, 8, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&AF, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&BC, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&DE, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&HL, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&SP, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&PC, 2, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&ime, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&halt, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&rom_bank, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&ram_bank, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&ram_enable, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&vbk, 4, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)io, 256, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)vram, 0x4000, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)wram, 0x8000, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)oam, 160, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)hram, 127, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)&ie_reg, 1, 0, 0, 0);
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)eram, 0x8000, 0, 0, 0);
  NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
  plt_log(plt, "[GBC] STATE saved\n");
  return 0;
}

static void blit_scale(struct platform *plt)
{
  u32 *dst = (u32 *)plt->fbs[plt->active];
  int dw = SCR_W, dh = SCR_H;
  int out_w, out_h, ox, oy, y, x, i;
  int box_w, box_h;

  /* GAME output resolution (viewport), not the TV panel mode.
   * 720p  -> 1280x720 box
   * 1080p -> 1920x1080 box
   * 1440p -> 2560x1440 box (clamped to framebuffer)
   * AUTO  -> full SCR_W x SCR_H
   */
  if (g_gbc_cfg.res == GBC_RES_720) { box_w = 1280; box_h = 720; }
  else if (g_gbc_cfg.res == GBC_RES_1080) { box_w = 1920; box_h = 1080; }
  else if (g_gbc_cfg.res == GBC_RES_1440) { box_w = 2560; box_h = 1440; }
  else { box_w = dw; box_h = dh; }
  if (box_w > dw) box_w = dw;
  if (box_h > dh) box_h = dh;

  /* Fit GBC (or chosen aspect) inside that game-res box */
  if (g_gbc_cfg.aspect == GBC_ASPECT_16_9) {
    out_h = box_h; out_w = out_h * 16 / 9;
    if (out_w > box_w) { out_w = box_w; out_h = out_w * 9 / 16; }
  } else if (g_gbc_cfg.aspect == GBC_ASPECT_7_12) {
    out_h = box_h; out_w = out_h * 7 / 12;
    if (out_w > box_w) { out_w = box_w; out_h = out_w * 12 / 7; }
  } else if (g_gbc_cfg.aspect == GBC_ASPECT_AUTO || g_gbc_cfg.aspect == GBC_ASPECT_NATIVE) {
    /* 160:144 into box — AUTO = max fit (same math, full box) */
    out_h = box_h; out_w = out_h * 160 / 144;
    if (out_w > box_w) { out_w = box_w; out_h = out_w * 144 / 160; }
  } else {
    out_h = box_h; out_w = out_h * 160 / 144;
    if (out_w > box_w) { out_w = box_w; out_h = out_w * 144 / 160; }
  }
  if (out_w < 1) out_w = 1;
  if (out_h < 1) out_h = 1;
  /* center game viewport on user framebuffer */
  ox = (dw - out_w) / 2;
  oy = (dh - out_h) / 2;
  for (i = 0; i < dw * dh; i++) dst[i] = 0xFF0A0A12u;
  /* fast path: integer scale 2x/3x/4x when possible */
  if (out_w == GBC_W * 2 && out_h == GBC_H * 2) {
    for (y = 0; y < GBC_H; y++) {
      u32 *s = fb32 + y * GBC_W;
      u32 *d0 = dst + (oy + y * 2) * dw + ox;
      u32 *d1 = d0 + dw;
      for (x = 0; x < GBC_W; x++) {
        u32 c = s[x];
        d0[x * 2] = c; d0[x * 2 + 1] = c;
        d1[x * 2] = c; d1[x * 2 + 1] = c;
      }
    }
  } else if (out_w == GBC_W * 4 && out_h == GBC_H * 4) {
    for (y = 0; y < GBC_H; y++) {
      int yy;
      u32 *s = fb32 + y * GBC_W;
      for (yy = 0; yy < 4; yy++) {
        u32 *d = dst + (oy + y * 4 + yy) * dw + ox;
        for (x = 0; x < GBC_W; x++) {
          u32 c = s[x];
          d[x * 4] = c; d[x * 4 + 1] = c; d[x * 4 + 2] = c; d[x * 4 + 3] = c;
        }
      }
    }
  } else {
    for (y = 0; y < out_h; y++) {
      int sy = y * GBC_H / out_h;
      u32 *drow = dst + (oy + y) * dw + ox;
      u32 *srow = fb32 + sy * GBC_W;
      for (x = 0; x < out_w; x++)
        drow[x] = srow[x * GBC_W / out_w];
    }
  }
}


static int load_rom(struct platform *plt, const char *path)
{
  s32 fd, n;
  if (!path || !plt->kopen || !plt->kread) return -1;
  fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, 0, 0, 0, 0, 0);
  if (fd < 0) return -1;
  rom_len = 0;
  while (rom_len < ROM_CAP) {
    n = (s32)NC(plt->gadget, plt->kread, (u64)fd, (u64)(rom + rom_len),
                (u64)(ROM_CAP - rom_len), 0, 0, 0);
    if (n <= 0) break;
    rom_len += (int)n;
  }
  NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
  return rom_len > 0x150 ? 0 : -1;
}

static void cpu_reset(void)
{
  /* GBC boot regs — games check A==0x11 */
  AF = 0x11B0; BC = 0x0013; DE = 0x00D8; HL = 0x014D;
  SP = 0xFFFE; PC = 0x0100;
  ime = 0; halt = 0; rom_bank = 1; ram_bank = 0; ram_enable = 0;
  div_counter = 0; tima_counter = 0; banking_mode = 0;
  joyp_buttons = 0x0F; joyp_dpad = 0x0F; joyp_prev = 0xFF;
  hdma_active = 0; hdma_src = 0; hdma_dst = 0x8000; hdma_len = 0;
  apu_sample_phase = 0; apu_vol = 0; apu_period = 100;
  apu_ch1_on = 0; apu_ch2_on = 0; apu_ch2_phase = 0; apu_ch2_period = 100;
  apu_ch2_vol = 0; apu_master = 1; io[0x26] = 0x80;
  apu_wave_on = 0; apu_wave_phase = 0; apu_wave_period = 100; apu_wave_vol_code = 1;
  apu_noise_on = 0; apu_noise_vol = 0; apu_lfsr = 0x7FFF;
  apu_noise_period = 50; apu_noise_phase = 0;
  { int wi; for (wi = 0; wi < 16; wi++) wave_ram[wi] = 0; }
  {
    int i;
    for (i = 0; i < 0x80; i++) io[i] = 0;
    for (i = 0; i < 0x4000; i++) vram[i] = 0;
    for (i = 0; i < 0x8000; i++) wram[i] = 0;
    for (i = 0; i < 64; i++) { bg_pal[i] = 0; ob_pal[i] = 0; }
    /* default gray ramps so blank isn't pure white */
    for (i = 0; i < 8; i++) {
      int c;
      for (c = 0; c < 4; c++) {
        u16 g = (u16)((3 - c) * 10);
        u16 raw = (u16)(g | (g << 5) | (g << 10));
        bg_pal[i * 8 + c * 2] = (u8)(raw & 0xFF);
        bg_pal[i * 8 + c * 2 + 1] = (u8)(raw >> 8);
        ob_pal[i * 8 + c * 2] = (u8)(raw & 0xFF);
        ob_pal[i * 8 + c * 2 + 1] = (u8)(raw >> 8);
      }
    }
    vbk = 0; svbk = 1; bgpi = 0; obpi = 0;
    for (i = 0; i < 0xA0; i++) oam[i] = 0;
    io[0x40] = 0x91; /* LCDC on, BG on */
    io[0x42] = 0; io[0x43] = 0;
    io[0x4A] = 0; io[0x4B] = 0;
    io[0x47] = 0xE4; /* classic BGP */
    /* no fake tilemap — game fills VRAM; HUD proves core is alive */
    io[0x41] = 0x81; /* STAT */
    io[0x47] = 0xFC;
    io[0x48] = 0xFF;
    io[0x49] = 0xFF;
    io[0x4D] = 0x7E; /* KEY1 — prepare, bit7=0 current speed */
    io[0x4F] = 0x00; /* VBK */
    io[0x70] = 0x01; /* SVBK — WRAM bank */
    io[0x68] = 0x00; /* BGPI */
    io[0x6A] = 0x00; /* OBPI */
  }
  rom_bank_mask = 0x7F;
  /* derive from actual size first (1MB X-Men = 64 banks) */
  {
    int nb = 1;
    while ((nb * 0x4000) < rom_len && nb < 512) nb *= 2;
    if (nb < 2) nb = 2;
    rom_bank_mask = nb - 1;
  }
  if (rom_len > 0x148) {
    /* ROM size code */
    switch (rom[0x148]) {
      case 0: rom_bank_mask = 0x01; break;
      case 1: rom_bank_mask = 0x03; break;
      case 2: rom_bank_mask = 0x07; break;
      case 3: rom_bank_mask = 0x0F; break;
      case 4: rom_bank_mask = 0x1F; break;
      case 5: rom_bank_mask = 0x3F; break;
      case 6: rom_bank_mask = 0x7F; break;
      case 7: rom_bank_mask = 0xFF; break;
      case 8: rom_bank_mask = 0x1FF; break;
      default: rom_bank_mask = 0x7F; break;
    }
  }
  if (rom_len > 0x147) {
    u8 cart = rom[0x147];
    if (cart == 0) mbc_type = 0;
    else if (cart <= 3) mbc_type = 1;
    else if (cart <= 6) mbc_type = 2;
    else if (cart <= 0x13) mbc_type = 3;
    else if (cart >= 0x19 && cart <= 0x1E) mbc_type = 5;
    else mbc_type = 1;
    /* battery carts: soft-enable RAM so games that skip enable still work */
    if (cart == 0x03 || cart == 0x06 || cart == 0x0F || cart == 0x10 ||
        cart == 0x13 || cart == 0x1B || cart == 0x1E || cart == 0x1A ||
        cart == 0x1D || cart == 0x10)
      ram_enable = 1;
  }
  cgb_mode = 1;
  if (rom_len > 0x143) {
    u8 cg = rom[0x143];
    if (cg == 0x00) cgb_mode = 0; /* DMG only */
    else cgb_mode = 1;
  }
}

int gbc_soft_run(struct platform *plt, const char *rom_path)
{
  int frames, hold = 0;
  if (!plt) return -1;
  plt_log(plt, "[GBC] CPU+PPU soft start\n");
  if (load_rom(plt, rom_path) != 0) {
    plt_log(plt, "[GBC] ROM load fail: ");
    if (rom_path) plt_log(plt, rom_path);
    plt_log(plt, "\n");
    {
      int f;
      for (f = 0; f < 90; f++) {
        u32 *dst = (u32 *)plt->fbs[plt->active];
        int i;
        for (i = 0; i < SCR_W * SCR_H; i++) dst[i] = 0xFF400010u;
        plt_present(plt);
        plt_sleep_ms(plt, 8);
      }
    }
    return -1;
  }
  read_title();
  plt_log(plt, "[GBC] title=");
  plt_log(plt, rom_title[0] ? rom_title : "?");
  plt_log(plt, "\n");
  cpu_reset();
  sram_load(plt, rom_path);
  /* prove video path before emu frames */
  {
    int k;
    for (k = 0; k < 15; k++) {
      u32 *dst = (u32 *)plt->fbs[plt->active];
      int i;
      u32 col = (k & 1) ? 0xFF00AA00u : 0xFF0044AAu;
      for (i = 0; i < SCR_W * SCR_H; i++) dst[i] = col;
      draw_str5(dst, SCR_W, 200, 400, "LOADING GBC", 0xFFFFFFFFu, 5);
      if (rom_title[0])
        draw_str5(dst, SCR_W, 200, 500, rom_title, 0xFFFFFF00u, 4);
      plt_present(plt);
      plt_sleep_ms(plt, 16);
    }
  }

  {
  int exit_req = 0;
  for (frames = 0; frames < 36000 && !exit_req; frames++) {
    u32 pad = plt_pad_read(plt);
    /* map DualSense -> GB P1 (active low bits) */
    joyp_buttons = 0x0F;
    joyp_dpad = 0x0F;
    if (pad & g_gbc_cfg.btn_a) joyp_buttons &= (u8)~0x01;
    if (pad & g_gbc_cfg.btn_b) joyp_buttons &= (u8)~0x02;
    if (pad & g_gbc_cfg.btn_select) joyp_buttons &= (u8)~0x04;
    if (pad & g_gbc_cfg.btn_start) joyp_buttons &= (u8)~0x08;
    if (pad & g_gbc_cfg.btn_right) joyp_dpad &= (u8)~0x01;
    if (pad & g_gbc_cfg.btn_left) joyp_dpad &= (u8)~0x02;
    if (pad & g_gbc_cfg.btn_up) joyp_dpad &= (u8)~0x04;
    if (pad & g_gbc_cfg.btn_down) joyp_dpad &= (u8)~0x08;
    /* stick as d-pad — better response */
    if (plt->stick_lx > 50) joyp_dpad &= (u8)~0x01;
    if (plt->stick_lx < -50) joyp_dpad &= (u8)~0x02;
    if (plt->stick_ly < -50) joyp_dpad &= (u8)~0x04;
    if (plt->stick_ly > 50) joyp_dpad &= (u8)~0x08;
    {
      u8 cur = (u8)((joyp_buttons & 0x0F) | ((joyp_dpad & 0x0F) << 4));
      if (cur != joyp_prev && cur != 0xFF) {
        /* button pressed (bit went 1->0 in low nibble sense): raise joypad IF */
        if ((joyp_buttons & 0x0F) != 0x0F || (joyp_dpad & 0x0F) != 0x0F)
          io[0x0F] = (u8)(io[0x0F] | 0x10);
      }
      joyp_prev = cur;
    }

    /* OPTIONS = pause menu */
    if ((pad & DS_OPTIONS) && frames > 20) {
      int pause = 1;
      int sel = 0;
      u32 prev = 0xffffffffu; /* force fresh edges */
      int prev_su = 0, prev_sd = 0;
      while (pause) {
        u32 *dst = (u32 *)plt->fbs[plt->active];
        int y, x, row, i;
        u32 p2;
        const int row_y[6] = { 300, 370, 440, 510, 580, 650 };
        /* full frame each present — no double-buffer ghost */
        blit_scale(plt);
        for (i = 0; i < SCR_W * SCR_H; i++) {
          u32 c = dst[i];
          u32 r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
          dst[i] = 0xFF000000u | ((r / 3) << 16) | ((g / 3) << 8) | (b / 3);
        }
        for (y = 160; y < 780; y++)
          for (x = 300; x < 1620; x++)
            dst[y * SCR_W + x] = 0xFF1A1035u;
        for (y = 180; y < 260; y++)
          for (x = 300; x < 1620; x++)
            dst[y * SCR_W + x] = 0xFF6B2D9Bu;
        draw_str5(dst, SCR_W, 480, 190, "PAUSE MENU", 0xFFFFFFFFu, hud_scale() + 1);
        for (row = 0; row < 6; row++) {
          u32 bg = (row == sel) ? 0xFF2A6AEBu : 0xFF2A2045u;
          int yy = row_y[row];
          for (y = yy; y < yy + 56; y++)
            for (x = 380; x < 1540; x++)
              dst[y * SCR_W + x] = bg;
          if (row == 0) {
            if (g_gbc_cfg.aspect == 0) draw_str5(dst, SCR_W, 420, yy + 12, "ASPECT  NATIVE", 0xFFFFFFFFu, hud_scale());
            else if (g_gbc_cfg.aspect == 1) draw_str5(dst, SCR_W, 420, yy + 12, "ASPECT  7:12", 0xFFFFFFFFu, hud_scale());
            else if (g_gbc_cfg.aspect == 2) draw_str5(dst, SCR_W, 420, yy + 12, "ASPECT  16:9", 0xFFFFFFFFu, hud_scale());
            else draw_str5(dst, SCR_W, 420, yy + 12, "ASPECT  AUTO FIT", 0xFFFFFFFFu, hud_scale());
          } else if (row == 1) {
            if (g_gbc_cfg.res == 0) draw_str5(dst, SCR_W, 420, yy + 12, "GAME RES  720P", 0xFFFFFFFFu, hud_scale());
            else if (g_gbc_cfg.res == 1) draw_str5(dst, SCR_W, 420, yy + 12, "GAME RES  1080P", 0xFFFFFFFFu, hud_scale());
            else if (g_gbc_cfg.res == 2) draw_str5(dst, SCR_W, 420, yy + 12, "GAME RES  1440P", 0xFFFFFFFFu, hud_scale());
            else draw_str5(dst, SCR_W, 420, yy + 12, "GAME RES  AUTO", 0xFFFFFFFFu, hud_scale());
          } else if (row == 2) {
            draw_str5(dst, SCR_W, 420, yy + 12, "BIND A  CYCLE", 0xFFFFFFFFu, hud_scale());
          } else if (row == 3) {
            draw_str5(dst, SCR_W, 420, yy + 12, "SAVE GAME", 0xFFFFFF00u, hud_scale());
          } else if (row == 4) {
            draw_str5(dst, SCR_W, 420, yy + 12, "EXIT GAME", 0xFFFFFFFFu, hud_scale());
          } else {
            draw_str5(dst, SCR_W, 420, yy + 12, "RESUME", 0xFFFFFFFFu, hud_scale());
          }
        }
        draw_str5(dst, SCR_W, 360, 710, "UP DOWN MOVE  CROSS OK  OPTIONS BACK", 0xFFCCCCCCu, hud_scale());
        plt_present(plt);
        p2 = plt_pad_read(plt);
        if (p2 == 0xffffffffu || p2 == 0xFFFFFFFF) p2 = 0;
        {
          int stick_up = (plt->stick_ly < -55);
          int stick_down = (plt->stick_ly > 55);
          u32 pressed = p2 & ~prev;
          int up_edge = (stick_up && !prev_su) || (pressed & DS_UP);
          int down_edge = (stick_down && !prev_sd) || (pressed & DS_DOWN);
          /* only one move per edge — prevents bounce */
          if (up_edge && !down_edge) { sel--; if (sel < 0) sel = 5; }
          else if (down_edge && !up_edge) { sel++; if (sel > 5) sel = 0; }
          if (pressed & DS_CROSS) {
            if (sel == 0) {
              g_gbc_cfg.aspect = (g_gbc_cfg.aspect + 1) % 4;
              gbc_config_save(plt, &g_gbc_cfg);
            } else if (sel == 1) {
              g_gbc_cfg.res = (g_gbc_cfg.res + 1) % 4;
              gbc_config_save(plt, &g_gbc_cfg);
            } else if (sel == 2) {
              if (g_gbc_cfg.btn_a == DS_CROSS) g_gbc_cfg.btn_a = DS_CIRCLE;
              else if (g_gbc_cfg.btn_a == DS_CIRCLE) g_gbc_cfg.btn_a = DS_SQUARE;
              else if (g_gbc_cfg.btn_a == DS_SQUARE) g_gbc_cfg.btn_a = DS_TRIANGLE;
              else g_gbc_cfg.btn_a = DS_CROSS;
              gbc_config_save(plt, &g_gbc_cfg);
            } else if (sel == 3) {
              /* battery / cart RAM .sav — same as game save data */
              sram_save_force(plt, rom_path);
            } else if (sel == 4) {
              pause = 0;
              exit_req = 1;
              sram_save(plt, rom_path); /* only if SRAM nonzero */
            } else {
              pause = 0;
            }
          }
          if (pressed & DS_OPTIONS) pause = 0;
          if (pressed & DS_CIRCLE) pause = 0;
          prev = p2;
          prev_su = stick_up;
          prev_sd = stick_down;
        }
        plt_sleep_ms(plt, 8);
      }
      continue;
    }

    run_frame();
    blit_scale(plt);
    /* debug HUD removed for clean gameplay */
    plt_present(plt);
    /* Feed audio every frame (required on PS) — ch1+ch2 square alpha APU */
    if (plt->aud_out && plt->audio_handle >= 0 && plt->audio_grain > 0) {
      u32 g = plt->audio_grain;
      static s16 abuf[2048];
      u32 i;
      if (g > 1024) g = 1024;
      /* live volume from env register */
      if (apu_ch1_on) apu_vol = ((io[0x12] >> 4) & 0x0F) * 280;
      if (apu_ch2_on) apu_ch2_vol = ((io[0x17] >> 4) & 0x0F) * 280;
      if (!(io[0x26] & 0x80)) { apu_master = 0; } else { apu_master = 1; }
      for (i = 0; i < g; i++) {
        s32 mix = 0;
        static s32 lp;
        if (apu_master && apu_ch1_on && apu_vol > 0 && apu_period > 1) {
          int duty = (io[0x11] >> 6) & 3; /* 12.5/25/50/75 */
          int th;
          apu_sample_phase++;
          if (apu_sample_phase >= apu_period) apu_sample_phase = 0;
          th = apu_period >> 3;
          if (duty == 1) th = apu_period >> 2;
          else if (duty == 2) th = apu_period >> 1;
          else if (duty == 3) th = (apu_period * 3) >> 2;
          if (th < 1) th = 1;
          {
            s32 s = (apu_sample_phase < th) ? apu_vol : -apu_vol;
            if (apu_sample_phase == 0 || apu_sample_phase == th)
              s /= 2; /* soften edge */
            mix += s;
          }
        }
        if (apu_master && apu_ch2_on && apu_ch2_vol > 0 && apu_ch2_period > 1) {
          int duty = (io[0x16] >> 6) & 3;
          int th;
          apu_ch2_phase++;
          if (apu_ch2_phase >= apu_ch2_period) apu_ch2_phase = 0;
          th = apu_ch2_period >> 3;
          if (duty == 1) th = apu_ch2_period >> 2;
          else if (duty == 2) th = apu_ch2_period >> 1;
          else if (duty == 3) th = (apu_ch2_period * 3) >> 2;
          if (th < 1) th = 1;
          {
            s32 s = (apu_ch2_phase < th) ? apu_ch2_vol : -apu_ch2_vol;
            if (apu_ch2_phase == 0 || apu_ch2_phase == th) s /= 2;
            mix += s;
          }
        }
        /* soft wave (quiet) */
        if (0 && apu_master && apu_wave_on && apu_wave_vol_code && apu_wave_period > 1) {
          int idx, nibble, sample;
          apu_wave_phase++;
          if (apu_wave_phase >= apu_wave_period) {
            apu_wave_phase = 0;
          }
          /* advance wave position slowly with phase wrap counter */
          {
            static int wave_pos;
            if (apu_wave_phase == 0) wave_pos = (wave_pos + 1) & 31;
            idx = wave_pos >> 1;
            nibble = wave_ram[idx];
            sample = (wave_pos & 1) ? (nibble & 0x0F) : (nibble >> 4);
            if (apu_wave_vol_code == 2) sample >>= 1;
            else if (apu_wave_vol_code == 3) sample >>= 2;
            else if (apu_wave_vol_code != 1) sample = 0;
            mix += (sample - 8) * 300;
          }
        }
        /* soft noise off — was harsh */
        if (0 && apu_master && apu_noise_on && apu_noise_vol > 0) {
          apu_noise_phase++;
          if (apu_noise_phase >= apu_noise_period) {
            int xor_;
            apu_noise_phase = 0;
            xor_ = (apu_lfsr ^ (apu_lfsr >> 1)) & 1;
            apu_lfsr = (u16)((apu_lfsr >> 1) | (xor_ << 14));
            if (io[0x22] & 8) /* width 7 */
              apu_lfsr = (u16)((apu_lfsr & ~0x40) | (xor_ << 6));
          }
          mix += (apu_lfsr & 1) ? (apu_noise_vol / 3) : -(apu_noise_vol / 3);
        }
        /* stronger low-pass */
        lp = (lp * 7 + mix) / 8;
        mix = lp;
        if (mix > 12000) mix = 12000;
        if (mix < -12000) mix = -12000;
        abuf[i * 2] = (s16)mix;
        abuf[i * 2 + 1] = (s16)mix;
      }
      NC(plt->gadget, plt->aud_out, (u64)(u32)plt->audio_handle, (u64)abuf, (u64)g, 0, 0, 0);
    }
    if ((pad & DS_CIRCLE) && (pad & DS_TRIANGLE) && frames > 60) {
      hold++;
      if (hold > 40) break;
    } else hold = 0;
    plt_sleep_ms(plt, 8);
  }
  } /* exit_req scope */
  sram_save(plt, rom_path);
  plt_log(plt, "[GBC] soft end\n");
  return 0;
}
