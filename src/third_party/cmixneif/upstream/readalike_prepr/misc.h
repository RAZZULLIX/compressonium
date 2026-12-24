// Based on STARLIT (Artemiy Margaritov, github.com/amargaritov/starlit,
// GPL-3.0), src/readalike_prepr/; inherited through fx2-cmix and cmix-lex.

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

void split4Decomp() {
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
