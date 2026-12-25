// ISBN-10 check characters out of the text.  The check character of a correct
// ISBN-10 follows from its nine digits, so the text stage in front of the WRT
// removes it and the inverse stage computes it again.
//   -e: Pack() on .ready4cmix right before the compression (the last text
//       stage; census line, metadata block codec, IP stage and text start
//       work on the coder stream behind the WRT).
//   archive9: Put() is a byte filter on the WRT inverse of the main stream
//       (preprocessor::Decode hands every byte to Put() instead of putc()).
// Preprocessor: a correct ISBN-10 check character is removed.  Where the
//   recognizer fires on the original (a genuine 9-digit "ISBN"), the mark
//   byte is inserted at P.  A wrong check character stays: the number keeps
//   ten characters, and the recognizer does not fire on it.
// Postprocessor: where the recognizer fires, it drops the mark at P if
//   there is one and inserts the computed check character otherwise.
// Recognizer (Step() of the recognizer state, the same on both sides): the word "isbn" in any case; up
//   to 3 of ' ' '-' ':' '=' TAB; nine digits, between them runs of at most 3
//   ' '/'-'.  If the nine digits carry a separator, P lies behind the one
//   ' '/'-' that follows the ninth digit (none: no site), otherwise directly
//   behind the ninth digit.  It fires at P iff the byte there ends the number:
//   no digit, no X/x, no ' '/'-' followed by a digit or X/x.  The separator in
//   front of the check character stays.  A separator behind an unseparated
//   body ("047026844-1") is no place of a check character: a removed
//   "0643090681" followed by '-' would read the same (on enwik9 a '-' would
//   allow 13 more removals but block 27, a ' ' would block 3,526).
// The coder side (Isbn2State) finds P in the coder stream by itself; the check
//   characters the stage left are ordinary tokens of the transformer.
// The mark is 0x0B (kMarke): it must end a number for the recognizer and pass
//   the WRT as one byte of the 208-value set.  0x0B differs from the most
//   frequent byte behind an ISBN-10 (line feed, 44 %) only in the last bit and
//   never follows an ISBN-10 in enwik9.
#ifndef ISBN_CHECK_H_
#define ISBN_CHECK_H_
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <vector>

namespace isbn_check {

static const unsigned int kMarke = 0x0B;
static_assert(kMarke < 0x80 && !(kMarke >= '0' && kMarke <= '9') &&
              kMarke != 'X' && kMarke != 'x' && kMarke != ' ' && kMarke != '-' &&
              kMarke != 0x06 && kMarke != 0x07 && kMarke != 0x0C && kMarke != 0x40 &&
              !((kMarke | 0x20u) >= 'a' && (kMarke | 0x20u) <= 'z'),
    "the marker must end a number and pass the WRT as one byte");

inline bool Ziffer(unsigned int c) { return c - '0' < 10u; }
inline bool Zehnt(unsigned int c) { return Ziffer(c) || (c | 0x20u) == 'x'; }
inline bool Trenner(unsigned int c) { return c == ' ' || c == '-'; }
inline bool Buchst(unsigned int c) { return (c | 0x20u) - 'a' < 26u; }

// ------------------------------------------------------------ text stage
// The buffer of Pack() ends in a zero byte: a zero is no digit, no
// separator and no letter, so no length guard is needed.
// Does the byte at p end the number?
inline bool Endet(const unsigned char* d, size_t p) {
  if (Zehnt(d[p])) return false;
  return !(Trenner(d[p]) && Zehnt(d[p + 1]));
}

struct IsbnTail {
  unsigned char an;    // set in the archive9 branch: only the main stream
  unsigned char kw;    // letters of the current word matched against "isbn", 5: another word
  unsigned char zu;    // 0 free, 1 prefix and digits, 2 behind the ninth digit of a
                       // separated body, 3 at P, 4 at P with a separator held back
  unsigned char nd, gap, sep, hold;
  int s;               // check sum, from the ninth digit on the check character
  void Step(unsigned int u);
  void Put(int c, FILE* o);
};
inline IsbnTail after_at = {0, 5, 0, 0, 0, 0, 0, 0};   // kw 5: no keyword at byte 0

// The recognizer on one byte of the text outside P (zu < 3).
__attribute__((noinline, minsize)) inline void IsbnTail::Step(unsigned int u) {
  if (Buchst(u)) {                       // a letter: the word grows
    kw = (kw < 4 && (u | 0x20u) == (unsigned char)"isbn"[kw]) ? kw + 1 : 5;
    zu = 0;
    return;
  }
  if (kw == 4) {                         // "isbn" as a word, u is the first byte behind it
    zu = 1;
    nd = gap = sep = 0;
    s = 0;
  }
  kw = 0;
  if (zu == 2) {
    zu = Trenner(u) ? 3 : 0;
  } else if (zu == 1) {
    if (Ziffer(u)) {
      s += ++nd * (int)(u - '0');
      gap = 0;
      if (nd == 9) {
        zu = sep ? 2 : 3;
        s %= 11;
        s = s == 10 ? 'X' : '0' + s;
      }
    } else if (Trenner(u) || (!nd && (u == ':' || u == '=' || u == '\t'))) {
      sep |= nd;
      if (++gap > 3) zu = 0;
    } else {
      zu = 0;
    }
  }
}

__attribute__((noinline, minsize)) inline void IsbnTail::Put(int c, FILE* o) {
  if (zu >= 3) {                         // c is the byte at P or the one behind it
    const int z = zu;
    zu = 0;
    if (z == 3 && c == (int)kMarke) return;           // genuine 9-digit number
    if (z == 3 && c >= 0 && Trenner((unsigned int)c)) {
      zu = 4;
      hold = (unsigned char)c;
      return;
    }
    if (c < 0 || !Zehnt((unsigned int)c)) putc(s, o);
    if (z == 4) putc(hold, o);
  }
  if (c < 0) return;
  putc(c, o);
  if (an) Step((unsigned int)c);
}

__attribute__((noinline, minsize, cold)) inline void Pack() {
  FILE* f = fopen(".ready4cmix", "rb");
  if (!f) exit(3);
  fseek(f, 0L, SEEK_END);
  const size_t n = (size_t)ftell(f);
  fseek(f, 0L, SEEK_SET);
  unsigned char* d = (unsigned char*)calloc(n + 1, 1);   // a zero byte behind
  if (!d || fread(d, 1, n, f) != n) exit(3);
  fclose(f);
  f = fopen(".ready4cmix", "wb");
  if (!f) exit(3);
  static const size_t kOutBuf = 1u << 20;
  unsigned char* out = (unsigned char*)malloc(kOutBuf);
  if (!out) exit(3);
  size_t on = 0;
  unsigned char zu = 0, kw = 5, nd = 0, gap = 0, sep = 0, hold = 0;
  int s = 0;
  for (size_t i = 0; i < n; ++i) {
    if (zu == 3) {                       // i is P
      zu = 0;
      if (d[i] == s && Endet(d, i + 1) && d[i + 1] != kMarke) {   // correct: out
        continue;
      }
      if (Endet(d, i)) {
        if (on + 8 > kOutBuf) { fwrite(out, 1, on, f); on = 0; }
        out[on++] = (unsigned char)kMarke;
      }
    }
    if (on + 8 > kOutBuf) { fwrite(out, 1, on, f); on = 0; }
    const unsigned char u = d[i];
    out[on++] = u;
    if (Buchst(u)) {                     // a letter: the word grows
      kw = (kw < 4 && (u | 0x20u) == (unsigned char)"isbn"[kw]) ? kw + 1 : 5;
      zu = 0;
      continue;
    }
    if (kw == 4) {                       // "isbn" as a word, u is the first byte behind it
      zu = 1;
      nd = gap = sep = 0;
      s = 0;
    }
    kw = 0;
    if (zu == 2) {
      zu = Trenner(u) ? 3 : 0;
    } else if (zu == 1) {
      if (Ziffer(u)) {
        s += ++nd * (int)(u - '0');
        gap = 0;
        if (nd == 9) {
          zu = sep ? 2 : 3;
          s %= 11;
          s = s == 10 ? 'X' : '0' + s;
        }
      } else if (Trenner(u) || (!nd && (u == ':' || u == '=' || u == '\t'))) {
        sep |= nd;
        if (++gap > 3) zu = 0;
      } else {
        zu = 0;
      }
    }
  }
  if (zu == 3) {                         // a site at the end of the text
    if (on + 8 > kOutBuf) { fwrite(out, 1, on, f); on = 0; }
    out[on++] = (unsigned char)kMarke;
  }
  if (on) fwrite(out, 1, on, f);
  free(out);
  if (fclose(f)) exit(3);
  free(d);
}

// One newline-aligned chunk: after a line feed the recognizer state is
// always (zu = 0, kw = 0), so chunks cut behind a '\n' are independent.  The
// first chunk starts with the file's initial state (kw = 5); the last one
// performs the final Put(-1) flush.
static inline void UnpackRange(const unsigned char* in, size_t n,
                               std::vector<unsigned char>& outv,
                               size_t* outn, bool first, bool last) {
  outv.resize(n + n / 8 + 256);
  unsigned char* out = outv.data();
  size_t on = 0;
  unsigned char zu = 0, kw = first ? 5 : 0, nd = 0, gap = 0, sep = 0, hold = 0;
  int s = 0;
  for (size_t i = 0; i < n; ++i) {
    const unsigned char u = in[i];
    if (zu >= 3) {
      const unsigned char z = zu;
      zu = 0;
      if (z == 3 && u == kMarke) continue;
      if (z == 3 && Trenner(u)) { zu = 4; hold = u; continue; }
      if (!Zehnt(u)) {
        if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
        out[on++] = (unsigned char)s;
      }
      if (z == 4) {
        if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
        out[on++] = hold;
      }
    }
    if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
    out[on++] = u;
    if (Buchst(u)) {
      kw = (kw < 4 && (u | 0x20u) == (unsigned char)"isbn"[kw]) ? kw + 1 : 5;
      zu = 0;
      continue;
    }
    if (kw == 4) {
      zu = 1;
      nd = gap = sep = 0;
      s = 0;
    }
    kw = 0;
    if (zu == 2) {
      zu = Trenner(u) ? 3 : 0;
    } else if (zu == 1) {
      if (Ziffer(u)) {
        s += ++nd * (int)(u - '0');
        gap = 0;
        if (nd == 9) {
          zu = sep ? 2 : 3;
          s %= 11;
          s = s == 10 ? 'X' : '0' + s;
        }
      } else if (Trenner(u) || (!nd && (u == ':' || u == '=' || u == '\t'))) {
        sep |= nd;
        if (++gap > 3) zu = 0;
      } else {
        zu = 0;
      }
    }
  }
  if (last && zu >= 3) {
    const unsigned char z = zu;
    zu = 0;
    if (z == 4) {
      if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
      out[on++] = (unsigned char)s;
      if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
      out[on++] = hold;
    } else {
      if (on + 16 > outv.size()) { outv.resize(outv.size() * 2); out = outv.data(); }
      out[on++] = (unsigned char)s;
    }
  }
  *outn = on;
}

static inline int isbn_post_threads() {
  int nt = 16;
  const char* e = getenv("POST_THREADS");
  if (e && *e) nt = atoi(e);
  if (nt < 1) nt = 1;
  if (nt > 32) nt = 32;
  return nt;
}

// Position behind the first '\n' at or after pos (or size).
static long long isbn_next_line(int fd, long long pos, long long size) {
  if (pos >= size) return size;
  char b[65536];
  long long cur = pos;
  while (cur < size) {
    size_t want = (size_t)(size - cur < (long long)sizeof b ? size - cur : (long long)sizeof b);
    ssize_t got = pread(fd, b, want, (off_t)cur);
    if (got <= 0) return size;
    const void* p = memchr(b, '\n', (size_t)got);
    if (p) return cur + (long long)((const char*)p - b) + 1;
    cur += got;
  }
  return size;
}

struct IsbnTask {
  int fd;
  long long start, len;
  bool first, last;
  std::vector<unsigned char> in, out;
  size_t outn;
  int rc;
};

static void* isbn_task_run(void* arg) {
  IsbnTask* t = (IsbnTask*)arg;
  t->in.resize((size_t)t->len);
  size_t got = 0;
  while (got < (size_t)t->len) {
    ssize_t r = pread(t->fd, t->in.data() + got, (size_t)t->len - got,
                      (off_t)(t->start + (long long)got));
    if (r <= 0) { t->rc = 1; t->outn = 0; return 0; }
    got += (size_t)r;
  }
  if (t->len > 0) UnpackRange(t->in.data(), (size_t)t->len, t->out, &t->outn, t->first, t->last);
  else { t->out.clear(); t->outn = 0; }
  t->rc = 0;
  return 0;
}

static bool isbn_write_all(int fd, const unsigned char* p, size_t n) {
  size_t off = 0;
  while (off < n) {
    ssize_t w = write(fd, p + off, n - off);
    if (w <= 0) return false;
    off += (size_t)w;
  }
  return true;
}

// Buffered inverse of Pack(): same byte filter as Put() with an = 1,
// {kw = 5} initial state and the final Put(-1) flush, without per-byte stdio.
// Parallel: the file is cut behind line feeds into independent chunks and the
// transformed chunks are written in order.
inline void UnpackFile(const char* inpath, const char* outpath) {
  const int nthreads = isbn_post_threads();
  int fd = open(inpath, O_RDONLY);
  if (fd < 0) exit(3);
  struct stat st;
  if (fstat(fd, &st) != 0) { close(fd); exit(3); }
  const long long size = (long long)st.st_size;
  int ofd = open(outpath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (ofd < 0) { close(fd); exit(3); }
  if (size < (1 << 20)) {
    // Small file / single thread: one chunk (same state machine).
    std::vector<unsigned char> in((size_t)size), out;
    size_t got = 0;
    while (got < in.size()) {
      ssize_t r = pread(fd, in.data() + got, in.size() - got, (off_t)got);
      if (r <= 0) { close(fd); close(ofd); exit(3); }
      got += (size_t)r;
    }
    size_t on = 0;
    UnpackRange(in.data(), in.size(), out, &on, true, true);
    if (!isbn_write_all(ofd, out.data(), on)) { close(fd); close(ofd); exit(3); }
    close(fd);
    if (close(ofd) != 0) exit(3);
    return;
  }
  const long long chunk_target = 4LL << 20;
  const long long batch_target = chunk_target * nthreads;
  std::vector<IsbnTask> tasks((size_t)nthreads);
  std::vector<pthread_t> tids((size_t)nthreads);
  std::vector<long long> bounds((size_t)nthreads + 1);
  for (int i = 0; i < nthreads; ++i) {
    tasks[(size_t)i].fd = fd;
    tasks[(size_t)i].out.reserve((size_t)(chunk_target + chunk_target / 8 + 1024));
    tasks[(size_t)i].in.reserve((size_t)chunk_target);
  }
  long long bstart = 0;
  while (bstart < size) {
    long long target_end = bstart + batch_target;
    long long bend = target_end >= size ? size : isbn_next_line(fd, target_end, size);
    bounds[0] = bstart;
    for (int i = 1; i < nthreads; ++i) {
      long long target = bstart + (bend - bstart) * i / nthreads;
      long long from = target;
      if (bounds[(size_t)i - 1] > from) from = bounds[(size_t)i - 1];
      long long b = from >= bend ? bend : isbn_next_line(fd, from, bend);
      if (b > bend) b = bend;
      bounds[(size_t)i] = b;
    }
    bounds[(size_t)nthreads] = bend;
    int live = 0;
    for (int i = 0; i < nthreads; ++i) {
      IsbnTask& t = tasks[(size_t)i];
      t.start = bounds[(size_t)i];
      t.len = bounds[(size_t)i + 1] - t.start;
      t.first = (i == 0 && t.start == 0);
      t.last = (bounds[(size_t)i + 1] == size);
      t.outn = 0; t.rc = 0;
      if (t.len == 0) {
        // Empty chunk: only the EOF flush may matter (always a no-op from zu=0).
        t.out.clear();
        continue;
      }
      if (pthread_create(&tids[(size_t)i], 0, isbn_task_run, &t) != 0) {
        close(fd); close(ofd); exit(3);
      }
      ++live;
    }
    for (int i = 0; i < nthreads; ++i) {
      if (tasks[(size_t)i].len == 0) continue;
      if (pthread_join(tids[(size_t)i], 0) != 0) { close(fd); close(ofd); exit(3); }
    }
    (void)live;
    for (int i = 0; i < nthreads; ++i) {
      IsbnTask& t = tasks[(size_t)i];
      if (t.rc != 0) { close(fd); close(ofd); exit(3); }
      if (t.outn && !isbn_write_all(ofd, t.out.data(), t.outn)) { close(fd); close(ofd); exit(3); }
    }
    bstart = bend;
  }
  close(fd);
  if (close(ofd) != 0) exit(3);
}

}  // namespace isbn_check

#endif
