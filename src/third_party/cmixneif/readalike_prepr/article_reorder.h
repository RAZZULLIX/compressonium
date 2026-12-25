// Based on STARLIT (Artemiy Margaritov, github.com/amargaritov/starlit,
// GPL-3.0), src/readalike_prepr/; inherited through fx2-cmix and cmix-lex.
#ifndef ARTICLE_REORDER_H
#define ARTICLE_REORDER_H
#include "../meld.h"

#include <string.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdint>
#include <unordered_map>
#include <fstream>
#include <sys/stat.h>
#include <algorithm>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <pthread.h>
#include <atomic>

#include <stdlib.h>
#include "order_codec.h"
#include "../../super_fast_sort/super_fast_sort.h"

#define NUM_OF_ARTICLES 243425

struct Accumulator {
  int id;
  int start;
  int end;
};

enum ParserState {
  expect_page = 0,
  expect_id,
  expect_pageend
};

int line_count = 0;
static char s[8192*8];

const char *patterns1[] = { "<page>", "<id>", "</page>" };
const int transitions1[3] = { expect_id, expect_pageend, expect_page };
// pages of the loaded file: id and line range
static Accumulator* vec = nullptr;
static size_t vec_n = 0, vec_cap = 0;
static char* line_buf = nullptr;      // text of all lines, back to back
static uint64_t* line_off = nullptr;  // line i = line_buf[line_off[i] .. line_off[i+1])
static size_t line_n = 0, line_cap = 0;
// in phda9
int wfgets(char *str, int count, FILE  *fp);
void wfputs(const char *str,FILE *fp);

// Write lines a..b (inclusive) of the store.
static void writeLines(int a, int b, FILE* out) {
  fwrite(line_buf + line_off[a], 1, (size_t)(line_off[b + 1] - line_off[a]), out);
}

static void freeLines() {
  free(line_buf); line_buf = nullptr;
  free(line_off); line_off = nullptr;
  line_n = line_cap = 0;
  free(vec); vec = nullptr;
  vec_n = vec_cap = 0;
}

void loadFile(const char *fname) {

    line_count = 0;
    int  state = expect_page;
    Accumulator acc;
    {
      FILE* sf = fopen(fname, "rb");   // size without stat (one import less)
      size_t n = 0; if (sf) { fseek(sf, 0, SEEK_END); n = (size_t)ftell(sf); fclose(sf); }
      freeLines();
      line_buf = (char*)malloc(n + 1);  // the text never outgrows the file
      line_cap = n / 40 + 2;            // enwik9 averages ~75 B per line
      line_off = (uint64_t*)malloc(line_cap * sizeof(uint64_t));
      if (!line_buf || !line_off) exit(1);
      line_off[0] = 0;
    }
    FILE* file = fopen(fname, "rb");
    while (wfgets(s, 8192*8, file) )  {
    char *p = strstr(s, patterns1[state]);
    if (p) {
      if (state==expect_page){
           acc.start = line_count;
      }else if(state==expect_id){
           char *p = strstr(s, patterns1[1]); //id
           if (p){
               p=p+4;
               acc.id = atoi(p);
           }
      }else if(state==expect_pageend){
           acc.end = line_count;
      }
      state = transitions1[state];
      if (state == expect_page){
        if (vec_n == vec_cap) {
          vec_cap = vec_cap * 2 + 262144;
          vec = (Accumulator*)realloc(vec, vec_cap * sizeof(Accumulator));
          if (!vec) exit(1);
        }
        vec[vec_n++] = acc;
       }
    }
    line_count++;
    {
      const size_t len = strlen(s), o = line_off[line_n];
      memcpy(line_buf + o, s, len);
      if (++line_n == line_cap) {
        line_cap *= 2;
        line_off = (uint64_t*)realloc(line_off, line_cap * sizeof(uint64_t));
        if (!line_off) exit(1);
      }
      line_off[line_n] = o + len;
    }
  }
  fclose(file);

}
// The store holds .main up to its first NUL, and .main has none: the lines
// read below are those of the file.
void reorder() {
    loadFile(".main");
    const char* const txt = line_buf;
    const char* const txt_end = line_buf + line_off[line_n];

    // Article numbers need to be remapped (see article_remap.cpp): at every
    // page line the number of non-redirect pages before the previous page is
    // mapped to the index of that page (the last write wins, an unwritten
    // number maps to 0).  remap[u + 1] is the page of unit u.
    int* remap = (int*)calloc(NUM_OF_ARTICLES + 2, sizeof(int));
    {
      int count1 = -1, count2 = -1;
      bool redirect = false;
      for (const char* p = txt; p < txt_end; ) {
        const char* e = (const char*)memchr(p, '\n', (size_t)(txt_end - p));
        const size_t n = e ? (size_t)(e - p) : (size_t)(txt_end - p);
        if (ord::IsRedirLine(p, n)) redirect = true;
        if (n == 8 && memcmp(p, "  <page>", 8) == 0) {
          if (count2 + 1 <= NUM_OF_ARTICLES + 1) remap[count2 + 1] = count1;
          if (!redirect) ++count2;
          ++count1;
          redirect = false;
        }
        p += n + 1;
      }
    }

    int* units = (int*)malloc(NUM_OF_ARTICLES * sizeof(int));
    const int nu = ord::DecodeOrderV3(".new_article_order", txt, (size_t)(txt_end - txt),
                                     units, NUM_OF_ARTICLES);
    if (nu < 0) {
      msg_stop(115);
      exit(1);
    }
    int* positions = (int*)malloc((size_t)(nu + NUM_OF_ARTICLES) * sizeof(int));
    unsigned char* used = (unsigned char*)calloc(NUM_OF_ARTICLES, 1);
    int np = 0;
    for (int i = 0; i < nu; i++) {
      int res = remap[units[i] + 1];    // Article numbers get remapped.
      positions[np++] = res;
      used[res] = 1;
    }
    free(units); free(remap);

    const int n_front = np;
    if (np < NUM_OF_ARTICLES) {
        for (int i = 0; i < NUM_OF_ARTICLES; i++) {
            if (used[i] == 0) {
                positions[np++] = i;
            }
       }
    }
    free(used);

  FILE* out = fopen(".main_reordered", "wb");
  const int n_rest = np - n_front;
  for(int i = 0; i < np; i++) {
    int pos = positions[i < n_rest ? n_front + i : i - n_rest];
    writeLines(vec[pos].start, vec[pos].end, out);
  }
  fclose(out);
  free(positions);
  freeLines();
}

// pages by id ascending (the ids of enwik9 are distinct)
static int AccLess(const void* a, const void* b) {
  const int x = ((const Accumulator*)a)->id, y = ((const Accumulator*)b)->id;
  return (x > y) - (x < y);
}

static void sort_legacy() {
  loadFile(".main_decomp_restored");

  bool fast = true;
  uint32_t maxid = 0;
  std::vector<uint32_t> ids(vec_n);
  for (size_t i = 0; i < vec_n; i++) {
    if (vec[i].id < 0) { fast = false; break; }
    ids[i] = (uint32_t)vec[i].id;
    if (ids[i] > maxid) maxid = ids[i];
  }
  std::vector<int32_t> byid;
  if (fast) {
    byid.assign((size_t)maxid + 1, -1);
    for (size_t i = 0; i < vec_n; i++) {
      int32_t& slot = byid[ids[i]];
      if (slot != -1) { fast = false; break; }
      slot = (int32_t)i;
    }
  }
  if (fast) super_fast_sort_uint32(ids.data(), ids.size());
  else qsort(vec, vec_n, sizeof(Accumulator), AccLess);

  FILE* out = fopen(".main_decomp_restored_sorted", "wb");
  for (size_t i = 0; i < vec_n; i++) {
    const Accumulator& a = fast ? vec[(size_t)byid[ids[i]]] : vec[i];
    writeLines(a.start, a.end, out);
  }

  fclose(out);
  freeLines();
}

// Fast byte-range sort: parses the restored stream directly from an mmap (no
// line store), sorts the page ids and writes the reordered pages with a
// thread pool of non-overlapping pwrite calls.
struct FastSpan { uint64_t s, e; int32_t id; };
static int FastSpanLess(const void* a, const void* b) {
  const int x = ((const FastSpan*)a)->id, y = ((const FastSpan*)b)->id;
  return (x > y) - (x < y);
}
static inline const char* fast_find_pat(const char* p, size_t n, const char* pat, size_t pl) {
  if (n < pl) return 0;
  size_t i = 0;
  while (i + pl <= n) {
    const char* q = (const char*)memchr(p + i, '<', n - i - pl + 1);
    if (!q) return 0;
    i = (size_t)(q - p);
    if (memcmp(q, pat, pl) == 0) return q;
    ++i;
  }
  return 0;
}
static inline int fast_atoi(const char* p, const char* end) {
  while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ||
                     *p == '\f' || *p == '\v')) ++p;
  int sign = 1;
  if (p < end && (*p == '+' || *p == '-')) { if (*p == '-') sign = -1; ++p; }
  long v = 0;
  while (p < end && *p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); ++p; }
  return (int)(sign * v);
}

struct FastWriteTask { size_t a, b; uint64_t off; };
struct FastWriteCtx {
  const char* data;
  const FastSpan* sp;
  const uint32_t* page_idx;
  const FastWriteTask* tasks;
  size_t ntasks;
  std::atomic<size_t> next;
  int fd;
  int err;
};
static void* fast_write_worker(void* arg) {
  FastWriteCtx* c = (FastWriteCtx*)arg;
  std::vector<char> buf;
  for (;;) {
    const size_t k = c->next.fetch_add(1);
    if (k >= c->ntasks) break;
    const FastWriteTask& t = c->tasks[k];
    size_t need = 0;
    for (size_t i = t.a; i < t.b; ++i) {
      const FastSpan& sp = c->sp[c->page_idx[i]];
      need += (size_t)(sp.e - sp.s);
    }
    buf.resize(need);
    size_t o = 0;
    for (size_t i = t.a; i < t.b; ++i) {
      const FastSpan& sp = c->sp[c->page_idx[i]];
      const size_t l = (size_t)(sp.e - sp.s);
      memcpy(buf.data() + o, c->data + sp.s, l);
      o += l;
    }
    size_t done = 0;
    while (done < need) {
      ssize_t w = pwrite(c->fd, buf.data() + done, need - done,
                         (off_t)(t.off + done));
      if (w < 0) { if (errno == EINTR) continue; c->err = 1; return 0; }
      if (w == 0) { c->err = 1; return 0; }
      done += (size_t)w;
    }
  }
  return 0;
}

static int post_sort_threads() {
  int nt = 16;
  const char* e = getenv("POST_THREADS");
  if (e && *e) nt = atoi(e);
  if (nt < 1) nt = 1;
  if (nt > 32) nt = 32;
  return nt;
}

void sort() {
  const char* path = ".main_decomp_restored";
  int fd = open(path, O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0 || st.st_size <= 0) {
    if (fd >= 0) close(fd);
    sort_legacy();
    return;
  }
  const size_t size = (size_t)st.st_size;
  const char* data = (const char*)mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (data == MAP_FAILED || memchr(data, 0, size) != 0) {
    if (data != MAP_FAILED) munmap((void*)data, size);
    close(fd);
    sort_legacy();
    return;
  }
  std::vector<FastSpan> sp;
  sp.reserve(256 * 1024);
  size_t pos = 0;
  int state = 0;             // 0 page, 1 id, 2 page-end
  FastSpan cur;
  while (pos < size) {
    const size_t avail = size - pos;
    const size_t lim = avail < 65535 ? avail : 65535;
    const char* line = data + pos;
    const char* nl = (const char*)memchr(line, '\n', lim);
    const size_t len = nl ? (size_t)(nl - line) + 1 : lim;
    if (state == 0) {
      if (fast_find_pat(line, len, "<page>", 6)) {
        cur.s = (uint64_t)pos;
        state = 1;
      }
    } else if (state == 1) {
      const char* p = fast_find_pat(line, len, "<id>", 4);
      if (p) {
        cur.id = fast_atoi(p + 4, line + len);
        state = 2;
      }
    } else {
      if (fast_find_pat(line, len, "</page>", 7)) {
        cur.e = (uint64_t)(pos + len);
        sp.push_back(cur);
        state = 0;
      }
    }
    pos += len;
  }
  const size_t n = sp.size();
  bool fast = true;
  uint32_t maxid = 0;
  std::vector<uint32_t> ids(n);
  for (size_t i = 0; i < n; ++i) {
    if (sp[i].id < 0) { fast = false; break; }
    ids[i] = (uint32_t)sp[i].id;
    if (ids[i] > maxid) maxid = ids[i];
  }
  std::vector<int32_t> byid;
  if (fast) {
    byid.assign((size_t)maxid + 1, -1);
    for (size_t i = 0; i < n; ++i) {
      int32_t& slot = byid[ids[i]];
      if (slot != -1) { fast = false; break; }
      slot = (int32_t)i;
    }
  }
  std::vector<uint32_t> page_idx(n);
  if (fast) {
    super_fast_sort_uint32(ids.data(), ids.size());
    for (size_t i = 0; i < n; ++i) page_idx[i] = (uint32_t)byid[ids[i]];
  } else {
    qsort(sp.data(), n, sizeof(FastSpan), FastSpanLess);
    for (size_t i = 0; i < n; ++i) page_idx[i] = (uint32_t)i;
  }
  const char* data2 = data;
  std::vector<uint64_t> offs(n + 1, 0);
  for (size_t i = 0; i < n; ++i) {
    const FastSpan& sp1 = sp[page_idx[i]];
    offs[i + 1] = offs[i] + (sp1.e - sp1.s);
  }
  const uint64_t total = offs[n];
  const char* outpath = ".main_decomp_restored_sorted";
  int ofd = open(outpath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (ofd < 0) exit(1);
  if (ftruncate(ofd, (off_t)total) != 0) { close(ofd); exit(1); }
  const int nt = post_sort_threads();
  const size_t CHUNK = 512;
  if (nt <= 1 || n < 2048) {
    std::vector<char> buf;
    for (size_t a = 0; a < n; a += CHUNK) {
      const size_t b = a + CHUNK < n ? a + CHUNK : n;
      size_t need = (size_t)(offs[b] - offs[a]);
      buf.resize(need);
      size_t o = 0;
      for (size_t i = a; i < b; ++i) {
        const FastSpan& s1 = sp[page_idx[i]];
        const size_t l = (size_t)(s1.e - s1.s);
        memcpy(buf.data() + o, data2 + s1.s, l);
        o += l;
      }
      size_t done = 0;
      while (done < need) {
        ssize_t w = pwrite(ofd, buf.data() + done, need - done, (off_t)(offs[a] + done));
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; close(ofd); exit(1); }
        done += (size_t)w;
      }
    }
  } else {
    std::vector<FastWriteTask> tasks;
    for (size_t a = 0; a < n; a += CHUNK) {
      const size_t b = a + CHUNK < n ? a + CHUNK : n;
      tasks.push_back(FastWriteTask{a, b, offs[a]});
    }
    FastWriteCtx ctx;
    ctx.data = data2; ctx.sp = sp.data(); ctx.page_idx = page_idx.data();
    ctx.tasks = tasks.data(); ctx.ntasks = tasks.size();
    ctx.next.store(0); ctx.fd = ofd; ctx.err = 0;
    std::vector<pthread_t> tids((size_t)nt);
    int made = 0;
    for (int t = 0; t < nt; ++t) {
      if (pthread_create(&tids[(size_t)t], 0, fast_write_worker, &ctx) != 0) break;
      ++made;
    }
    for (int t = 0; t < made; ++t) pthread_join(tids[(size_t)t], 0);
    if (made == 0 || ctx.err) { close(ofd); exit(1); }
    if (made < nt) {
      // Process the remaining tasks on the calling thread.
      fast_write_worker(&ctx);
      if (ctx.err) { close(ofd); exit(1); }
    }
  }
  close(ofd);
  munmap((void*)data, size);
  close(fd);
}
#endif // ARTICLE_REORDER_H
