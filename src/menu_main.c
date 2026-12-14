/* Game Boy Color PS5 — SWRR menu shell
 * v0.1.0  ALPHA  by Kimi
 * Based on DooMC0re platform layer (video + DualSense).
 * Target host: Star Wars Racer Revenge EUR (CUSA03492) + LuaC0re
 *
 * Full-screen text menu with DualSense navigation.
 */

#include "platform.h"
#include "libc_stubs.h"
#include "usb.h"
#include "bios_embedded.h"
#include "gbc_soft.h"
#include "gbc_config.h"
#include "saturn_ftp.h"
#include "saturn_core.h"
#include "saturn_http.h"
#include "saturn_usb_storage.h"

/* DualSense button bits (from DooMC0re) */
#define DS_CROSS     0x00004000u
#define DS_CIRCLE    0x00002000u
#define DS_SQUARE    0x00008000u
#define DS_TRIANGLE  0x00001000u
#define DS_L1        0x00000400u
#define DS_R1        0x00000800u
#define DS_L2        0x00000100u
#define DS_R2        0x00000200u
#define DS_UP        0x00000010u
#define DS_DOWN      0x00000040u
#define DS_LEFT      0x00000080u
#define DS_RIGHT     0x00000020u
#define DS_OPTIONS   0x00000008u
#define DS_L3        0x00000002u
#define DS_R3        0x00000004u

#define STICK_THRESH  40

/* Simple 8x8 font (public-domain style, ASCII 32-90) */
static const u8 font8x8[59][8] = {
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* space */
  {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* ! */
  {0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00}, /* " */
  {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, /* # */
  {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, /* $ */
  {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, /* % */
  {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, /* & */
  {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, /* ' */
  {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, /* ( */
  {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, /* ) */
  {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* * */
  {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, /* + */
  {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, /* , */
  {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, /* - */
  {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, /* . */
  {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, /* / */
  {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, /* 0 */
  {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, /* 1 */
  {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, /* 2 */
  {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, /* 3 */
  {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, /* 4 */
  {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, /* 5 */
  {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, /* 6 */
  {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, /* 7 */
  {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, /* 8 */
  {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, /* 9 */
  {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, /* : */
  {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, /* ; */
  {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, /* < */
  {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, /* = */
  {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, /* > */
  {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, /* ? */
  {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, /* @ */
  {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, /* A */
  {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, /* B */
  {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, /* C */
  {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, /* D */
  {0x7F,0x06,0x06,0x3E,0x06,0x06,0x7F,0x00}, /* E */
  {0x7F,0x06,0x06,0x3E,0x06,0x06,0x06,0x00}, /* F */
  {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, /* G */
  {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, /* H */
  {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* I */
  {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, /* J */
  {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, /* K */
  {0x06,0x06,0x06,0x06,0x06,0x06,0x7F,0x00}, /* L */
  {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00}, /* M */
  {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, /* N */
  {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, /* O */
  {0x3F,0x66,0x66,0x3E,0x06,0x06,0x06,0x00}, /* P */
  {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, /* Q */
  {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, /* R */
  {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, /* S */
  {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* T */
  {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, /* U */
  {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* V */
  {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, /* W */
  {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, /* X */
  {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, /* Y */
  {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, /* Z */
};

static void draw_char(u32 *fb, int x, int y, char c, u32 color, int scale)
{
  int idx = (int)c - 32;
  if (idx < 0 || idx >= 59) idx = 0;
  const u8 *glyph = font8x8[idx];
  for (int row = 0; row < 8; row++) {
    u8 bits = glyph[row];
    for (int col = 0; col < 8; col++) {
      if (bits & (1 << col)) {
        for (int sy = 0; sy < scale; sy++) {
          for (int sx = 0; sx < scale; sx++) {
            int px = x + col * scale + sx;
            int py = y + row * scale + sy;
            if (px >= 0 && px < SCR_W && py >= 0 && py < SCR_H)
              fb[py * SCR_W + px] = color;
          }
        }
      }
    }
  }
}

static void draw_text(u32 *fb, int x, int y, const char *s, u32 color, int scale)
{
  if (!s) return;
  while (*s) {
    draw_char(fb, x, y, *s, color, scale);
    x += 8 * scale + 2;
    s++;
  }
}

static void fill_rect(u32 *fb, int x, int y, int w, int h, u32 color)
{
  for (int py = y; py < y + h && py < SCR_H; py++) {
    if (py < 0) continue;
    for (int px = x; px < x + w && px < SCR_W; px++) {
      if (px >= 0) fb[py * SCR_W + px] = color;
    }
  }
}


/* ---- Menu state ---- */
struct platform g_plt;

#define LANG_EN 0
#define LANG_RU 1
#define MAX_FILES 48
#define MAX_NAME  64

#define PAGE_MAIN     0
#define PAGE_SETTINGS 1
#define PAGE_ABOUT    2
#define PAGE_GAMES    3
#define PAGE_BIOS     4
#define PAGE_SAVES    5
#define PAGE_DETAIL   6

int g_show_fps = 1;
int g_fps_pos = 2; /* 0 left 1 center 2 right */
static int lang = LANG_EN;
static int page = PAGE_MAIN;
static int menu_dirty = 1; /* first frame */
static int menu_tick;
static int selected = 0;
static int detail_index = 0;  /* game selected for detail/launch test */
static int running = 1;
static u32 prev_buttons = 0;
static int prev_stick_up = 0, prev_stick_down = 0;

/* Scanned file lists */
static char games_list[MAX_FILES][MAX_NAME];
static int  games_count = 0;
static char bios_list[MAX_FILES][MAX_NAME];
static int  bios_count = 0;
static char saves_list[MAX_FILES][MAX_NAME];
static int  saves_count = 0;
static int  scan_done = 0;
static char scan_status[80];

/* Paths: scan PS5 system-mounted USB volumes (usb0..usb7) and extended volumes. */
static const char *games_paths[] = {
  /* roots first — game.chd in disk root, no GBC/games needed */
  "/av_contents/content_tmp",
  "/saturn_usb",
  "/ps1_usb",
  "/mnt/usb0",
  "/mnt/usb1",
  "/mnt/usb2",
  "/mnt/usb3",
  "/mnt/ext0",
  "/mnt/ext1",
  "/savedata0/gbc/games",
  "/av_contents/content_tmp/GBC/games",
  "/saturn_usb/games",
  "/saturn_usb/GBC/games",
  "/saturn_usb/gbc/games",
  "/gbc_usb/GBC",
  "/ps1_usb/games",
  "/ps1_usb/GBC/games",
  "/mnt/usb0/GBC/games",
  "/mnt/usb0/gbc/games",
  "/mnt/usb0/games",
  "/mnt/usb0/GBC",
  "/mnt/usb0/saturn",
  "/mnt/usb0",
  "/mnt/usb1/GBC/games",
  "/mnt/usb1/gbc/games",
  "/mnt/usb1/games",
  "/mnt/usb1/GBC",
  "/mnt/usb1/saturn",
  "/mnt/usb1",
  "/mnt/usb2/GBC/games",
  "/mnt/usb2/gbc/games",
  "/mnt/usb2/games",
  "/mnt/usb2/GBC",
  "/mnt/usb2/saturn",
  "/mnt/usb2",
  "/mnt/usb3/GBC/games",
  "/mnt/usb3/gbc/games",
  "/mnt/usb3/games",
  "/mnt/usb3/GBC",
  "/mnt/usb3/saturn",
  "/mnt/usb3",
  "/mnt/usb4/GBC/games",
  "/mnt/usb4/gbc/games",
  "/mnt/usb4/games",
  "/mnt/usb4/GBC",
  "/mnt/usb4/saturn",
  "/mnt/usb4",
  "/mnt/usb5/GBC/games",
  "/mnt/usb5/gbc/games",
  "/mnt/usb5/games",
  "/mnt/usb5/GBC",
  "/mnt/usb5/saturn",
  "/mnt/usb5",
  "/mnt/usb6/GBC/games",
  "/mnt/usb6/gbc/games",
  "/mnt/usb6/games",
  "/mnt/usb6/GBC",
  "/mnt/usb6/saturn",
  "/mnt/usb6",
  "/mnt/usb7/GBC/games",
  "/mnt/usb7/gbc/games",
  "/mnt/usb7/games",
  "/mnt/usb7/GBC",
  "/mnt/usb7/saturn",
  "/mnt/usb7",
  "/mnt/ext0/GBC/games",
  "/mnt/ext0/gbc/games",
  "/mnt/ext0/games",
  "/mnt/ext0/GBC",
  "/mnt/ext0",
  "/mnt/ext1/GBC/games",
  "/mnt/ext1/gbc/games",
  "/mnt/ext1/games",
  "/mnt/ext1/GBC",
  "/mnt/ext1",
  "/data/homebrew/PPSA22145/games",
  "/data/homebrew/gbc/games",
  "/user/home/gbc/games",
  0
};
static const char *bios_paths[] = {
  "/av_contents/content_tmp/core",
  "/savedata0/gbc/core",
  "/savedata0/gbc/bios",
  "/av_contents/content_tmp/bios",
  "/saturn_usb/bios",
  "/saturn_usb/GBC/bios",
  "/ps1_usb/bios",
  "/mnt/usb0/GBC/bios",
  "/mnt/usb0/gbc/bios",
  "/mnt/usb0/bios",
  "/mnt/usb1/GBC/bios",
  "/mnt/usb1/gbc/bios",
  "/mnt/usb1/bios",
  "/mnt/usb2/GBC/bios",
  "/mnt/usb2/gbc/bios",
  "/mnt/usb2/bios",
  "/mnt/usb3/GBC/bios",
  "/mnt/usb3/gbc/bios",
  "/mnt/usb3/bios",
  "/mnt/usb4/GBC/bios",
  "/mnt/usb4/gbc/bios",
  "/mnt/usb4/bios",
  "/mnt/usb5/GBC/bios",
  "/mnt/usb5/gbc/bios",
  "/mnt/usb5/bios",
  "/mnt/usb6/GBC/bios",
  "/mnt/usb6/gbc/bios",
  "/mnt/usb6/bios",
  "/mnt/usb7/GBC/bios",
  "/mnt/usb7/gbc/bios",
  "/mnt/usb7/bios",
  "/mnt/ext0/GBC/bios",
  "/mnt/ext0/bios",
  "/mnt/ext1/GBC/bios",
  "/mnt/ext1/bios",
  "/data/homebrew/PPSA22145/bios",
  "/data/homebrew/gbc/bios",
  0
};
static const char *saves_paths[] = {
  "/av_contents/content_tmp/saves",
  "/savedata0/gbc/saves",
  "/savedata0/saturn",
  "/mnt/usb0/GBC/Save",
  "/mnt/usb0/GBC/save",
  "/mnt/usb0/gbc/Save",
  "/mnt/usb0/gbc/save",
  "/mnt/usb0/GBC-Save",
  "/mnt/usb0/Save",
  "/mnt/usb0/saves",
  "/mnt/usb1/GBC/Save",
  "/mnt/usb1/GBC/save",
  "/mnt/usb1/gbc/Save",
  "/mnt/usb1/gbc/save",
  "/mnt/usb1/GBC-Save",
  "/mnt/usb1/Save",
  "/mnt/usb1/saves",
  "/mnt/usb2/GBC/Save",
  "/mnt/usb2/GBC/save",
  "/mnt/usb2/gbc/Save",
  "/mnt/usb2/gbc/save",
  "/mnt/usb2/GBC-Save",
  "/mnt/usb2/Save",
  "/mnt/usb2/saves",
  "/mnt/usb3/GBC/Save",
  "/mnt/usb3/GBC/save",
  "/mnt/usb3/gbc/Save",
  "/mnt/usb3/gbc/save",
  "/mnt/usb3/GBC-Save",
  "/mnt/usb3/Save",
  "/mnt/usb3/saves",
  "/mnt/usb4/GBC/Save",
  "/mnt/usb4/GBC/save",
  "/mnt/usb4/gbc/Save",
  "/mnt/usb4/gbc/save",
  "/mnt/usb4/GBC-Save",
  "/mnt/usb4/Save",
  "/mnt/usb4/saves",
  "/mnt/usb5/GBC/Save",
  "/mnt/usb5/GBC/save",
  "/mnt/usb5/gbc/Save",
  "/mnt/usb5/gbc/save",
  "/mnt/usb5/GBC-Save",
  "/mnt/usb5/Save",
  "/mnt/usb5/saves",
  "/mnt/usb6/GBC/Save",
  "/mnt/usb6/GBC/save",
  "/mnt/usb6/gbc/Save",
  "/mnt/usb6/gbc/save",
  "/mnt/usb6/GBC-Save",
  "/mnt/usb6/Save",
  "/mnt/usb6/saves",
  "/mnt/usb7/GBC/Save",
  "/mnt/usb7/GBC/save",
  "/mnt/usb7/gbc/Save",
  "/mnt/usb7/gbc/save",
  "/mnt/usb7/GBC-Save",
  "/mnt/usb7/Save",
  "/mnt/usb7/saves",
  "/mnt/ext0/GBC/Save",
  "/mnt/ext0/GBC/save",
  "/mnt/ext0/Save",
  "/mnt/ext0/saves",
  "/mnt/ext1/GBC/Save",
  "/mnt/ext1/GBC/save",
  "/mnt/ext1/Save",
  "/mnt/ext1/saves",
  "/data/homebrew/PPSA22145/saves",
  "/data/homebrew/gbc/saves",
  0
};
/* Extra display fields for games */
static char games_tag[MAX_FILES][16];   /* region/version tag */
static char games_fmt[MAX_FILES][8];    /* CHD/CUE/ISO/... */


/* ---- simple string helpers (no libc dependency beyond what we have) ---- */
static int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void str_copy(char *d, const char *s, int max) {
  int i = 0;
  while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
  d[i] = 0;
}
static int str_eq_icase(const char *a, const char *b) {
  while (*a && *b) {
    char ca = *a, cb = *b;
    if (ca >= 'A' && ca <= 'Z') ca += 32;
    if (cb >= 'A' && cb <= 'Z') cb += 32;
    if (ca != cb) return 0;
    a++; b++;
  }
  return *a == 0 && *b == 0;
}
static int ends_with_icase(const char *name, const char *ext) {
  int nl = str_len(name), el = str_len(ext);
  if (nl < el) return 0;
  return str_eq_icase(name + nl - el, ext);
}
static int is_game_name(const char *n) {
  /* .bin tracks OK; skip typical BIOS filenames in game list */
  if (ends_with_icase(n, ".bin")) {
    if (str_eq_icase(n, "bios.bin") || str_eq_icase(n, "scph.bin") ||
        str_eq_icase(n, "sega_101.bin") || str_eq_icase(n, "mpr-17933.bin"))
      return 0;
    /* short names like "PS1.00 (JAP-RF).bin" still show if user put in games —
       prefer Track in name or size handled elsewhere; allow all .bin for now except above */
  }
  return ends_with_icase(n, ".gbc") || ends_with_icase(n, ".gb") ||
         ends_with_icase(n, ".sgb") || ends_with_icase(n, ".zip") ||
         ends_with_icase(n, ".chd") || ends_with_icase(n, ".cue") ||
         ends_with_icase(n, ".iso") || ends_with_icase(n, ".bin");
}
static int is_bios_name(const char *n) {
  /* CORE manager: stored runtime/core/bios blobs (HTTP upload) */
  if (ends_with_icase(n, ".bin")) return 1;
  if (ends_with_icase(n, ".bundle")) return 1;
  if (ends_with_icase(n, ".elf")) return 1;
  if (ends_with_icase(n, ".core")) return 1;
  return 0;
}
static int is_save_name(const char *n) {
  return ends_with_icase(n, ".srm") || ends_with_icase(n, ".state") ||
         ends_with_icase(n, ".state0") || ends_with_icase(n, ".sav") ||
         ends_with_icase(n, ".mcr");
}

static void detect_fmt(const char *n, char *out) {
  if (ends_with_icase(n, ".gbc")) str_copy(out, "GBC", 8);
  else if (ends_with_icase(n, ".gb")) str_copy(out, "GB", 8);
  else if (ends_with_icase(n, ".sgb")) str_copy(out, "SGB", 8);
  else if (ends_with_icase(n, ".zip")) str_copy(out, "ZIP", 8);
  else if (ends_with_icase(n, ".bin")) str_copy(out, "BIN", 8);
  else str_copy(out, "ROM", 8);
}

/* Parse (USA)/(Europe)/(Japan)/Rev from filename into short tag */
static void detect_tag(const char *n, char *out) {
  out[0] = 0;
  /* simple substring search */
  const char *tags[][2] = {
    {"(USA)", "USA"}, {"(US)", "USA"}, {"(Europe)", "EUR"},
    {"(EUR)", "EUR"}, {"(Japan)", "JPN"}, {"(JP)", "JPN"},
    {"(World)", "WLD"}, {"(Rev A)", "RevA"}, {"(Rev B)", "RevB"},
    {"(Rev 1)", "Rev1"}, {"(Proto)", "PROTO"}, {"(Beta)", "BETA"},
    {0, 0}
  };
  for (int t = 0; tags[t][0]; t++) {
    const char *pat = tags[t][0];
    int pl = str_len(pat);
    for (int i = 0; n[i]; i++) {
      int ok = 1;
      for (int j = 0; j < pl; j++) {
        char a = n[i+j], b = pat[j];
        if (!a) { ok = 0; break; }
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) { ok = 0; break; }
      }
      if (ok) {
        str_copy(out, tags[t][1], 16);
        return;
      }
    }
  }
  str_copy(out, "-", 16);
}

static int name_already_in(char list[][MAX_NAME], int count, const char *name) {
  for (int i = 0; i < count; i++)
    if (str_eq_icase(list[i], name)) return 1;
  return 0;
}

/* Dirent layouts to try:
 *  A) FreeBSD amd64: ino8+off8+reclen2+type1+namlen1+name  -> reclen@16 name@20
 *  B) Compact (DooMC0re): reclen@4 name@8
 */
#define DT_DIR 4
#define O_RDONLY 0
#define O_DIRECTORY 0x00020000

static char scan_diag[96];
static char ftp_status[64];
static char ftp_status2[64];
static int upload_mode;
static int active_bios; /* index into bios_list, -1 none */
static char active_bios_name[MAX_NAME];
static int  paths_opened = 0;
static int  paths_tried = 0;
static int  usb_mount_dirs_opened = 0;

static int name_ok(const char *name)
{
  if (!name || !name[0] || name[0] == '.') return 0;
  /* printable ASCII only */
  for (const char *c = name; *c; c++) {
    if ((u8)*c < 0x20 || (u8)*c > 0x7E) return 0;
  }
  return 1;
}

static int parse_dirents(u8 *buf, int n, char list[][MAX_NAME], int *found,
                         int max, int (*filter)(const char *),
                         int reclen_off, int name_off, int type_off,
                         char subdirs[][MAX_NAME], int *nsub, int maxsub)
{
  int off = 0;
  while (off + 8 < n) {
    u16 reclen = *(u16 *)(buf + off + reclen_off);
    if (reclen < 8 || off + reclen > n) break;
    const char *name = (const char *)(buf + off + name_off);
    u8 dtype = (type_off >= 0) ? buf[off + type_off] : 0;
    if (name_ok(name)) {
      if (filter && filter(name) && *found < max) {
        str_copy(list[*found], name, MAX_NAME);
        (*found)++;
      }
      /* collect possible subdirs (no dot, no extension-like name) */
      if (subdirs && nsub && *nsub < maxsub) {
        int has_dot = 0;
        for (const char *c = name; *c; c++) if (*c == '.') has_dot = 1;
        if (!has_dot || dtype == DT_DIR) {
          /* skip if already looks like a file we want */
          if (!(filter && filter(name))) {
            str_copy(subdirs[*nsub], name, MAX_NAME);
            (*nsub)++;
          }
        }
      }
    }
    off += reclen;
  }
  return *found;
}

static s32 open_dir(const char *path)
{
  if (!g_plt.kopen) return -1;
  s32 fd = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)path, (u64)O_DIRECTORY, 0, 0, 0, 0);
  if (fd < 0)
    fd = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)path, (u64)O_RDONLY, 0, 0, 0, 0);
  return fd;
}

/* Scan directory; optionally return subdir names for one-level recurse */
static int scan_one_dir(const char *path, char list[][MAX_NAME], int *count,
                        int (*filter)(const char *), int max,
                        char subdirs[][MAX_NAME], int *nsub, int maxsub)
{
  *count = 0;
  if (nsub) *nsub = 0;
  if (!g_plt.kopen || !g_plt.getdents || !g_plt.kclose) return -1;

  paths_tried++;
  s32 fd = open_dir(path);
  if (fd < 0) return -1;
  paths_opened++;
  if (str_eq_icase(path, "/mnt/usb") ||
      (path[0] == '/' && path[1] == 'm' && path[2] == 'n' && path[3] == 't' && path[4] == '/' &&
       ((path[5] == 'u' && path[6] == 's' && path[7] == 'b') ||
        (path[5] == 'e' && path[6] == 'x' && path[7] == 't'))))
    usb_mount_dirs_opened++;

  u8 buf[4096];
  int found = 0;
  for (;;) {
    s32 n = (s32)NC(g_plt.gadget, g_plt.getdents, (u64)fd, (u64)buf, sizeof(buf), 0, 0, 0);
    if (n <= 0) break;
    int before = found;
    /* try FreeBSD64 layout first */
    parse_dirents(buf, n, list, &found, max, filter, 16, 20, 18, subdirs, nsub, maxsub);
    if (found == before) {
      /* fallback compact layout */
      parse_dirents(buf, n, list, &found, max, filter, 4, 8, -1, subdirs, nsub, maxsub);
    }
  }
  NC(g_plt.gadget, g_plt.kclose, (u64)fd, 0, 0, 0, 0, 0);
  *count = found;
  return found;
}

static void join_path(char *out, int max, const char *base, const char *name)
{
  int i = 0;
  while (base[i] && i < max - 2) { out[i] = base[i]; i++; }
  if (i > 0 && out[i-1] != '/') out[i++] = '/';
  int j = 0;
  while (name[j] && i < max - 1) out[i++] = name[j++];
  out[i] = 0;
}

static void add_games_from(const char *path)
{
  char tmp[MAX_FILES][MAX_NAME];
  char subs[24][MAX_NAME];
  int n = 0, ns = 0;
  if (scan_one_dir(path, tmp, &n, is_game_name, MAX_FILES, subs, &ns, 24) < 0)
    return;
  for (int k = 0; k < n && games_count < MAX_FILES; k++) {
    if (name_already_in(games_list, games_count, tmp[k])) continue;
    str_copy(games_list[games_count], tmp[k], MAX_NAME);
    detect_fmt(tmp[k], games_fmt[games_count]);
    detect_tag(tmp[k], games_tag[games_count]);
    games_count++;
  }
  /* one-level recurse into subfolders (e.g. games/Race-Drivin_xxx/) */
  for (int s = 0; s < ns && games_count < MAX_FILES; s++) {
    char subpath[192];
    join_path(subpath, sizeof(subpath), path, subs[s]);
    char tmp2[MAX_FILES][MAX_NAME];
    int n2 = 0;
    if (scan_one_dir(subpath, tmp2, &n2, is_game_name, MAX_FILES, 0, 0, 0) <= 0)
      continue;
    for (int k = 0; k < n2 && games_count < MAX_FILES; k++) {
      if (name_already_in(games_list, games_count, tmp2[k])) continue;
      str_copy(games_list[games_count], tmp2[k], MAX_NAME);
      detect_fmt(tmp2[k], games_fmt[games_count]);
      detect_tag(tmp2[k], games_tag[games_count]);
      games_count++;
    }
  }
}


static void cfg_write_line(struct platform *plt, const char *path, const char *line)
{
  s32 fd;
  int n = 0;
  if (!plt->kopen || !plt->kwrite || !plt->kclose) return;
  while (line[n]) n++;
  fd = (s32)NC(plt->gadget, plt->kopen, (u64)path, (u64)(0x0001|0x0200|0x0400), (u64)0644, 0,0,0);
  if (fd < 0) return;
  NC(plt->gadget, plt->kwrite, (u64)fd, (u64)line, (u64)n, 0,0,0);
  NC(plt->gadget, plt->kclose, (u64)fd, 0,0,0,0,0);
}

static void persist_active_bios(void)
{
  char line[128];
  int i = 0;
  const char *p;
  if (!active_bios_name[0]) return;
  p = "bios=";
  while (*p) line[i++] = *p++;
  p = active_bios_name;
  while (*p && i < 120) line[i++] = *p++;
  line[i++] = '\n';
  line[i] = 0;
  if (g_plt.kmkdir)
    NC(g_plt.gadget, g_plt.kmkdir, (u64)"/av_contents/content_tmp/bios", (u64)0777, 0,0,0,0);
  cfg_write_line(&g_plt, "/av_contents/content_tmp/bios/active.txt", line);
  /* try savedata0 (may fail if RO) */
  if (plt_savedata_begin_write(&g_plt) == 0) {
    if (g_plt.kmkdir)
      NC(g_plt.gadget, g_plt.kmkdir, (u64)"/savedata0/saturn", (u64)0777, 0,0,0,0);
    cfg_write_line(&g_plt, "/savedata0/gbc/active_bios.txt", line);
    /* also try copy note */
    cfg_write_line(&g_plt, "/savedata0/gbc/readme.txt",
                   "GBC menu: put BIOS here to keep across runs\n");
    plt_savedata_end_write(&g_plt);
  }
}

static void load_active_bios_pref(void)
{
  static const char *paths[] = {
    "/savedata0/gbc/active_bios.txt",
    "/av_contents/content_tmp/bios/active.txt",
    0
  };
  char buf[128];
  for (int p = 0; paths[p]; p++) {
    s32 fd;
    s32 n;
    if (!g_plt.kopen) return;
    fd = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)paths[p], (u64)0, (u64)0, 0,0,0);
    if (fd < 0) continue;
    for (int i = 0; i < 127; i++) buf[i] = 0;
    n = (s32)NC(g_plt.gadget, g_plt.kread, (u64)fd, (u64)buf, (u64)127, 0,0,0);
    NC(g_plt.gadget, g_plt.kclose, (u64)fd, 0,0,0,0,0);
    if (n <= 5) continue;
    /* expect bios=name */
    if (buf[0]=='b' && buf[1]=='i' && buf[2]=='o' && buf[3]=='s' && buf[4]=='=') {
      int i = 0;
      char *s = buf + 5;
      while (s[i] && s[i] != '\n' && s[i] != '\r' && i < MAX_NAME-1) {
        active_bios_name[i] = s[i];
        i++;
      }
      active_bios_name[i] = 0;
      break;
    }
  }
  /* match index */
  active_bios = -1;
  for (int i = 0; i < bios_count; i++) {
    if (active_bios_name[0] && str_eq_icase(bios_list[i], active_bios_name)) {
      active_bios = i;
      break;
    }
  }
  if (active_bios < 0 && bios_count > 0) {
    active_bios = 0;
    str_copy(active_bios_name, bios_list[0], MAX_NAME);
  }
}

static void scan_all(void)
{
  games_count = 0;
  bios_count = 0;
  saves_count = 0;
  active_bios = -1;
  active_bios_name[0] = 0;
  paths_opened = 0;
  paths_tried = 0;
  usb_mount_dirs_opened = 0;
  scan_diag[0] = 0;

  /* Scan content_tmp (FTP/HTTP uploads) */
  for (int i = 0; games_paths[i] && games_count < MAX_FILES; i++)
    add_games_from(games_paths[i]);

  for (int i = 0; bios_paths[i] && bios_count < MAX_FILES; i++) {
    char tmp[MAX_FILES][MAX_NAME];
    int n = 0;
    if (scan_one_dir(bios_paths[i], tmp, &n, is_bios_name, MAX_FILES, 0, 0, 0) <= 0)
      continue;
    for (int k = 0; k < n && bios_count < MAX_FILES; k++) {
      if (name_already_in(bios_list, bios_count, tmp[k])) continue;
      str_copy(bios_list[bios_count], tmp[k], MAX_NAME);
      bios_count++;
    }
  }

  for (int i = 0; saves_paths[i] && saves_count < MAX_FILES; i++) {
    char tmp[MAX_FILES][MAX_NAME];
    int n = 0;
    if (scan_one_dir(saves_paths[i], tmp, &n, is_save_name, MAX_FILES, 0, 0, 0) <= 0)
      continue;
    for (int k = 0; k < n && saves_count < MAX_FILES; k++) {
      if (name_already_in(saves_list, saves_count, tmp[k])) continue;
      str_copy(saves_list[saves_count], tmp[k], MAX_NAME);
      saves_count++;
    }
  }

  load_active_bios_pref();
  gbc_config_load(&g_plt, &g_gbc_cfg);
  if (games_count + bios_count + saves_count > 0)
    str_copy(scan_diag, "FOUND IN ROOT OR FOLDERS", 96);
  else if (paths_opened > 0)
    str_copy(scan_diag, "NO FILES - USE UPLOAD", 96);
  else
    str_copy(scan_diag, "NO FILES - USE UPLOAD", 96);
  /* refresh G:B:S counter */
  {
    char *s = scan_status;
    *s++ = 'G'; *s++ = ':';
    *s++ = '0' + (games_count / 10) % 10;
    *s++ = '0' + games_count % 10;
    *s++ = ' '; *s++ = 'B'; *s++ = ':';
    *s++ = '0' + (bios_count / 10) % 10;
    *s++ = '0' + bios_count % 10;
    *s++ = ' '; *s++ = 'S'; *s++ = ':';
    *s++ = '0' + (saves_count / 10) % 10;
    *s++ = '0' + saves_count % 10;
    *s = 0;
  }
}



/* Main menu items (fixed) */
static const char *main_en[] = {
  "GAME LIBRARY",
  "SAVE DATA",
  "SETTINGS",
  "ABOUT",
  "EXIT MENU",
  0
};
static const char *main_ru[] = {
  "BIBLIOTEKA IGR",
  "SOHRANENIYA",
  "NASTROIKI",
  "O PROGRAMME",
  "VYHOD",
  0
};
static const char *settings_en[] = {
  "ASPECT: NATIVE",
  "GAME RES: 1080P",
  "LANGUAGE: ENGLISH",
  "FPS COUNTER: ON",
  "BIND: A=CROSS",
  "MOUNT USB",
  "START UPLOAD",
  "BACK",
  0
};
static const char *settings_ru[] = {
  "ASPECT: NATIVE",
  "GAME RES: 1080P",
  "YAZYK: RUSSKIY",
  "FPS: VKL",
  "BIND: A=CROSS",
  "MOUNT USB",
  "START UPLOAD",
  "NAZAD",
  0
};
static const char *about_en[] = {
  "GAME BOY COLOR PS5 v0.1.0",
  "CREATED BY: KIMI",
  "HOST: SWRR EUR",
  "FW TARGET: 13.60",
  "ALPHA TEST",
  "BACK",
  0
};
static const char *about_ru[] = {
  "GAME BOY COLOR PS5 v0.1.0",
  "AVTOR: KIMI",
  "HOST: SWRR EUR",
  "FW: 13.60",
  "ALPHA TEST",
  "NAZAD",
  0
};

static int list_count_for_page(void)
{
  if (page == PAGE_GAMES) return games_count > 0 ? games_count : 1;
  if (page == PAGE_BIOS)  return bios_count  > 0 ? bios_count  : 1;
  if (page == PAGE_SAVES) return saves_count > 0 ? saves_count : 1;
  if (page == PAGE_DETAIL) return 2; /* LAUNCH TEST + BACK */
  if (page == PAGE_SETTINGS) return 8;
  if (page == PAGE_ABOUT) return 6;
  return 7; /* main */
}

static const char *item_label(int i)
{
  static char empty_msg[40];
  if (page == PAGE_GAMES) {
    static char line[96];
    if (games_count == 0) {
      str_copy(empty_msg, lang == LANG_RU ? "NET IGR (GBC/games)" : "NO GAMES (GBC/games)", 40);
      return empty_msg;
    }
    /* [CHD] Game Name (USA) */
    char *d = line;
    *d++ = '[';
    for (const char *f = games_fmt[i]; *f && d < line + 90; f++) *d++ = *f;
    *d++ = ']'; *d++ = ' ';
    for (const char *f = games_list[i]; *f && d < line + 90; f++) *d++ = *f;
    if (games_tag[i][0] && games_tag[i][0] != '-') {
      *d++ = ' '; *d++ = '(';
      for (const char *f = games_tag[i]; *f && d < line + 90; f++) *d++ = *f;
      *d++ = ')';
    }
    *d = 0;
    return line;
  }
  if (page == PAGE_BIOS) {
    static char bline[96];
    if (bios_count == 0) {
      str_copy(empty_msg, lang == LANG_RU ? "NET BIOS (GBC/bios)" : "NO BIOS (GBC/bios)", 40);
      return empty_msg;
    }
    {
      char *d = bline;
      if (i == active_bios) { *d++ = '*'; *d++ = ' '; }
      else { *d++ = ' '; *d++ = ' '; }
      for (const char *f = bios_list[i]; *f && d < bline + 90; f++) *d++ = *f;
      *d = 0;
    }
    return bline;
  }
  if (page == PAGE_SAVES) {
    if (saves_count == 0) {
      str_copy(empty_msg, lang == LANG_RU ? "NET SEYVOV (GBC-Save)" : "NO SAVES (GBC-Save)", 40);
      return empty_msg;
    }
    return saves_list[i];
  }
  if (page == PAGE_DETAIL) {
    if (i == 0) return lang == LANG_RU ? "ZAPUSK YADRA" : "LAUNCH CORE";
    return lang == LANG_RU ? "NAZAD" : "BACK";
  }
  if (page == PAGE_SETTINGS) {
    static char dyn[40];
    if (i == 0) {
      if (g_gbc_cfg.aspect == 0) str_copy(dyn, "ASPECT: NATIVE", 40);
      else if (g_gbc_cfg.aspect == 1) str_copy(dyn, "ASPECT: 7:12", 40);
      else if (g_gbc_cfg.aspect == 2) str_copy(dyn, "ASPECT: 16:9", 40);
      else str_copy(dyn, "ASPECT: AUTO", 40);
      return dyn;
    }
    if (i == 1) {
      if (g_gbc_cfg.res == 0) str_copy(dyn, "GAME RES: 720P", 40);
      else if (g_gbc_cfg.res == 1) str_copy(dyn, "GAME RES: 1080P", 40);
      else if (g_gbc_cfg.res == 2) str_copy(dyn, "GAME RES: 1440P", 40);
      else str_copy(dyn, "GAME RES: AUTO", 40);
      return dyn;
    }
    if (i == 4) {
      if (g_gbc_cfg.btn_a == DS_CROSS) str_copy(dyn, "BIND A: CROSS", 40);
      else if (g_gbc_cfg.btn_a == DS_CIRCLE) str_copy(dyn, "BIND A: CIRCLE", 40);
      else if (g_gbc_cfg.btn_a == DS_SQUARE) str_copy(dyn, "BIND A: SQUARE", 40);
      else str_copy(dyn, "BIND A: TRIANGLE", 40);
      return dyn;
    }
    const char *s = (lang == LANG_RU) ? settings_ru[i] : settings_en[i];
    if (i == 3) {
      static char fpsl[32];
      if (lang == LANG_RU)
        str_copy(fpsl, g_show_fps ? "FPS: VKL" : "FPS: VYKL", 32);
      else
        str_copy(fpsl, g_show_fps ? "FPS COUNTER: ON" : "FPS COUNTER: OFF", 32);
      return fpsl;
    }
    if (i == 4) {
      static char posl[40];
      if (lang == LANG_RU) {
        if (g_fps_pos == 0) str_copy(posl, "FPS POS: LEVO", 40);
        else if (g_fps_pos == 1) str_copy(posl, "FPS POS: CENTR", 40);
        else str_copy(posl, "FPS POS: PRAVO", 40);
      } else {
        if (g_fps_pos == 0) str_copy(posl, "FPS POS: LEFT", 40);
        else if (g_fps_pos == 1) str_copy(posl, "FPS POS: CENTER", 40);
        else str_copy(posl, "FPS POS: RIGHT", 40);
      }
      return posl;
    }
    return s ? s : "";
  }
  if (page == PAGE_ABOUT) {
    const char *s = (lang == LANG_RU) ? about_ru[i] : about_en[i];
    return s ? s : "";
  }
  return (lang == LANG_RU) ? main_ru[i] : main_en[i];
}

static void draw_menu(void)
{
  u32 *fb = (u32 *)g_plt.fbs[g_plt.active];
  {
    u64 fill = 0xFF1A0A2EFF1A0A2EULL;
    u64 *p = (u64 *)fb;
    int n = (SCR_W * SCR_H) / 2;
    for (int i = 0; i < n; i++) p[i] = fill;
  }

  const u32 white  = 0xFFFFFFFF;
  const u32 cyan   = 0xFF9B59B6;
  const u32 yellow = 0xFFFFD700;
  const u32 gray   = 0xFFAAAAAA;

  draw_text(fb, 80, 40, "GAME BOY COLOR PS5", cyan, 4);
  draw_text(fb, 80, 90, "v0.1.0  ALPHA", gray, 2);
  if (scan_done) {
    draw_text(fb, 500, 90, scan_status, gray, 2);
    draw_text(fb, 80, 120, scan_diag, yellow, 2);   /* USB / scan — left */
    draw_text(fb, 1180, 90, ftp_status, cyan, 2);   /* right top */
    draw_text(fb, 1180, 120, ftp_status2, yellow, 2); /* right second */
  draw_text(fb, 1180, 150, saturn_usb_status(), yellow, 2);
  }

  fill_rect(fb, 60, 140, 1800, 2, cyan);

  const char *title;
  if (lang == LANG_RU) {
    if (page == PAGE_MAIN) title = "GLAVNOE MENU";
    else if (page == PAGE_SETTINGS) title = "NASTROIKI";
    else if (page == PAGE_ABOUT) title = "O PROGRAMME";
    else if (page == PAGE_GAMES) title = "BIBLIOTEKA IGR";
    else if (page == PAGE_BIOS) title = "CORE";
    else if (page == PAGE_DETAIL) title = "DETAILI IGRY";
    else title = "SOHRANENIYA";
  } else {
    if (page == PAGE_MAIN) title = "MAIN MENU";
    else if (page == PAGE_SETTINGS) title = "SETTINGS";
    else if (page == PAGE_ABOUT) title = "ABOUT";
    else if (page == PAGE_GAMES) title = "GAME LIBRARY";
    else if (page == PAGE_BIOS) title = "CORE";
    else if (page == PAGE_DETAIL) title = "GAME DETAIL";
    else title = "SAVE DATA";
  }
  draw_text(fb, 80, 160, title, yellow, 3);

  int n = list_count_for_page();
  int max_visible = 8;
  int start = 0;
  if (n < 1) n = 1;
  if (selected < 0) selected = 0;
  if (selected >= n) selected = n - 1;
  if (selected >= max_visible) start = selected - max_visible + 1;
  if (start < 0) start = 0;

  for (int vis = 0; vis < max_visible; vis++) {
    int i = start + vis;
    if (i >= n) break;
    int y = 240 + vis * 60;
    u32 col = (i == selected) ? yellow : white;
    const char *label = item_label(i);
    if (i == selected) {
      if (label && label[0]) {
        draw_text(fb, 80, y, ">>", cyan, 2);
        if (label && label[0])
        draw_text(fb, 140, y, label, col, 2);
        draw_text(fb, 1600, y, "<<", cyan, 2);
      }
    } else {
      draw_text(fb, 140, y, label, col, 2);
    }
  }

  /* Extra info on game detail page */
  if (page == PAGE_DETAIL && games_count > 0) {
    int di = detail_index;
    if (di < 0) di = 0;
    if (di >= games_count) di = games_count - 1;
    /* full name — draw_char uppercases; scale 2 may be long, use 1 if needed */
    {
      int nlen = 0;
      while (games_list[di][nlen]) nlen++;
      draw_text(fb, 140, 390, games_list[di], white, nlen > 40 ? 1 : 2);
    }
    {
      char info[80];
      char *d = info;
      const char *p;
      p = "FMT: "; while (*p) *d++ = *p++;
      p = games_fmt[di]; while (*p) *d++ = *p++;
      p = "  REG: "; while (*p) *d++ = *p++;
      p = games_tag[di]; while (*p) *d++ = *p++;
      *d = 0;
      draw_text(fb, 140, 460, info, cyan, 2);
    }
    draw_text(fb, 140, 520, "CORE: GBC SOFT", yellow, 2);
    {
      char pathline[120];
      char *d = pathline;
      const char *p = "PATH: /av_contents/content_tmp/";
      while (*p) *d++ = *p++;
      p = games_list[di];
      while (*p && d < pathline + 110) *d++ = *p++;
      *d = 0;
      draw_text(fb, 140, 580, pathline, gray, 1);
    }
  }

  fill_rect(fb, 60, 920, 1800, 2, cyan);
  if (lang == LANG_RU) {
    
  /* FPS overlay */
  if (g_show_fps) {
    static int fps_cnt, fps_shown, fps_tick;
    fps_cnt++;
    fps_tick++;
    if (fps_tick >= 30) {
      fps_shown = fps_cnt * 2;
      if (fps_shown > 99) fps_shown = 99;
      fps_cnt = 0;
      fps_tick = 0;
    }
    {
      char fs[16];
      int fx;
      fs[0]='F'; fs[1]='P'; fs[2]='S'; fs[3]=' ';
      fs[4] = (char)('0' + (fps_shown / 10) % 10);
      fs[5] = (char)('0' + fps_shown % 10);
      fs[6] = 0;
      if (g_fps_pos == 0) fx = 40;
      else if (g_fps_pos == 1) fx = 860;
      else fx = 1680;
      /* yellow background bar for visibility */
      fill_rect(fb, fx - 8, 32, 160, 40, 0xFF000000u);
      draw_text(fb, fx, 36, fs, 0xFFFFFF00u, 3);
    }
  }

  draw_text(fb, 80, 950, "DPAD/STICK: DVIZHENIE  CROSS: VYBOR  CIRCLE: NAZAD", gray, 2);
    draw_text(fb, 80, 990, "L1/R1: VKLADKA  OPTIONS: NASTROIKI  R3: RESCAN LIB", gray, 2);
  } else {
    draw_text(fb, 80, 950, "DPAD/STICK: MOVE  CROSS: SELECT  CIRCLE: BACK", gray, 2);
    draw_text(fb, 80, 990, "L1/R1: TAB  OPTIONS: SETTINGS  R3: RESCAN LIB", gray, 2);
  }

  plt_present(&g_plt);
}

static void run_upload_server(void)
{
  if (!upload_mode) {
    if (g_plt.ftp_srv_fd < 0) {
      str_copy(ftp_status, "HTTP ----", 64);
      str_copy(ftp_status2, "NO SOCKET", 64);
      return;
    }
    upload_mode = 1;
    saturn_http_begin(&g_plt);
    str_copy(ftp_status, "HTTP :1337", 64);
    str_copy(ftp_status2, "TV PROGRESS", 64);
  } else {
    upload_mode = 0;
    saturn_http_end(&g_plt);
    str_copy(ftp_status, "HTTP :1337", 64);
    str_copy(ftp_status2, "BROWSER ONLY", 64);
  }
  prev_buttons = 0xFFFFFFFFu;
}


/* Copy one file path -> path using kread/kwrite */
static int copy_file_raw(const char *src, const char *dst)
{
  s32 in, out;
  u8 buf[4096];
  s32 n;
  if (!g_plt.kopen || !g_plt.kread || !g_plt.kwrite || !g_plt.kclose) return -1;
  in = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)src, 0, 0, 0,0,0);
  if (in < 0) return -1;
  out = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)dst,
                (u64)(0x0001|0x0200|0x0400), (u64)0644, 0,0,0);
  if (out < 0) {
    NC(g_plt.gadget, g_plt.kclose, (u64)in, 0,0,0,0,0);
    return -1;
  }
  for (;;) {
    n = (s32)NC(g_plt.gadget, g_plt.kread, (u64)in, (u64)buf, (u64)4096, 0,0,0);
    if (n <= 0) break;
    NC(g_plt.gadget, g_plt.kwrite, (u64)out, (u64)buf, (u64)n, 0,0,0);
  }
  NC(g_plt.gadget, g_plt.kclose, (u64)in, 0,0,0,0,0);
  NC(g_plt.gadget, g_plt.kclose, (u64)out, 0,0,0,0,0);
  return 0;
}

static void path_join3(char *out, const char *a, const char *b, const char *c)
{
  int i = 0;
  while (*a && i < 180) out[i++] = *a++;
  if (i > 0 && out[i-1] != '/') out[i++] = '/';
  while (*b && i < 180) out[i++] = *b++;
  if (c && *c) {
    if (i > 0 && out[i-1] != '/') out[i++] = '/';
    while (*c && i < 180) out[i++] = *c++;
  }
  out[i] = 0;
}

/* Copy named entries from src_dir into dst_dir (flat). Returns count. */
static int copy_dir_flat(const char *src_dir, const char *dst_dir, int (*want)(const char *))
{
  char tmp[MAX_FILES][MAX_NAME];
  int n = 0, copied = 0;
  char sp[192], dp[192];
  if (scan_one_dir(src_dir, tmp, &n, want ? want : is_game_name, MAX_FILES, 0, 0, 0) <= 0)
    return 0;
  if (g_plt.kmkdir)
    NC(g_plt.gadget, g_plt.kmkdir, (u64)dst_dir, (u64)0777, 0,0,0,0);
  for (int i = 0; i < n; i++) {
    path_join3(sp, src_dir, tmp[i], 0);
    path_join3(dp, dst_dir, tmp[i], 0);
    if (copy_file_raw(sp, dp) == 0) copied++;
  }
  return copied;
}

static int is_any_file(const char *n)
{
  /* accept common extensions */
  return is_game_name(n) || is_bios_name(n) || is_save_name(n);
}

/* Persist content_tmp -> savedata0/gbc/{games,bios,saves} */

static void wait_brief(int frames)
{
  for (int i = 0; i < frames; i++) {
    draw_menu();
    if (g_plt.usleep)
      NC(g_plt.gadget, g_plt.usleep, 16000, 0,0,0,0,0);
  }
}

/* Persist content_tmp -> savedata0/gbc/{games,bios,saves} */
static int persist_library_to_savedata(void)
{
  int total = 0;
  int rw = 0;
  str_copy(ftp_status, "SAVING...", 64);
  str_copy(ftp_status2, "PLEASE WAIT", 64);
  draw_menu();

  /* Ensure we know about /savedata0 */
  plt_savedata_check(&g_plt, 0);

  if (plt_savedata_begin_write(&g_plt) == 0) {
    rw = 1;
  } else {
    /* Fallback: try writing if path already exists (may be RO and fail) */
    str_copy(ftp_status2, "TRY DIRECT WRITE", 64);
    draw_menu();
  }

  if (g_plt.kmkdir) {
    NC(g_plt.gadget, g_plt.kmkdir, (u64)"/savedata0/saturn", (u64)0777, 0,0,0,0);
    NC(g_plt.gadget, g_plt.kmkdir, (u64)"/savedata0/gbc/games", (u64)0777, 0,0,0,0);
    NC(g_plt.gadget, g_plt.kmkdir, (u64)"/savedata0/gbc/bios", (u64)0777, 0,0,0,0);
    NC(g_plt.gadget, g_plt.kmkdir, (u64)"/savedata0/gbc/saves", (u64)0777, 0,0,0,0);
  }

  /* probe write */
  {
    s32 fd = -1;
    if (g_plt.kopen)
      fd = (s32)NC(g_plt.gadget, g_plt.kopen,
                   (u64)"/savedata0/gbc/probe.txt",
                   (u64)(0x0001|0x0200|0x0400), (u64)0644, 0,0,0);
    if (fd < 0) {
      str_copy(ftp_status, "SAVE FAIL", 64);
      str_copy(ftp_status2, rw ? "WRITE DENIED" : "NO SAVEDATA RW", 64);
      if (rw) plt_savedata_end_write(&g_plt);
      wait_brief(120); /* ~2s so user can read */
      return -1;
    }
    NC(g_plt.gadget, g_plt.kwrite, (u64)fd, (u64)"ok\n", 3, 0,0,0);
    NC(g_plt.gadget, g_plt.kclose, (u64)fd, 0,0,0,0,0);
  }

  total += copy_dir_flat("/av_contents/content_tmp", "/savedata0/gbc/games", is_game_name);
  total += copy_dir_flat("/av_contents/content_tmp/bios", "/savedata0/gbc/bios", is_bios_name);
  total += copy_dir_flat("/av_contents/content_tmp/saves", "/savedata0/gbc/saves", is_save_name);
  total += copy_dir_flat("/av_contents/content_tmp", "/savedata0/gbc/bios", is_bios_name);

  persist_active_bios();

  if (rw) plt_savedata_end_write(&g_plt);

  {
    char msg[32];
    int i = 0, v = total;
    const char *p = "FILES ";
    while (*p) msg[i++] = *p++;
    if (v >= 100) msg[i++] = '0'+(v/100)%10;
    if (v >= 10) msg[i++] = '0'+(v/10)%10;
    msg[i++] = '0'+v%10;
    msg[i] = 0;
    if (total > 0) {
      str_copy(ftp_status, "SAVEDATA OK", 64);
      str_copy(ftp_status2, msg, 64);
    } else {
      str_copy(ftp_status, "SAVE 0 FILES", 64);
      str_copy(ftp_status2, "NOTHING TO COPY", 64);
    }
  }
  wait_brief(150); /* ~2.5s visible status */
  return total;
}


/* LUAp0rt-inspired launch splash: title, bar, soft music, brand */
static void launch_splash(struct platform *plt, const char *game_name)
{
  u32 *fb;
  int f, x, y;
  int x0, x1, by;
  /* bar geometry ~26% width, near bottom */
  int bw = (SCR_W * 26) / 100;
  x0 = (SCR_W - bw) / 2;
  x1 = x0 + bw;
  by = (SCR_H * 915) / 1000;

  for (f = 0; f < 90; f++) { /* ~1.5s at 60fps */
    fb = (u32 *)plt->fbs[plt->active];
    if (!fb) break;
    /* navy splash */
    for (y = 0; y < SCR_H; y++)
      for (x = 0; x < SCR_W; x++)
        fb[y * SCR_W + x] = 0xFF0A1628u;

    /* game title */
    {
      const char *gn = game_name ? game_name : "GAME";
      int n = 0; while (gn[n]) n++;
      int scale = n > 36 ? 2 : (n > 24 ? 3 : 4);
      int tw = n * 8 * scale;
      int tx = (SCR_W - tw) / 2;
      if (tx < 40) tx = 40;
      draw_text(fb, tx, SCR_H / 2 - 80, gn, 0xFFE8F0FFu, scale);
    }
    /* Loading... */
    draw_text(fb, SCR_W / 2 - 120, SCR_H / 2 + 20,
              lang == LANG_RU ? "ZAGRUZKA..." : "LOADING...", 0xFF3FA8FFu, 3);

    /* track */
    for (x = x0; x < x1; x++)
      for (y = by - 2; y <= by + 2; y++)
        if ((unsigned)y < SCR_H) fb[y * SCR_W + x] = 0xFF2B3D78u;
    /* accent sweep (indeterminate) */
    {
      int phase = (f * bw) / 90;
      int ax0 = x0 + phase - bw / 5;
      int ax1 = x0 + phase;
      if (ax0 < x0) ax0 = x0;
      if (ax1 > x1) ax1 = x1;
      for (x = ax0; x < ax1; x++)
        for (y = by - 2; y <= by + 2; y++)
          if ((unsigned)y < SCR_H) fb[y * SCR_W + x] = 0xFF3FA8FFu;
    }
    /* brand bottom — LUAp0rt style line */
    draw_text(fb, SCR_W / 2 - 200, SCR_H - 70, "GBC PS5  ·  KIMI", 0xFF8899AAu, 2);
    draw_text(fb, SCR_W / 2 - 160, SCR_H - 40, "v0.1.0 ALPHA", 0xFF667788u, 1);

    plt_present(plt);

    /* soft menu tone (square wave) if audio open */
    if (plt->aud_out && plt->audio_handle >= 0 && plt->audio_grain > 0) {
      static s16 buf[1024 * 2];
      u32 g = plt->audio_grain;
      if (g > 1024) g = 1024;
      /* simple arpeggio notes */
      static const int notes[] = { 262, 330, 392, 523, 392, 330 };
      int freq = notes[(f / 12) % 6];
      int i;
      for (i = 0; i < (int)g; i++) {
        int phase = (i * freq) / 48; /* rough */
        s16 s = (phase & 1) ? 800 : -800;
        buf[i * 2] = s;
        buf[i * 2 + 1] = s;
      }
      NC(plt->gadget, plt->aud_out, (u64)(u32)plt->audio_handle, (u64)buf, (u64)g, 0, 0, 0);
    }
    saturn_http_poll(plt);
  }
}

static void handle_select(void)
{
  if (page == PAGE_MAIN) {
    /* menu: 0 LIBRARY, 1 SAVES, 2 SETTINGS, 3 ABOUT, 4 EXIT */
    if (selected == 0) { page = PAGE_GAMES; selected = 0; }
    else if (selected == 1) { page = PAGE_SAVES; selected = 0; }
    else if (selected == 2) { page = PAGE_SETTINGS; selected = 0; }
    else if (selected == 3) { page = PAGE_ABOUT; selected = 0; }
    else if (selected == 4) {
      persist_library_to_savedata();
      running = 0;
    }
  } else if (page == PAGE_SETTINGS) {
    if (selected == 0) {
      g_gbc_cfg.aspect = (g_gbc_cfg.aspect + 1) % 4;
      gbc_config_save(&g_plt, &g_gbc_cfg);
    } else if (selected == 1) {
      g_gbc_cfg.res = (g_gbc_cfg.res + 1) % 4;
      gbc_config_save(&g_plt, &g_gbc_cfg);
    } else if (selected == 2) {
      lang = (lang == LANG_EN) ? LANG_RU : LANG_EN;
    } else if (selected == 3) {
      g_show_fps = g_show_fps ? 0 : 1;
    } else if (selected == 4) {
      if (g_gbc_cfg.btn_a == DS_CROSS) g_gbc_cfg.btn_a = DS_CIRCLE;
      else if (g_gbc_cfg.btn_a == DS_CIRCLE) g_gbc_cfg.btn_a = DS_SQUARE;
      else if (g_gbc_cfg.btn_a == DS_SQUARE) g_gbc_cfg.btn_a = DS_TRIANGLE;
      else g_gbc_cfg.btn_a = DS_CROSS;
      gbc_config_save(&g_plt, &g_gbc_cfg);
    } else if (selected == 5) {
      saturn_usb_try_mount(&g_plt);
      scan_all();
    } else if (selected == 6) {
      run_upload_server();
    } else if (selected == 7) {
      page = PAGE_MAIN; selected = 0;
    }
  } else if (page == PAGE_ABOUT) {
    /* last row = BACK */
    if (selected >= 5) { page = PAGE_MAIN; selected = 0; }
  } else if (page == PAGE_GAMES) {
    if (games_count > 0) {
      detail_index = selected;
      page = PAGE_DETAIL;
      selected = 0;
    }
  } else if (page == PAGE_BIOS) {
    if (bios_count > 0 && selected >= 0 && selected < bios_count) {
      active_bios = selected;
      str_copy(active_bios_name, bios_list[selected], MAX_NAME);
      persist_active_bios();
      str_copy(ftp_status2, "CORE SELECTED", 64);
    }
  } else if (page == PAGE_SAVES) {
    /* list only; saves path: content_tmp/saves + savedata0/saturn */
  } else if (page == PAGE_DETAIL) {
    if (selected == 0) {
      char path[192];
      static const char *bases[] = {
        "/av_contents/content_tmp/games/",
        "/av_contents/content_tmp/",
        "/av_contents/content_tmp/GBC/games/",
        "/savedata0/gbc/games/",
        0
      };
      const char *gn = games_list[detail_index];
      int found = 0;
      int bi;
      path[0] = 0;
      for (bi = 0; bases[bi]; bi++) {
        int i = 0, j = 0;
        while (bases[bi][i]) { path[i] = bases[bi][i]; i++; }
        j = 0;
        while (gn[j] && i < 190) path[i++] = gn[j++];
        path[i] = 0;
        {
          s32 tfd = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)path, 0, 0, 0, 0, 0);
          if (tfd >= 0) {
            NC(g_plt.gadget, g_plt.kclose, (u64)tfd, 0, 0, 0, 0, 0);
            found = 1;
            break;
          }
        }
      }
      if (!found) {
        /* last resort: content_tmp/games/ + name even if open failed earlier */
        int i = 0, j = 0;
        const char *b = "/av_contents/content_tmp/games/";
        while (b[i]) { path[i] = b[i]; i++; }
        while (gn[j] && i < 190) path[i++] = gn[j++];
        path[i] = 0;
        str_copy(ftp_status2, "ROM PATH?", 64);
      }
      struct saturn_core_paths cp;
      static char core_p[192];
      static char bios_p[192];
      cp.game_path = path;
      cp.bios_path = 0;
      cp.core_path = 0;
      core_p[0] = 0;
      bios_p[0] = 0;
      /* Prefer CORE Manager selection (HTTP -> content_tmp/core) */
      if (active_bios_name[0]) {
        const char *roots[] = {
          "/av_contents/content_tmp/core/",
          "/av_contents/content_tmp/bios/",
          "/av_contents/content_tmp/",
          0
        };
        int r;
        for (r = 0; roots[r]; r++) {
          int bi = 0, bj = 0;
          while (roots[r][bi]) { core_p[bi] = roots[r][bi]; bi++; }
          bj = 0;
          while (active_bios_name[bj] && bi < 190) core_p[bi++] = active_bios_name[bj++];
          core_p[bi] = 0;
          {
            s32 tfd = (s32)NC(g_plt.gadget, g_plt.kopen, (u64)core_p, 0, 0, 0, 0, 0);
            if (tfd >= 0) {
              NC(g_plt.gadget, g_plt.kclose, (u64)tfd, 0, 0, 0, 0, 0);
              cp.core_path = core_p;
              break;
            }
          }
        }
        /* also pass as bios_path for soft path that still reads bios slot */
        {
          int bi = 0, bj = 0;
          const char *bb = "/av_contents/content_tmp/core/";
          while (bb[bi]) { bios_p[bi] = bb[bi]; bi++; }
          while (active_bios_name[bj] && bi < 190) bios_p[bi++] = active_bios_name[bj++];
          bios_p[bi] = 0;
          if (!cp.core_path) cp.core_path = bios_p;
          cp.bios_path = bios_p;
        }
      }
      if (!cp.core_path)
        cp.core_path = "/av_contents/content_tmp/core/core.bin";
      plt_log(&g_plt, "LAUNCH game=");
      plt_log(&g_plt, path);
      plt_log(&g_plt, " core=");
      plt_log(&g_plt, cp.core_path ? cp.core_path : "(none)");
      plt_log(&g_plt, "\n");
      str_copy(ftp_status2, "GBC SOFT", 64);
      launch_splash(&g_plt, games_list[detail_index]);
      {
        int is_gbc = 0;
        const char *gn = games_list[detail_index];
        int nl = 0; while (gn[nl]) nl++;
        if (nl >= 4) {
          char a = gn[nl-3], b = gn[nl-2], c = gn[nl-1];
          if (a>='A'&&a<='Z') a+=32; if (b>='A'&&b<='Z') b+=32; if (c>='A'&&c<='Z') c+=32;
          if (a=='g'&&b=='b'&&c=='c') is_gbc = 1;
          if (a=='.'&&b=='g'&&c=='b') is_gbc = 1;
          if (nl>=3 && gn[nl-3]=='.'&& (gn[nl-2]=='g'||gn[nl-2]=='G') && (gn[nl-1]=='b'||gn[nl-1]=='B')) is_gbc = 1;
        }
        if (is_gbc || 1) {
          /* GBC menu build: always prefer gbc soft path for library launch */
          gbc_soft_run(&g_plt, path);
        } else {
          saturn_core_run(&g_plt, &cp);
        }
      }
    } else {
      page = PAGE_GAMES;
      selected = detail_index;
    }
  }
}


static void process_input(void)
{
  {
    int n = list_count_for_page();
    if (n < 1) n = 1;
    if (selected < 0) selected = 0;
    if (selected >= n) selected = n - 1;
  }
  u32 buttons = plt_pad_read(&g_plt);
  if (buttons == PLT_PAD_NONE) buttons = 0;

  int stick_up   = (g_plt.stick_ly < -STICK_THRESH);
  int stick_down = (g_plt.stick_ly >  STICK_THRESH);

  u32 pressed = buttons & ~prev_buttons;
  int up_edge   = (stick_up   && !prev_stick_up)   || (pressed & DS_UP);
  int down_edge = (stick_down && !prev_stick_down) || (pressed & DS_DOWN);

  int n = list_count_for_page();
  if (up_edge) {
    selected--;
    if (selected < 0) selected = n - 1;
  }
  if (down_edge) {
    selected++;
    if (selected >= n) selected = 0;
  }

  if (pressed & DS_CROSS) { handle_select(); menu_dirty = 1; }
  if (pressed & DS_CIRCLE) { menu_dirty = 1;
    if (page == PAGE_DETAIL) { page = PAGE_GAMES; selected = detail_index; }
    else if (page != PAGE_MAIN) { page = PAGE_MAIN; selected = 0; }
  }
  if (pressed & DS_OPTIONS) { page = PAGE_SETTINGS; selected = 0; menu_dirty = 1; }
  if (pressed & DS_L1) {
    /* cycle main tabs only */
    if (page == PAGE_MAIN) page = PAGE_ABOUT;
    else if (page == PAGE_SETTINGS) page = PAGE_MAIN;
    else if (page == PAGE_ABOUT) page = PAGE_SETTINGS;
    else page = PAGE_MAIN;
    selected = 0;
  }
  if (pressed & DS_R1) {
    if (page == PAGE_MAIN) page = PAGE_SETTINGS;
    else if (page == PAGE_SETTINGS) page = PAGE_ABOUT;
    else if (page == PAGE_ABOUT) page = PAGE_MAIN;
    else page = PAGE_MAIN;
    selected = 0;
  }
  if (pressed & DS_L3) { page = PAGE_MAIN; selected = 0; }
  if (pressed & DS_R3) {
    saturn_usb_try_mount(&g_plt);
    scan_all();
  }
  if (pressed & DS_TRIANGLE) {
    run_upload_server();
  }
  if (pressed || up_edge || down_edge) menu_dirty = 1;
  prev_buttons = buttons;
  prev_stick_up = stick_up;
  prev_stick_down = stick_down;
}

__attribute__((section(".text._start")))
void _start(void *eboot, void *dlsym, struct ext_args *ext)
{
  u8 *p = (u8 *)&g_plt;
  for (u32 i = 0; i < sizeof(g_plt); i++) p[i] = 0;

  if (plt_init(&g_plt, eboot, dlsym, ext) != 0) {
    return;
  }

  libc_init(g_plt.gadget, g_plt.dlsym_fn, g_plt.mmap,
            g_plt.kopen, g_plt.kread, g_plt.kwrite, g_plt.kclose,
            g_plt.klseek, g_plt.kunlink, g_plt.usleep,
            g_plt.kmkdir,
            g_plt.sendto, g_plt.log_fd, g_plt.log_sa);

  plt_log(&g_plt, "GbcMenu v0.1.0 starting\n");

  /* Library empty until upload + R3 rescan content_tmp */
  games_count = 0;
  bios_count = 0;
  saves_count = 0;
  active_bios = -1;
  active_bios_name[0] = 0;
  str_copy(scan_status, "G:00 B:00 S:00", 80);
  str_copy(scan_diag, "TRIANGLE OR SETTINGS: UPLOAD", 96);
  scan_done = 1;
  /* still load embedded BIOS immediately */
  for (int i = 0; i < bios_embed_count && bios_count < MAX_FILES; i++) {
    const char *nm = bios_embed_list[i].name;
    if (!nm) continue;
    str_copy(bios_list[bios_count], nm, MAX_NAME);
    bios_count++;
  }
  scan_all(); /* boot: content_tmp + savedata0 */
  load_active_bios_pref();
  gbc_config_load(&g_plt, &g_gbc_cfg);
  if (bios_count > 0) {
    char *s = scan_status;
    const char *p = "G:00 B:";
    while (*p) *s++ = *p++;
    *s++ = '0' + (bios_count / 10) % 10;
    *s++ = '0' + bios_count % 10;
    p = " S:00";
    while (*p) *s++ = *p++;
    *s = 0;
    str_copy(scan_diag, "BIOS EMBED OK - R3 FOR USB", 96);
  }
  plt_log(&g_plt, "menu ready - R3 USB scan\n");

  
  /* FTP status on the RIGHT; left stays USB/scan */
  if (g_plt.ftp_srv_fd >= 0) {
    str_copy(ftp_status, "HTTP :1337", 64);
    str_copy(ftp_status2, "BROWSER ONLY", 64);
  } else {
    str_copy(ftp_status, "HTTP ----", 64);
    str_copy(ftp_status2, "SOCKETS FAIL", 64);
  }
  plt_log(&g_plt, ftp_status);
  plt_log(&g_plt, "\n");
  str_copy(scan_diag, "TRIANGLE OR SETTINGS: UPLOAD", 96);

while (running) {
    process_input();
    menu_tick++;
    if (upload_mode) {
      if (saturn_http_poll(&g_plt)) {
        str_copy(ftp_status, "UPLOAD OK", 64);
        {
          const char *ln = saturn_http_last_name();
          const char *pr = saturn_http_progress();
          if (pr && pr[0]=='D')
            str_copy(ftp_status2, pr, 64);
          else if (ln && ln[0])
            str_copy(ftp_status2, ln, 64);
          else
            str_copy(ftp_status2, "FILE SAVED", 64);
        }
        /* rescan once after complete upload only */
        scan_all();
        prev_buttons = 0xFFFFFFFFu;
        menu_dirty = 1;
      } else {
        const char *pr = saturn_http_progress();
        static char last_pr[64];
        str_copy(ftp_status, "HTTP :1337", 64);
        if (pr && pr[0] == 'E')
          str_copy(ftp_status2, pr, 64);
        else if (pr && pr[0] == 'D')
          str_copy(ftp_status2, pr, 64);
        else if (pr && pr[0] && !(pr[0]=='0' && pr[1]=='K' && pr[2]==0))
          str_copy(ftp_status2, pr, 64);
        else
          str_copy(ftp_status2, "TV PROGRESS", 64);
        /* redraw only if progress string changed */
        {
          int i, diff = 0;
          for (i = 0; i < 63; i++) {
            if (ftp_status2[i] != last_pr[i]) { diff = 1; break; }
            if (!ftp_status2[i]) break;
          }
          if (diff) {
            for (i = 0; i < 64; i++) last_pr[i] = ftp_status2[i];
            menu_dirty = 1;
          }
        }
      }
    } else if ((menu_tick & 63) == 0) {
      saturn_http_poll(&g_plt);
    }
    /* always full redraw — prevents selection afterimage / ghost text */
    draw_menu();
    menu_dirty = 0;
  }

  plt_log(&g_plt, "GbcMenu exit\n");
  plt_shutdown(&g_plt);
}
