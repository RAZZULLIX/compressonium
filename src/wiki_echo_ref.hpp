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
using namespace std;

// Reversible in-order Wikipedia title/link echo ported from the top-44
// enwik9-mcm-reading-order transform (S mode).
namespace wiki_echo_ref {
static const string HEADER = "WKE1S\n";
static const string RESERVED = "\x03\x05\x06\x07\x0c\x1b";

static inline bool is_reserved(unsigned char c) {
    return c == 3 || c == 5 || c == 6 || c == 7 || c == 12 || c == 27;
}
static inline string compact(const string &line) {
    string esc;
    esc.reserve(line.size() + 8);
    for (unsigned char c : line) {
        if (is_reserved(c)) esc.push_back('\x1b');
        esc.push_back((char)c);
    }
    if (esc.find('\0') == string::npos) return esc;
    static const pair<string,char> pairs[] = {
        {string("\0T",2), '\x03'}, {string("\0t",2), '\x05'},
        {string("\0p",2), '\x06'}, {string("\0s",2), '\x07'},
        {string("\0e",2), '\x0c'}
    };
    string out;
    out.reserve(esc.size());
    for (size_t i = 0; i < esc.size();) {
        bool hit = false;
        if (esc[i] == '\0' && i + 1 < esc.size()) {
            for (auto &p : pairs) {
                if (esc[i + 1] == p.first[1]) {
                    out.push_back(p.second); i += 2; hit = true; break;
                }
            }
        }
        if (!hit) out.push_back(esc[i++]);
    }
    return out;
}
static inline string expand(const string &line) {
    string out;
    out.reserve(line.size());
    for (size_t i = 0; i < line.size();) {
        unsigned char c = (unsigned char)line[i];
        if (c == 0x1b && i + 1 < line.size() && is_reserved((unsigned char)line[i + 1])) {
            out.push_back(line[i + 1]); i += 2; continue;
        }
        if (c == 0x03) { out += string("\0T",2); ++i; continue; }
        if (c == 0x05) { out += string("\0t",2); ++i; continue; }
        if (c == 0x06) { out += string("\0p",2); ++i; continue; }
        if (c == 0x07) { out += string("\0s",2); ++i; continue; }
        if (c == 0x0c) { out += string("\0e",2); ++i; continue; }
        out.push_back(line[i++]);
    }
    return out;
}
static inline string number_enc(size_t n) {
    string s;
    if (n < 64) s.push_back((char)(128 + n));
    else { s.push_back((char)(192 + n / 64)); s.push_back((char)(128 + n % 64)); }
    return s;
}
static inline bool take_num(const string &d, size_t &p, size_t &n) {
    if (p >= d.size() || (unsigned char)d[p] < 128) return false;
    unsigned char b = (unsigned char)d[p++];
    if (b < 192) { n = b - 128; return true; }
    if (p >= d.size()) return false;
    unsigned char b2 = (unsigned char)d[p++];
    if (b2 < 128 || b2 >= 192) return false;
    n = 64u * (size_t)(b - 192) + (size_t)(b2 - 128);
    return true;
}
static inline bool parse_title_line(const string &line, string &title) {
    if (line.rfind("    <title>", 0) != 0) return false;
    size_t s = 11;
    size_t e = line.find("</title>", s);
    if (e == string::npos) return false;
    string rest = line.substr(e + 8);
    if (rest != "" && rest != "\n" && rest != "\r\n") return false;
    string content = line.substr(s, e - s);
    if (content.size() < 6 || content.size() > 512) return false;
    for (unsigned char c : content) if (c == '\r' || c == '\n' || c == 0 || c == 0xff) return false;
    title = content;
    return true;
}
static inline string code_link(const string &target, const string &shown) {
    size_t lim = min(target.size(), shown.size());
    size_t p = 0, s = 0;
    while (p < lim && target[p] == shown[p]) ++p;
    while (s < lim && target[target.size() - 1 - s] == shown[shown.size() - 1 - s]) ++s;
    vector<string> choices;
    choices.push_back(shown);
    if (p >= 4) choices.push_back(string("\0p",2) + number_enc(p) + shown.substr(p));
    if (s >= 4) choices.push_back(string("\0s",2) + number_enc(s) + shown.substr(0, shown.size() - s));
    size_t off = target.find(shown);
    if (off != string::npos) {
        choices.push_back(string("\0e",2) + number_enc(off) + number_enc(shown.size()));
    }
    string best = choices[0];
    for (auto &c : choices) if (c.size() < best.size()) best = c;
    if (best == shown) return "[[" + target + "|" + shown + "]]";
    return "[[" + target + "|" + best + "]]";
}
static inline bool restore_link(const string &body, string &out) {
    // body is between [[ and ]]: target|dat
    size_t bar = body.find('|');
    if (bar == string::npos || bar + 1 >= body.size()) return false;
    string target = body.substr(0, bar);
    string d = body.substr(bar + 1);
    if (d.empty() || d[0] != '\0') return false;
    if (d.size() < 2) return false;
    char mode = d[1];
    size_t p = 2, n = 0;
    if (!take_num(d, p, n) || n > target.size()) return false;
    string tail = d.substr(p);
    string shown;
    if (mode == 'p') shown = target.substr(0, n) + tail;
    else if (mode == 's') shown = tail + target.substr(target.size() - n);
    else if (mode == 'e') {
        size_t p2 = p, sz = 0;
        if (!take_num(d, p2, sz) || p2 != d.size() || n + sz > target.size()) return false;
        shown = target.substr(n, sz);
    } else return false;
    out = "[[" + target + "|" + shown + "]]";
    return true;
}
static inline void process_links_encode(const string &line, string &out) {
    out.clear(); out.reserve(line.size());
    size_t i = 0;
    while (i < line.size()) {
        size_t st = line.find("[[", i);
        if (st == string::npos) { out.append(line, i, string::npos); break; }
        out.append(line, i, st - i);
        size_t en = line.find("]]", st + 2);
        size_t bar = en == string::npos ? string::npos : line.find('|', st + 2);
        if (en == string::npos || bar == string::npos || bar > en) {
            out.append(line, st, 2); i = st + 2; continue;
        }
        string target = line.substr(st + 2, bar - (st + 2));
        string shown = line.substr(bar + 1, en - (bar + 1));
        bool ok = target.size() >= 3 && target.size() <= 512 &&
                  shown.size() >= 4 && shown.size() <= 512;
        if (ok) {
            auto bad = [](const string &s) {
                for (unsigned char c : s) if (c=='['||c==']'||c=='|'||c=='\r'||c=='\n'||c==0||c==0xff) return true;
                return false;
            };
            if (bad(target) || bad(shown)) ok = false;
        }
        if (ok) {
            out += code_link(target, shown);
            i = en + 2;
        } else {
            out.append(line, st, 2);
            i = st + 2;
        }
    }
}
static inline void process_links_decode(const string &line, string &out) {
    out.clear(); out.reserve(line.size());
    size_t i = 0;
    while (i < line.size()) {
        size_t st = line.find("[[", i);
        if (st == string::npos) { out.append(line, i, string::npos); break; }
        out.append(line, i, st - i);
        size_t en = line.find("]]", st + 2);
        if (en == string::npos) { out.append(line, st, 2); i = st + 2; continue; }
        string body = line.substr(st + 2, en - (st + 2));
        string rep;
        bool done = false;
        if (body.find(string("|\0",2), 0) != string::npos) {
            // Python PATCH only replaces links whose shown text starts with \0p/\0s/\0e
            // and whose target/payload contain none of the regex-excluded bytes.
            size_t bar = body.find('|');
            bool valid = bar != string::npos && bar >= 3 && bar <= 512 &&
                         bar + 2 < body.size() && body.size() - (bar + 3) <= 520;
            if (valid) {
                for (size_t k = 0; k < bar; ++k) {
                    unsigned char c = (unsigned char)body[k];
                    if (c=='['||c==']'||c=='|'||c=='\r'||c=='\n'||c==0||c==0xff) { valid = false; break; }
                }
            }
            if (valid) {
                for (size_t k = bar + 3; k < body.size(); ++k) {
                    unsigned char c = (unsigned char)body[k];
                    if (c=='['||c==']'||c=='|'||c=='\r'||c=='\n'||c==0||c==0xff) { valid = false; break; }
                }
            }
            if (valid && bar + 2 < body.size() && body[bar + 1] == '\0' &&
                (body[bar + 2] == 'p' || body[bar + 2] == 's' || body[bar + 2] == 'e')) {
                if (restore_link(body, rep)) { out += rep; done = true; }
            }
        }
        if (done) i = en + 2;
        else { out.append(line, st, 2); i = st + 2; }
    }
}
static inline string replace_all(string s, const string &from, const string &to) {
    if (from.empty()) return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}
static inline bool encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear(); out.reserve(in.size() + 16);
    out.insert(out.end(), HEADER.begin(), HEADER.end());
    string title, lower;
    size_t p = 0;
    while (p < in.size()) {
        size_t e = p;
        while (e < in.size() && in[e] != '\n') ++e;
        bool has_nl = e < in.size();
        string line((const char*)in.data() + p, e - p + (has_nl ? 1 : 0));
        p = e + (has_nl ? 1 : 0);
        if (line.rfind("    <title>", 0) == 0) {
            string t;
            if (parse_title_line(line, t)) title = t; else title.clear();
            lower.clear();
            if (!title.empty() && isupper((unsigned char)title[0])) {
                lower = title; lower[0] = (char)tolower((unsigned char)title[0]);
            }
            string quoted = replace_all(line, string("\0",1), string("\0\xff",2));
            string enc = compact(quoted);
            out.insert(out.end(), enc.begin(), enc.end());
            continue;
        }
        if (line.rfind("  <page>", 0) == 0 || line.rfind("  </page>", 0) == 0) {
            title.clear(); lower.clear();
        }
        string z = replace_all(line, string("\0",1), string("\0\xff",2));
        if (!title.empty()) {
            z = replace_all(z, title, string("\0T",2));
            if (!lower.empty()) z = replace_all(z, lower, string("\0t",2));
        }
        if (z.find("[[") != string::npos && z.find('|') != string::npos) {
            string tmp; process_links_encode(z, tmp); z.swap(tmp);
        }
        string enc = compact(z);
        out.insert(out.end(), enc.begin(), enc.end());
    }
    return true;
}
static inline bool decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear(); out.reserve(in.size() + 16);
    size_t p = 0;
    while (p < in.size() && in[p] != '\n') ++p;
    if (p >= in.size() || string((const char*)in.data(), p + 1) != HEADER) return false;
    p++;
    string title, lower;
    while (p < in.size()) {
        size_t e = p;
        while (e < in.size() && in[e] != '\n') ++e;
        bool has_nl = e < in.size();
        string line((const char*)in.data() + p, e - p + (has_nl ? 1 : 0));
        p = e + (has_nl ? 1 : 0);
        line = expand(line);
        if (line.rfind("    <title>", 0) == 0) {
            string orig = replace_all(line, string("\0\xff",2), string("\0",1));
            string t;
            if (parse_title_line(orig, t)) title = t; else title.clear();
            lower.clear();
            if (!title.empty() && isupper((unsigned char)title[0])) {
                lower = title; lower[0] = (char)tolower((unsigned char)title[0]);
            }
            out.insert(out.end(), orig.begin(), orig.end());
            continue;
        }
        if (line.rfind("  <page>", 0) == 0 || line.rfind("  </page>", 0) == 0) {
            title.clear(); lower.clear();
        }
        if (line.find(string("|\0",2), 0) != string::npos) {
            string tmp; process_links_decode(line, tmp); line.swap(tmp);
        }
        if (!title.empty()) {
            line = replace_all(line, string("\0T",2), title);
            if (!lower.empty()) line = replace_all(line, string("\0t",2), lower);
        }
        line = replace_all(line, string("\0\xff",2), string("\0",1));
        out.insert(out.end(), line.begin(), line.end());
    }
    return true;
}
} // namespace wiki_echo_ref
