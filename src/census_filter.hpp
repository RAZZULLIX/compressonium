// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#pragma once
#include <bits/stdc++.h>
#include <unistd.h>
#include "third_party/census/readalike_prepr/census_transform.h"

// Reversible cmix-neif census number-rule transform (control-byte substitution
// for numbers derivable from other numbers on machine-written census pages).
// Runs as a file-based preprocessing stage; the source comes from the
// GPLv3 cmix-neif-2.0 repository.
static inline bool census_transform_mem(const vector<uint8_t> &in,
                                        vector<uint8_t> &out, bool encode) {
    char it[] = "/tmp/cmpcensiXXXXXX";
    int ifd = mkstemp(it);
    if (ifd < 0) { cerr << "census: mkstemp input failed\n"; return false; }
    string ip(it);
    size_t off = 0;
    while (off < in.size()) {
        ssize_t n = ::write(ifd, in.data() + off, in.size() - off);
        if (n <= 0) { ::close(ifd); ::unlink(ip.c_str()); return false; }
        off += (size_t)n;
    }
    ::close(ifd);
    char ot[] = "/tmp/cmpcensoXXXXXX";
    int ofd = mkstemp(ot);
    if (ofd < 0) { ::unlink(ip.c_str()); return false; }
    string op(ot);
    ::close(ofd);
    int ok = encode ? census_file_enc(ip.c_str(), op.c_str())
                    : census_file<0>(ip.c_str(), op.c_str());
    ::unlink(ip.c_str());
    if (!ok) { ::unlink(op.c_str()); return false; }
    ifstream f(op, ios::binary);
    if (!f) { ::unlink(op.c_str()); return false; }
    out.assign((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
    f.close();
    ::unlink(op.c_str());
    return true;
}
