// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#include <bits/stdc++.h>
using namespace std;

static const char *PATTERNS[] = {
    "<text xml:space=\"preserve\">", "</text>", "<revision>", "</revision>",
    "<contributor>", "</contributor>", "<username>", "</username>",
    "<timestamp>", "</timestamp>", "<parentid>", "</parentid>",
    "<redirect title=\"", "</page>", "<page>", "<title>", "</title>",
    "<comment>", "</comment>", "<minor/>", "<id>", "</id>", "<ns>", "</ns>",
    "<mediawiki", "</mediawiki>", "<siteinfo>", "</siteinfo>", "<sitename>", "</sitename>",
    "<dbname>", "</dbname>", "<base>", "</base>", "<generator>", "</generator>",
    "<case>", "</case>", "<namespaces>", "</namespaces>", "<namespace ", "</namespace>",
    "<namespaces>", "<restrictions>", "</restrictions>",
    "&lt;", "&gt;", "&amp;", "&quot;", "&apos;", "&#", "[[", "]]", "{{", "}}",
    "'''", "''", "==", "====", "\n\n", "  ", "<ref>", "</ref>", "<nowiki>", "</nowiki>",
    "<small>", "</small>", "<br />", "<br/>", "<br>", "</br>", "<div", "</div>",
    "<span", "</span>", "<b>", "</b>", "<i>", "</i>", "<u>", "</u>", "<p>", "</p>",
    "<table", "</table>", "<tr>", "</tr>", "<td", "</td>", "<th", "</th>",
    "<ul>", "</ul>", "<ol>", "</ol>", "<li>", "</li>", "<blockquote>", "</blockquote>",
    "<!--", "-->", "<category", "</category>", "<includeonly>", "</includeonly>",
    "<noinclude>", "</noinclude>", "<onlyinclude>", "</onlyinclude>",
};
static const int NPAT = (int)(sizeof(PATTERNS) / sizeof(PATTERNS[0]));
static const int MAX_TOKEN = 127;  // bytes 0x80..0xFE

static vector<uint8_t> read_all(const string &path) {
    ifstream f(path, ios::binary);
    if (!f) { cerr << "cannot open " << path << "\n"; exit(1); }
    return vector<uint8_t>((istreambuf_iterator<char>(f)), istreambuf_iterator<char>());
}
static void write_all(const string &path, const vector<uint8_t> &v) {
    ofstream f(path, ios::binary);
    if (!f) { cerr << "cannot write " << path << "\n"; exit(1); }
    f.write(reinterpret_cast<const char*>(v.data()), (streamsize)v.size());
}

static void encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    const size_t n = in.size();
    // longest match first: sort indices by pattern length (deterministic ties)
    vector<int> order(NPAT);
    iota(order.begin(), order.end(), 0);
    sort(order.begin(), order.end(), [](int a, int b) {
        size_t la = strlen(PATTERNS[a]), lb = strlen(PATTERNS[b]);
        return la != lb ? la > lb : a < b;
    });
    const int use = min(NPAT, MAX_TOKEN);
    for (size_t i = 0; i < n; ) {
        int best = -1, blen = 0;
        for (int k = 0; k < use; ++k) {
            int pi = order[k];
            size_t pl = strlen(PATTERNS[pi]);
            if (i + pl <= n && memcmp(&in[i], PATTERNS[pi], pl) == 0) {
                best = pi; blen = (int)pl; break;
            }
        }
        if (best >= 0 && best < use) {
            out.push_back((uint8_t)(0x80 + best));
            i += blen;
        } else {
            uint8_t b = in[i++];
            if (b >= 0x80) { out.push_back(0xFF); out.push_back(b); }
            else out.push_back(b);
        }
    }
}

static void decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    for (size_t i = 0; i < in.size(); ) {
        uint8_t b = in[i++];
        if (b < 0x80) out.push_back(b);
        else if (b == 0xFF) {
            if (i >= in.size()) exit(1);
            out.push_back(in[i++]);
        } else {
            int pi = (int)b - 0x80;
            if (pi < 0 || pi >= std::min(NPAT, MAX_TOKEN)) exit(1);
            const char *s = PATTERNS[pi];
            out.insert(out.end(), s, s + strlen(s));
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 4) { cerr << "usage: xml_wrt c|d in out\n"; return 2; }
    string mode = argv[1];
    vector<uint8_t> in = read_all(argv[2]), out;
    if (mode == "c") encode(in, out);
    else if (mode == "d") decode(in, out);
    else return 2;
    write_all(argv[3], out);
    return 0;
}
