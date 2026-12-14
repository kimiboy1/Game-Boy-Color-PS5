#include "gbc_config.h"
#include "libc_stubs.h"

struct gbc_config g_gbc_cfg;

void gbc_config_defaults(struct gbc_config *c)
{
  c->aspect = GBC_ASPECT_AUTO;
  c->res = GBC_RES_AUTO;
  c->btn_a = DS_CROSS;
  c->btn_b = DS_CIRCLE;
  c->btn_start = DS_OPTIONS; /* will avoid conflict in-game: use R1 for start often */
  c->btn_start = DS_R1;
  c->btn_select = DS_L1;
  c->btn_up = DS_UP;
  c->btn_down = DS_DOWN;
  c->btn_left = DS_LEFT;
  c->btn_right = DS_RIGHT;
}

static int parse_u32(const char *s, u32 *out)
{
  u32 v = 0;
  int i = 0;
  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) i = 2;
  for (; s[i]; i++) {
    char ch = s[i];
    int d = -1;
    if (ch >= '0' && ch <= '9') d = ch - '0';
    else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
    else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
    else break;
    v = (v << 4) | (u32)d;
  }
  *out = v;
  return i > 0;
}

void gbc_config_load(struct platform *plt, struct gbc_config *c)
{
  gbc_config_defaults(c);
  if (!plt || !plt->kopen || !plt->kread) return;
  {
    s32 fd = (s32)NC(plt->gadget, plt->kopen,
                     (u64)"/savedata0/gbc/settings.txt", 0, 0, 0, 0, 0);
    char buf[256];
    s32 n;
    int i = 0;
    if (fd < 0) return;
    n = (s32)NC(plt->gadget, plt->kread, (u64)fd, (u64)buf, 255, 0, 0, 0);
    NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
    if (n <= 0) return;
    buf[n < 255 ? n : 255] = 0;
    /* format: A R BA BB BS BL BU BD BL BR as decimals space-sep */
    {
      int vals[10];
      int vi = 0, pos = 0;
      while (buf[pos] && vi < 10) {
        int sign = 1; int num = 0; int any = 0;
        while (buf[pos] == ' ' || buf[pos] == '\n' || buf[pos] == '\t') pos++;
        if (buf[pos] == '-') { sign = -1; pos++; }
        while (buf[pos] >= '0' && buf[pos] <= '9') {
          num = num * 10 + (buf[pos] - '0'); any = 1; pos++;
        }
        if (!any) break;
        vals[vi++] = sign * num;
      }
      if (vi >= 2) {
        c->aspect = vals[0] % 4;
        c->res = vals[1] % 4;
      }
      if (vi >= 10) {
        c->btn_a = (u32)vals[2];
        c->btn_b = (u32)vals[3];
        c->btn_start = (u32)vals[4];
        c->btn_select = (u32)vals[5];
        c->btn_up = (u32)vals[6];
        c->btn_down = (u32)vals[7];
        c->btn_left = (u32)vals[8];
        c->btn_right = (u32)vals[9];
      }
    }
  }
  (void)parse_u32;
}

void gbc_config_save(struct platform *plt, const struct gbc_config *c)
{
  char line[160];
  int n = 0;
  int v;
  if (!plt || !plt->kopen) return;
  if (plt->kmkdir)
    NC(plt->gadget, plt->kmkdir, (u64)"/savedata0/gbc", (u64)0777, 0, 0, 0, 0);
  /* simple itoa */
  {
    int nums[10];
    int i, j, k;
    nums[0] = c->aspect; nums[1] = c->res;
    nums[2] = (int)c->btn_a; nums[3] = (int)c->btn_b;
    nums[4] = (int)c->btn_start; nums[5] = (int)c->btn_select;
    nums[6] = (int)c->btn_up; nums[7] = (int)c->btn_down;
    nums[8] = (int)c->btn_left; nums[9] = (int)c->btn_right;
    for (i = 0; i < 10; i++) {
      char tmp[16];
      int x = nums[i];
      int neg = 0; int ti = 0;
      if (x < 0) { neg = 1; x = -x; }
      if (x == 0) tmp[ti++] = '0';
      while (x > 0 && ti < 14) { tmp[ti++] = (char)('0' + (x % 10)); x /= 10; }
      if (neg) tmp[ti++] = '-';
      for (j = ti - 1; j >= 0 && n < 150; j--) line[n++] = tmp[j];
      if (i < 9 && n < 150) line[n++] = ' ';
    }
    line[n] = 0;
  }
  {
    s32 fd = (s32)NC(plt->gadget, plt->kopen,
                     (u64)"/savedata0/gbc/settings.txt",
                     (u64)(0x0002 | 0x0200 | 0x0400), (u64)0666, 0, 0, 0);
    /* O_RDWR|O_CREAT|O_TRUNC approximate — try common flags */
    if (fd < 0)
      fd = (s32)NC(plt->gadget, plt->kopen,
                   (u64)"/savedata0/gbc/settings.txt",
                   (u64)0x602, (u64)0666, 0, 0, 0);
    if (fd >= 0) {
      NC(plt->gadget, plt->kwrite, (u64)fd, (u64)line, (u64)n, 0, 0, 0);
      NC(plt->gadget, plt->kclose, (u64)fd, 0, 0, 0, 0, 0);
    }
  }
  (void)v;
}
