#ifndef GBC_CONFIG_H
#define GBC_CONFIG_H
#include "platform.h"

/* Screen aspect */
#define GBC_ASPECT_NATIVE 0  /* 160:144 */
#define GBC_ASPECT_7_12   1
#define GBC_ASPECT_16_9   2
#define GBC_ASPECT_AUTO   3

/* Target height (scale box) */
#define GBC_RES_720  0
#define GBC_RES_1080 1
#define GBC_RES_1440 2
#define GBC_RES_AUTO  3

/* Default DualSense → GB */
#ifndef DS_CROSS
#define DS_CROSS     0x00004000u
#define DS_CIRCLE    0x00002000u
#define DS_SQUARE    0x00008000u
#define DS_TRIANGLE  0x00001000u
#define DS_L1        0x00000400u
#define DS_R1        0x00000800u
#define DS_UP        0x00000010u
#define DS_DOWN      0x00000040u
#define DS_LEFT      0x00000080u
#define DS_RIGHT     0x00000020u
#define DS_OPTIONS   0x00000008u
#endif

struct gbc_config {
  int aspect;   /* GBC_ASPECT_* */
  int res;      /* GBC_RES_* */
  u32 btn_a;
  u32 btn_b;
  u32 btn_start;
  u32 btn_select;
  u32 btn_up;
  u32 btn_down;
  u32 btn_left;
  u32 btn_right;
};

void gbc_config_defaults(struct gbc_config *c);
void gbc_config_load(struct platform *plt, struct gbc_config *c);
void gbc_config_save(struct platform *plt, const struct gbc_config *c);

/* Global used by menu + core */
extern struct gbc_config g_gbc_cfg;

#endif
