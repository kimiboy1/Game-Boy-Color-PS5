/* Minimal HTTP upload server for phone/PC browser (Path: content_tmp). */
#include "saturn_http.h"
#include "libc_stubs.h"
#include "core.h"

#define POLLIN_ 0x0001
#define DS_CIRCLE 0x00002000u
#define O_WRONLY 0x0001
#define O_CREAT  0x0200
#define O_TRUNC  0x0400

#define SOCKADDR_LEN 16
#define RBUF 8192

static u8 rbuf[RBUF];
static int files_done;
static char last_name[64];
static int should_exit;
static unsigned long long http_bytes_done;
static unsigned long long http_bytes_total;
static char http_prog[64];
static int http_ticks;      /* ~16ms units during transfer */
static int http_state;      /* 0 idle 1 rx 2 done 3 err */
static char http_err[32];


static s32 sock_close(struct platform *plt, s32 fd)
{
  if (fd < 0 || !plt->close_fn) return -1;
  return (s32)NC(plt->gadget, plt->close_fn, (u64)fd, 0,0,0,0,0);
}

static int sock_readable(struct platform *plt, s32 fd)
{
  u8 p[8];
  if (!plt->poll || fd < 0) return 0;
  *(s32 *)(p + 0) = fd;
  *(u16 *)(p + 4) = POLLIN_;
  *(u16 *)(p + 6) = 0;
  return (s32)NC(plt->gadget, plt->poll, (u64)p, 1, 0,0,0,0) > 0;
}

static s32 sock_accept(struct platform *plt, s32 fd)
{
  u8 sa[SOCKADDR_LEN];
  u32 len = SOCKADDR_LEN;
  if (!plt->accept || fd < 0) return -1;
  return (s32)NC(plt->gadget, plt->accept, (u64)fd, (u64)sa, (u64)&len, 0,0,0);
}

static s32 sock_send(struct platform *plt, s32 fd, const void *buf, int n)
{
  if (fd < 0 || n <= 0) return 0;
  if (plt->send_fn)
    return (s32)NC(plt->gadget, plt->send_fn, (u64)fd, (u64)buf, (u64)n, 0,0,0);
  if (plt->sendto)
    return (s32)NC(plt->gadget, plt->sendto, (u64)fd, (u64)buf, (u64)n, 0,0,0);
  return -1;
}

static s32 sock_recv(struct platform *plt, s32 fd, void *buf, int n)
{
  if (fd < 0) return -1;
  if (plt->recv_fn)
    return (s32)NC(plt->gadget, plt->recv_fn, (u64)fd, (u64)buf, (u64)n, 0,0,0);
  if (plt->recvfrom)
    return (s32)NC(plt->gadget, plt->recvfrom, (u64)fd, (u64)buf, (u64)n, 0,0,0);
  return -1;
}

static void send_all(struct platform *plt, s32 fd, const char *s)
{
  int n = 0;
  while (s[n]) n++;
  sock_send(plt, fd, s, n);
}

static void remember(const char *name)
{
  int i = 0;
  while (name[i] && i < 63) { last_name[i] = name[i]; i++; }
  last_name[i] = 0;
  files_done++;
}

static s32 open_write(struct platform *plt, const char *path)
{
  if (!plt->kopen) return -1;
  return (s32)NC(plt->gadget, plt->kopen, (u64)path,
                 (u64)(O_WRONLY | O_CREAT | O_TRUNC), (u64)0644, 0,0,0);
}

/* Simple HTML page — works on phone browsers */

static void send_err(struct platform *plt, s32 fd, const char *why);
#define HTTP_MAX_LIST 24
#define HTTP_NAME_MAX 64
static int http_list_dir(struct platform *plt, const char *path, char names[][HTTP_NAME_MAX], int max) {
  u8 buf[2048]; s32 fd, n; int found=0, off;
  if (!plt->kopen||!plt->getdents||!plt->kclose) return 0;
  fd=(s32)NC(plt->gadget,plt->kopen,(u64)path,(u64)0x00020000,0,0,0,0);
  if (fd<0) fd=(s32)NC(plt->gadget,plt->kopen,(u64)path,0,0,0,0,0);
  if (fd<0) return 0;
  for(;;){ n=(s32)NC(plt->gadget,plt->getdents,(u64)fd,(u64)buf,(u64)sizeof(buf),0,0,0); if(n<=0)break;
    off=0; while(off+8<n&&found<max){ u16 reclen=*(u16*)(buf+off+4); if(reclen<8||off+reclen>n)break;
      { const char *name=(const char*)(buf+off+8);
        if(name[0]&&name[0]!='.'){ int k=0,dot=0; while(name[k]&&k<HTTP_NAME_MAX-1){ if(name[k]=='.')dot=1; names[found][k]=name[k];k++;}
          names[found][k]=0; if(k>0&&dot)found++; } }
      off+=reclen; } }
  NC(plt->gadget,plt->kclose,(u64)fd,0,0,0,0,0); return found;
}
static void url_dec(char *dst, const char *s, int max) {
  int i=0,j=0; while(s[i]&&j<max-1){ if(s[i]=='%'&&s[i+1]&&s[i+2]){
    int h=s[i+1],l=s[i+2];
    int vh=(h>='0'&&h<='9')?h-'0':(h>='A'&&h<='F')?h-'A'+10:(h>='a'&&h<='f')?h-'a'+10:0;
    int vl=(l>='0'&&l<='9')?l-'0':(l>='A'&&l<='F')?l-'A'+10:(l>='a'&&l<='f')?l-'a'+10:0;
    dst[j++]=(char)((vh<<4)|vl); i+=3; } else dst[j++]=s[i++]; } dst[j]=0;
}
static void url_enc(char *dst, const char *s, int max) {
  static const char *hex="0123456789ABCDEF"; int i=0,j=0;
  while(s[i]&&j<max-4){ unsigned char c=(unsigned char)s[i++];
    if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-') dst[j++]=(char)c;
    else{dst[j++]='%';dst[j++]=hex[c>>4];dst[j++]=hex[c&15];}} dst[j]=0;
}
static void send_download(struct platform *plt, s32 fd, const char *folder, const char *fname) {
  char path[192]; char hdr[280]; char *d; const char *p; s32 in; u8 filebuf[4096]; s32 nr; int i=0;
  p="/av_contents/content_tmp/"; while(*p) path[i++]=*p++;
  if(folder[0]=='g'){ p="games/"; while(*p) path[i++]=*p++; }
  else if(folder[0]=='b'){ p="bios/"; while(*p) path[i++]=*p++; }
  else if(folder[0]=='c'){ p="core/"; while(*p) path[i++]=*p++; }
  else if(folder[0]=='s'&&folder[1]=='a'){ p="saves/"; while(*p) path[i++]=*p++; }
  while(*fname&&i<180) path[i++]=*fname++; path[i]=0;
  if(!plt->kopen||!plt->kread){ send_err(plt,fd,"no fs"); return; }
  in=(s32)NC(plt->gadget,plt->kopen,(u64)path,0,0,0,0,0);
  if(in<0){ send_err(plt,fd,"file not found"); return; }
  d=hdr; p="HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=\"";
  while(*p)*d++=*p++; p=fname; while(*p)*d++=*p++; p="\"\r\nConnection: close\r\n\r\n"; while(*p)*d++=*p++; *d=0;
  send_all(plt,fd,hdr);
  for(;;){ nr=(s32)NC(plt->gadget,plt->kread,(u64)in,(u64)filebuf,(u64)sizeof(filebuf),0,0,0); if(nr<=0)break; sock_send(plt,fd,filebuf,nr); }
  NC(plt->gadget,plt->kclose,(u64)in,0,0,0,0,0);
}
static void send_list_section(struct platform *plt, s32 fd, const char *title, const char *dir, const char *tag) {
  char names[HTTP_MAX_LIST][HTTP_NAME_MAX]; int n,i; char line[256];
  n=http_list_dir(plt,dir,names,HTTP_MAX_LIST);
  send_all(plt,fd,"<div class=box><b>"); send_all(plt,fd,title); send_all(plt,fd,"</b>");
  if(n<=0){ send_all(plt,fd,"<p>(empty)</p></div>"); return; }
  send_all(plt,fd,"<ul>");
  for(i=0;i<n;i++){ char enc[HTTP_NAME_MAX*3]; char *d=line; const char *p,*tg=tag;
    url_enc(enc,names[i],sizeof(enc));
    p="<li><a href=\"/dl/"; while(*p)*d++=*p++; while(*tg)*d++=*tg++; *d++='/';
    p=enc; while(*p)*d++=*p++; p="\">"; while(*p)*d++=*p++; p=names[i]; while(*p)*d++=*p++;
    p="</a></li>"; while(*p)*d++=*p++; *d=0; send_all(plt,fd,line); }
  send_all(plt,fd,"</ul></div>");
}

static void send_index(struct platform *plt, s32 fd)
{
  static const char page[] =
    "HTTP/1.0 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Connection: close\r\n"
    "\r\n"
    "<!DOCTYPE html><html><head><meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>GBC PS5</title>"
    "<style>"
    "body{font-family:system-ui,sans-serif;background:#12081f;color:#f0e6ff;margin:16px}"
    "h1{color:#c77dff;font-size:1.35em;margin:0 0 8px}"
    "p{color:#cbb8e8;line-height:1.4}"
    ".box{background:#1e1035;padding:16px;border-radius:14px;margin:12px 0;"
    "border:1px solid #3d2a5c}"
    "label{display:block;color:#e0c3ff;margin-top:8px;font-size:0.95em}"
    "input,select,button{font-size:1.05em;margin:8px 0;padding:12px;width:100%;"
    "box-sizing:border-box;border-radius:10px;border:1px solid #5a3d7a;background:#2a1848;color:#fff}"
    "button{background:linear-gradient(180deg,#b565f3,#7b2cbf);color:#fff;border:0;"
    "font-weight:700;letter-spacing:0.02em}"
    "button:active{opacity:0.9}"
    "a{color:#d4a5ff}"
    "ul{padding-left:18px} li{margin:6px 0}"
    ".ok{color:#9ef01a}"
    "</style></head><body>"
    "<h1>GAME BOY COLOR PS5</h1>"
    "<p>Upload from phone/PC on the same Wi-Fi. Progress shows on TV.</p>"
    "<div class=box>"
    "<form method=POST action=/upload enctype=multipart/form-data>"
    "<label>Type</label>"
    "<select name=kind>"
    "<option value=games selected>Game (.gbc .gb .zip)</option>"
    "<option value=saves>Save (.sav)</option>"
    "</select>"
    "<label>File</label>"
    "<input type=file name=file required>"
    "<button type=submit>UPLOAD TO PS5</button>"
    "</form></div>"
    "<div class=box>"
    "<p><b>Address:</b> http://PS5_IP:1337</p>"
    "<p>Games → content_tmp/games<br>Saves → content_tmp/saves</p>"
    "</div>"
    "<p><a href=/>Refresh list</a></p>";
  send_all(plt, fd, page);
  send_list_section(plt, fd, "Games", "/av_contents/content_tmp/games", "games");
  send_list_section(plt, fd, "Saves", "/av_contents/content_tmp/saves", "saves");
  send_all(plt, fd, "</body></html>");
}


static void send_ok(struct platform *plt, s32 fd, const char *name)
{
  /* 303: next request is GET / — avoids Back re-POST freeze */
  static const char hdr[] =
    "HTTP/1.0 303 See Other\r\n"
    "Location: /\r\n"
    "Connection: close\r\n"
    "Content-Length: 0\r\n"
    "\r\n";
  (void)name;
  send_all(plt, fd, hdr);
}

static void send_err(struct platform *plt, s32 fd, const char *why)
{
  char msg[400];
  char *d = msg;
  const char *p = "HTTP/1.0 400 Bad Request\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
      "<html><body style=\"background:#0a1a3a;color:#f99;font-family:sans-serif;padding:20px\">"
      "<h2>Error</h2><p>";
  while (*p) *d++ = *p++;
  if (why) while (*why) *d++ = *why++;
  p = "</p><p><a href=/ style=color:#0ff>Back</a></p></body></html>";
  while (*p) *d++ = *p++;
  *d = 0;
  send_all(plt, fd, msg);
}

static int starts_with(const char *a, const char *b)
{
  while (*b) {
    if (*a++ != *b++) return 0;
  }
  return 1;
}

/* Find substring in buffer; returns offset or -1 */
static int find_sub(const u8 *hay, int hlen, const char *needle)
{
  int nlen = 0;
  while (needle[nlen]) nlen++;
  if (nlen == 0 || nlen > hlen) return -1;
  for (int i = 0; i <= hlen - nlen; i++) {
    int j = 0;
    for (; j < nlen; j++)
      if (hay[i + j] != (u8)needle[j]) break;
    if (j == nlen) return i;
  }
  return -1;
}

static void sanitize_name(char *name)
{
  for (int i = 0; name[i]; i++) {
    char c = name[i];
    if (c == '/' || c == '\\' || c == ':' || c < 32)
      name[i] = '_';
  }
}


static void http_fmt_prog(void)
{
  unsigned long long d = http_bytes_done;
  unsigned long long tot = http_bytes_total;
  int pct = 0;
  char *p = http_prog;

  if (http_state == 3) {
    p[0]='E'; p[1]='R'; p[2]='R'; p[3]=0;
    if (http_err[0]) {
      int i = 0;
      p[3] = ' ';
      p += 4;
      while (http_err[i] && i < 24) { *p++ = http_err[i++]; }
      *p = 0;
    }
    return;
  }
  if (http_state == 2) {
    unsigned long long k;
    *p++ = 'D'; *p++ = 'O'; *p++ = 'N'; *p++ = 'E'; *p++ = ' ';
    /* size in MB if large */
    if (d >= 1024ull * 1024ull) {
      k = d / (1024ull * 1024ull);
      if (k >= 1000) { *p++ = '0'+(int)((k/1000)%10); }
      if (k >= 100)  { *p++ = '0'+(int)((k/100)%10); }
      if (k >= 10)   { *p++ = '0'+(int)((k/10)%10); }
      *p++ = '0'+(int)(k%10);
      *p++ = 'M'; *p++ = 'B';
    } else {
      k = d / 1024ull;
      if (k < 1 && d > 0) k = 1;
      if (k >= 100) { *p++ = '0'+(int)((k/100)%10); }
      if (k >= 10)  { *p++ = '0'+(int)((k/10)%10); }
      *p++ = '0'+(int)(k%10);
      *p++ = 'K';
    }
    *p = 0;
    return;
  }
  if (tot > 0) {
    pct = (int)((d * 100ull) / tot);
    if (pct > 100) pct = 100;
  } else {
    pct = 0;
  }
  if (pct >= 100) { *p++ = '1'; *p++ = '0'; *p++ = '0'; }
  else {
    if (pct >= 10) *p++ = '0'+(pct/10)%10;
    *p++ = '0'+pct%10;
  }
  *p++ = '%'; *p++ = ' ';
  {
    unsigned long long mb = d / (1024ull * 1024ull);
    if (d >= 1024ull * 1024ull) {
      if (mb >= 1000) *p++ = '0'+(int)((mb/1000)%10);
      if (mb >= 100)  *p++ = '0'+(int)((mb/100)%10);
      if (mb >= 10)   *p++ = '0'+(int)((mb/10)%10);
      *p++ = '0'+(int)(mb%10);
      *p++ = 'M';
    } else {
      unsigned long long kb = d / 1024ull;
      if (kb >= 100) *p++ = '0'+(int)((kb/100)%10);
      if (kb >= 10)  *p++ = '0'+(int)((kb/10)%10);
      *p++ = '0'+(int)(kb%10);
      *p++ = 'K';
    }
  }
  *p = 0;
}


static void http_progress_paint(struct platform *plt)
{
  u32 *fb;
  int i;
  http_ticks++;
  if (!plt || !plt->fbs[plt->active]) return;
  fb = (u32 *)plt->fbs[plt->active];
  /* top bar cyan progress */
  {
    int w = 1920;
    int fill = 0;
    if (http_bytes_total > 0)
      fill = (int)((http_bytes_done * (unsigned long long)w) / http_bytes_total);
    if (fill > w) fill = w;
    for (i = 0; i < 1920 * 16; i++) fb[i] = 0xFF0A1A3A;
    for (i = 0; i < fill * 16; i++) {
      int x = i / 16;
      int y = i % 16;
      fb[y * 1920 + x] = 0xFF00E5FF;
    }
  }
  plt_present(plt);
}

static int handle_upload(struct platform *plt, s32 fd, u8 *hdr, int hdr_len)
{
  /* Parse multipart: boundary from Content-Type */
  char boundary[80];
  int bi = 0;
  int ct = find_sub(hdr, hdr_len, "boundary=");
  if (ct < 0) {
    {
      const char *e = "NO BOUNDARY";
      int i = 0;
      http_state = 3;
      while (e[i] && i < 30) { http_err[i] = e[i]; i++; }
      http_err[i] = 0;
      http_fmt_prog();
      http_progress_paint(plt);
      send_err(plt, fd, "no boundary");
      return -1;
    }
  }
  ct += 9;
  boundary[bi++] = '-';
  boundary[bi++] = '-';
  while (ct < hdr_len && hdr[ct] != '\r' && hdr[ct] != '\n' && hdr[ct] != ';' && bi < 70)
    boundary[bi++] = (char)hdr[ct++];
  boundary[bi] = 0;

  /* kind from form: name="kind" ... value games/bios/core */
  char kind[16];
  kind[0] = 'g'; kind[1] = 'a'; kind[2] = 'm'; kind[3] = 'e'; kind[4] = 's'; kind[5] = 0;
  int ki = find_sub(hdr, hdr_len, "name=\"kind\"");
  if (ki >= 0) {
    int v = find_sub(hdr + ki, hdr_len - ki, "\r\n\r\n");
    if (v >= 0) {
      const u8 *p = hdr + ki + v + 4;
      if (p[0]=='b' && p[1]=='i') { kind[0]='b'; kind[1]='i'; kind[2]='o'; kind[3]='s'; kind[4]=0; }
      else if (p[0]=='c' && p[1]=='o') { kind[0]='c'; kind[1]='o'; kind[2]='r'; kind[3]='e'; kind[4]=0; }
      else if (p[0]=='s' && p[1]=='a') { kind[0]='s'; kind[1]='a'; kind[2]='v'; kind[3]='e'; kind[4]='s'; kind[5]=0; }
    }
  }

  /* filename= */
  char fname[96];
  fname[0] = 0;
  int fn = find_sub(hdr, hdr_len, "filename=\"");
  if (fn >= 0) {
    fn += 10;
    int i = 0;
    while (fn < hdr_len && hdr[fn] != '"' && i < 90)
      fname[i++] = (char)hdr[fn++];
    fname[i] = 0;
  }
  if (!fname[0]) {
    fname[0]='u'; fname[1]='p'; fname[2]='l'; fname[3]='o'; fname[4]='a'; fname[5]='d';
    fname[6]='.'; fname[7]='b'; fname[8]='i'; fname[9]='n'; fname[10]=0;
  }
  sanitize_name(fname);

  /* body start after headers of file part */
  int body_off = find_sub(hdr, hdr_len, "filename=\"");
  if (body_off < 0) {
    {
      const char *e = "NO FILE";
      int i = 0;
      http_state = 3;
      while (e[i] && i < 30) { http_err[i] = e[i]; i++; }
      http_err[i] = 0;
      http_fmt_prog();
      http_progress_paint(plt);
      send_err(plt, fd, "no file part");
      return -1;
    }
  }
  int hs = find_sub(hdr + body_off, hdr_len - body_off, "\r\n\r\n");
  if (hs < 0) {
    {
      const char *e = "NO BODY";
      int i = 0;
      http_state = 3;
      while (e[i] && i < 30) { http_err[i] = e[i]; i++; }
      http_err[i] = 0;
      http_fmt_prog();
      http_progress_paint(plt);
      send_err(plt, fd, "no body");
      return -1;
    }
  }
  body_off = body_off + hs + 4;

  /* Build path */
  char path[192];
  int pi = 0;
  const char *base = "/av_contents/content_tmp/";
  while (*base) path[pi++] = *base++;
  if (kind[0]=='g') {
    const char *b = "games/";
    while (*b) path[pi++] = *b++;
    if (plt->kmkdir)
      NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/games", (u64)0777, 0,0,0,0);
  } else if (kind[0]=='b') {
    const char *b = "bios/";
    while (*b) path[pi++] = *b++;
    if (plt->kmkdir)
      NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/bios", (u64)0777, 0,0,0,0);
  } else if (kind[0]=='c') {
    const char *b = "core/";
    while (*b) path[pi++] = *b++;
    if (plt->kmkdir)
      NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/core", (u64)0777, 0,0,0,0);
  } else if (kind[0]=='s') {
    const char *b = "saves/";
    while (*b) path[pi++] = *b++;
    if (plt->kmkdir)
      NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp/saves", (u64)0777, 0,0,0,0);
  }
  if (plt->kmkdir)
    NC(plt->gadget, plt->kmkdir, (u64)"/av_contents/content_tmp", (u64)0777, 0,0,0,0);

  for (int i = 0; fname[i] && pi < 190; i++) path[pi++] = fname[i];
  path[pi] = 0;

  s32 out = open_write(plt, path);
  if (out < 0) {
    {
      const char *e = "WRITE FAIL";
      int i = 0;
      http_state = 3;
      while (e[i] && i < 30) { http_err[i] = e[i]; i++; }
      http_err[i] = 0;
      http_fmt_prog();
      http_progress_paint(plt);
      send_err(plt, fd, "write open fail");
      return -1;
    }
  }

  http_bytes_done = 0;
  http_bytes_total = 0;
  http_ticks = 0;
  http_state = 1;
  http_err[0] = 0;
  http_prog[0] = 0;
  {
    int cl = find_sub(hdr, hdr_len, "Content-Length:");
    if (cl < 0) cl = find_sub(hdr, hdr_len, "content-length:");
    if (cl >= 0) {
      cl += 15;
      while (cl < hdr_len && (hdr[cl]==' ' || hdr[cl]=='\t')) cl++;
      unsigned long long val = 0;
      while (cl < hdr_len && hdr[cl] >= '0' && hdr[cl] <= '9') {
        val = val * 10ull + (unsigned long long)(hdr[cl] - '0');
        cl++;
      }
      if (val > 0) http_bytes_total = val;
    }
  }
  http_fmt_prog();
  http_progress_paint(plt);

  /* Write remainder of first buffer until boundary */
  int blen = 0;
  while (boundary[blen]) blen++;
  int end_rel = find_sub(hdr + body_off, hdr_len - body_off, boundary);
  if (end_rel >= 0) {
    int w = end_rel;
    /* trim trailing \r\n before boundary */
    if (w >= 2 && hdr[body_off + w - 2]=='\r') w -= 2;
    if (w > 0) {
      NC(plt->gadget, plt->kwrite, (u64)out, (u64)(hdr + body_off), (u64)w, 0,0,0);
      http_bytes_done += w;
      http_fmt_prog();
      http_progress_paint(plt);
    }
  } else {
    int already = hdr_len - body_off;
    if (already > 0) {
      NC(plt->gadget, plt->kwrite, (u64)out, (u64)(hdr + body_off), (u64)already, 0,0,0);
      http_bytes_done += already;
    }
    /* stream more */
    for (;;) {
      s32 n = sock_recv(plt, fd, rbuf, RBUF);
      if (n <= 0) break;
      int e = find_sub(rbuf, n, boundary);
      if (e >= 0) {
        int w = e;
        if (w >= 2 && rbuf[w-2]=='\r') w -= 2;
        if (w > 0) {
          NC(plt->gadget, plt->kwrite, (u64)out, (u64)rbuf, (u64)w, 0,0,0);
          http_bytes_done += w;
        }
        http_fmt_prog();
        http_progress_paint(plt);
        break;
      }
      NC(plt->gadget, plt->kwrite, (u64)out, (u64)rbuf, (u64)n, 0,0,0);
      http_bytes_done += n;
      if ((http_bytes_done & 0xFFFF) < (unsigned)n) { /* ~every 64K */
        http_fmt_prog();
        http_progress_paint(plt);
      }
    }
  }
  NC(plt->gadget, plt->kclose, (u64)out, 0,0,0,0,0);
  if (http_bytes_total > 0 && http_bytes_done < http_bytes_total)
    http_bytes_done = http_bytes_total;
  else if (http_bytes_total <= 0 && http_bytes_done > 0)
    http_bytes_total = http_bytes_done;
  http_state = 2; /* DONE */
  http_fmt_prog();
  http_progress_paint(plt);
  remember(fname);
  send_ok(plt, fd, fname);
  return 1;
}

static int handle_client(struct platform *plt, s32 fd)
{
  int total = 0;
  int n;
  int got_file = 0;
  for (int wait = 0; wait < 40 && total < RBUF - 1; wait++) {
    if (!sock_readable(plt, fd) && total > 0) break;
    n = (int)sock_recv(plt, fd, rbuf + total, RBUF - 1 - total);
    if (n <= 0) {
      if (total > 0) break;
      if (plt->usleep) NC(plt->gadget, plt->usleep, 50000, 0,0,0,0,0);
      continue;
    }
    total += n;
    rbuf[total] = 0;
    if (find_sub(rbuf, total, "\r\n\r\n") >= 0 && total > 64)
      break;
  }
  if (total < 4) {
    sock_close(plt, fd);
    return 0;
  }
  if (starts_with((char *)rbuf, "GET ") || starts_with((char *)rbuf, "HEAD ")) {
    if (find_sub(rbuf, total, " /dl/") >= 0) {
      char folder[16], fname[HTTP_NAME_MAX], dec[HTTP_NAME_MAX];
      int aa = find_sub(rbuf, total, " /dl/");
      int ii = aa + 5, j = 0;
      folder[0]=0; fname[0]=0;
      while (ii < total && rbuf[ii] != '/' && rbuf[ii] != ' ' && j < 14) folder[j++] = (char)rbuf[ii++];
      folder[j]=0;
      if (ii < total && rbuf[ii]=='/') ii++;
      j=0;
      while (ii < total && rbuf[ii] != ' ' && j < HTTP_NAME_MAX-1) fname[j++] = (char)rbuf[ii++];
      fname[j]=0;
      url_dec(dec, fname, HTTP_NAME_MAX);
      send_download(plt, fd, folder, dec);
    } else send_index(plt, fd);
  } else if (starts_with((char *)rbuf, "POST ")) {
    if (handle_upload(plt, fd, rbuf, total) > 0)
      got_file = 1;
  } else {
    send_err(plt, fd, "only GET/POST");
  }
  sock_close(plt, fd);
  return got_file;
}


static int http_on;
static struct platform *http_plt;

void saturn_http_begin(struct platform *plt)
{
  http_plt = plt;
  http_on = 1;
  files_done = 0;
  last_name[0] = 0;
  if (plt)
    plt_log(plt, "[HTTP] begin nonblock :1337\n");
}

void saturn_http_end(struct platform *plt)
{
  http_on = 0;
  if (plt)
    plt_log(plt, "[HTTP] end\n");
}

int saturn_http_active(void) { return http_on; }

int saturn_http_poll(struct platform *plt)
{
  s32 srv;
  s32 c;
  int got = 0;
  if (!http_on || !plt) return 0;
  srv = plt->ftp_srv_fd;
  if (srv < 0) return 0;

  /* Only accept when readable — never block menu */
  if (!sock_readable(plt, srv))
    return 0;
  c = sock_accept(plt, srv);
  if (c >= 0) {
    if (handle_client(plt, c) > 0)
      got = 1;
  }
  return got;
}

int saturn_http_files(void) { return files_done; }
const char *saturn_http_last_name(void) { return last_name; }
int saturn_http_bytes_done(void) { return http_bytes_done; }
int saturn_http_bytes_total(void) { return http_bytes_total; }
const char *saturn_http_progress(void) {
  if (!http_prog[0]) return "0K";
  return http_prog;
}

