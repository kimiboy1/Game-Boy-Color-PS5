#ifndef SATURN_HTTP_H
#define SATURN_HTTP_H
#include "platform.h"

void saturn_http_begin(struct platform *plt);
void saturn_http_end(struct platform *plt);
int saturn_http_poll(struct platform *plt);
int saturn_http_files(void);
const char *saturn_http_last_name(void);
int saturn_http_active(void);

/* Progress while receiving (updated live) */
int saturn_http_bytes_done(void);
int saturn_http_bytes_total(void);
const char *saturn_http_progress(void); /* e.g. "512K/1024K 50%" */

#endif
