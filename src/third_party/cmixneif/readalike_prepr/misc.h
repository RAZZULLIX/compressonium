// Based on STARLIT (Artemiy Margaritov, github.com/amargaritov/starlit,
// GPL-3.0), src/readalike_prepr/; inherited through fx2-cmix and cmix-lex.

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

// The comment-index transform inserts one line per affected page into .main
// (an index mark behind "</text>"), so the fixed cut lines of split4Decomp
// move by exactly that count; it follows from the total line count of the
// stream (intro and coda are untouched).  See cmtidx_transform.h.
#include "cmtidx_transform.h"

#define COMP_INTRO_END_LINE 29
#define COMP_MAIN_END_LINE  13146932
#define COMP_CODA_END_LINE  13147025

#define DECOMP_MAIN_END_LINE  13146905
#define DECOMP_INTRO_END_LINE 13146934
#define DECOMP_CODA_END_LINE  13147027

// Stream the input in 1 MiB blocks, counting line feeds to pick the output
// part.  The byte boundaries are identical to the former per-byte getc/putc
// loop; this only removes about one billion stdio calls per full run.
static void split_stream_buffered(const char* inname,
    FILE* first, FILE* second, FILE* third,
    long first_end, long second_end) {
  FILE* in = fopen(inname, "rb");
  if (!in) return;
  static const size_t kBuf = 1u << 20;
  unsigned char* buf = (unsigned char*)malloc(kBuf);
  if (!buf) { fclose(in); return; }
  long line_count = 0;
  size_t n;
  while ((n = fread(buf, 1, kBuf, in)) > 0) {
    size_t pos = 0;
    while (pos < n && line_count < first_end) {
      const size_t start = pos;
      while (pos < n && line_count < first_end) {
        const unsigned char c = buf[pos++];
        if (c == '\n') ++line_count;
      }
      fwrite(buf + start, 1, pos - start, first);
    }
    while (pos < n && line_count < second_end) {
      const size_t start = pos;
      while (pos < n && line_count < second_end) {
        const unsigned char c = buf[pos++];
        if (c == '\n') ++line_count;
      }
      fwrite(buf + start, 1, pos - start, second);
    }
    if (pos < n) fwrite(buf + pos, 1, n - pos, third);
  }
  free(buf);
  fclose(in);
}

void split4Comp(char const *enwik9_filename) {
  FILE* ifile = fopen(enwik9_filename, "rb");
  FILE* ofile1 = fopen(".intro", "wb");
  FILE* ofile2 = fopen(".main", "wb");
  FILE* ofile3 = fopen(".coda", "wb");
  if (!ifile || !ofile1 || !ofile2 || !ofile3) {
    if (ifile) fclose(ifile);
    if (ofile1) fclose(ofile1);
    if (ofile2) fclose(ofile2);
    if (ofile3) fclose(ofile3);
    return;
  }
  fclose(ifile);
  split_stream_buffered(enwik9_filename, ofile1, ofile2, ofile3,
      COMP_INTRO_END_LINE, COMP_MAIN_END_LINE);
  fclose(ofile1);
  fclose(ofile2);
  fclose(ofile3);
}

static bool split_copy_range(int ifd, int ofd, long long start, long long len) {
  long long done = 0;
  while (done < len) {
    off_t so = (off_t)(start + done), dof = (off_t)done;
    size_t want = (size_t)(len - done > (long long)(1 << 30) ? (1 << 30) : len - done);
    ssize_t n = copy_file_range(ifd, &so, ofd, &dof, want, 0);
    if (n > 0) { done += n; continue; }
    break;
  }
  if (done == len) return true;
  const size_t B = 1u << 22;
  char* b = (char*)malloc(B);
  if (!b) return false;
  while (done < len) {
    size_t want = (size_t)(len - done > (long long)B ? B : len - done);
    ssize_t r = pread(ifd, b, want, (off_t)(start + done));
    if (r <= 0) { free(b); return false; }
    size_t off = 0;
    while (off < (size_t)r) {
      ssize_t w = pwrite(ofd, b + off, (size_t)r - off, (off_t)(done + (long long)off));
      if (w <= 0) { free(b); return false; }
      off += (size_t)w;
    }
    done += r;
  }
  free(b);
  return true;
}

void split4Decomp() {
  int ifd = open(".input_decomp", O_RDONLY);
  if (ifd >= 0) {
    struct stat st;
    if (fstat(ifd, &st) == 0 && st.st_size > 0) {
      const long long size = (long long)st.st_size;
      // The two cut lines sit a fixed distance from the end: first_end =
      // total_lines - 122, second_end = total_lines - 93.  The split offsets
      // are therefore behind the 123rd and 94th line feed from the end.
      long long off1 = -1, off2 = -1, cnt = 0;
      const long long RS = 1 << 20;
      char* rb = (char*)malloc((size_t)RS);
      if (rb) {
        long long cur = size;
        while (cur > 0 && cnt < 123) {
          long long start = cur > RS ? cur - RS : 0;
          size_t want = (size_t)(cur - start);
          ssize_t got = pread(ifd, rb, want, (off_t)start);
          if (got <= 0) break;
          for (long long i = (long long)got - 1; i >= 0; --i) {
            if (rb[i] == '\n') {
              ++cnt;
              if (cnt == 94) off2 = start + i + 1;
              if (cnt == 123) { off1 = start + i + 1; break; }
            }
          }
          cur = start;
        }
        free(rb);
        if (off1 >= 0 && off2 >= 0 && off1 <= off2 && off2 <= size) {
          int mfd = open(".main_decomp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
          int ifd2 = open(".intro_decomp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
          int cfd = open(".coda_decomp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
          if (mfd >= 0 && ifd2 >= 0 && cfd >= 0 &&
              split_copy_range(ifd, mfd, 0, off1) &&
              split_copy_range(ifd, ifd2, off1, off2 - off1) &&
              split_copy_range(ifd, cfd, off2, size - off2)) {
            close(mfd); close(ifd2); close(cfd);
            close(ifd);
            return;
          }
          if (mfd >= 0) { close(mfd); unlink(".main_decomp"); }
          if (ifd2 >= 0) { close(ifd2); unlink(".intro_decomp"); }
          if (cfd >= 0) { close(cfd); unlink(".coda_decomp"); }
        }
      }
    }
    close(ifd);
  }
  FILE* ifile = fopen(".input_decomp", "rb");
  FILE* ofile1 = fopen(".intro_decomp", "wb");
  FILE* ofile2 = fopen(".main_decomp", "wb");
  FILE* ofile3 = fopen(".coda_decomp", "wb");
  if (!ifile || !ofile1 || !ofile2 || !ofile3) {
    if (ifile) fclose(ifile);
    if (ofile1) fclose(ofile1);
    if (ofile2) fclose(ofile2);
    if (ofile3) fclose(ofile3);
    return;
  }
  fclose(ifile);
  const long sh = cmtidx_line_shift(".input_decomp");
  const long b1 = 13146906 + sh, b2 = 13146935 + sh;   // the coda runs to the end
  split_stream_buffered(".input_decomp", ofile2, ofile1, ofile3, b1, b2);
  fclose(ofile1);
  fclose(ofile2);
  fclose(ofile3);
}
