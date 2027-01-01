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
#include <ctime>
using namespace std;

// Reversible Wikipedia revision-field predictor ported from the top-44
// enwik9-mcm-reading-order transform: editor IDs are copied per username and
// revision timestamps are predicted from adjacent revision IDs. Control
// markers stay line-oriented and are inverted in order.
namespace idfields {
static const string HEADER = "^WIKIREVISION1\n";
static const string USER = "        <username>";
static const string USER_END = "</username>";
static const string USER_ID = "        <id>";
static const string USER_ID_END = "</id>";
static const string REV_ID = "      <id>";
static const string REV_ID_END = "</id>";
static const string STAMP = "      <timestamp>";
static const string STAMP_END = "</timestamp>";

static inline bool starts_with(const string &s, const string &p) {
    return s.size() >= p.size() && memcmp(s.data(), p.data(), p.size()) == 0;
}
static inline bool ends_with(const string &s, const string &p) {
    return s.size() >= p.size() && memcmp(s.data() + s.size() - p.size(), p.data(), p.size()) == 0;
}
static inline bool value_of(const string &line, const string &pre, const string &suf, string *out) {
    if (!starts_with(line, pre) || !ends_with(line, suf) || line.size() < pre.size() + suf.size()) return false;
    *out = line.substr(pre.size(), line.size() - pre.size() - suf.size());
    return true;
}
static inline string xml_node(const string &pre, const string &suf, const string &v) {
    return pre + v + suf;
}
static inline long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
static inline void civil_from_days(long long z, int *y, int *m, int *d) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    const unsigned mm = mp + (mp < 10 ? 3 : -9);
    yy += mm <= 2;
    *y = (int)yy; *m = (int)mm; *d = (int)dd;
}
static inline bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static inline int days_in_month(int y, int m) {
    static const int d[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m == 2 && is_leap(y)) return 29;
    return (m >= 1 && m <= 12) ? d[m - 1] : 0;
}
static inline bool parse_digits(const string &s, size_t off, size_t n, int *v) {
    int x = 0;
    for (size_t i = 0; i < n; ++i) {
        char c = s[off + i];
        if (c < '0' || c > '9') return false;
        x = x * 10 + (c - '0');
    }
    *v = x; return true;
}
static inline bool seconds_of(const string &t, long long *out) {
    if (t.size() != 20 || t[4] != '-' || t[7] != '-' || t[10] != 'T' ||
        t[13] != ':' || t[16] != ':' || t[19] != 'Z') return false;
    int y = 0, mo, dd, hh, mi, ss;
    if (!parse_digits(t, 0, 4, &y) || !parse_digits(t, 5, 2, &mo) ||
        !parse_digits(t, 8, 2, &dd) || !parse_digits(t, 11, 2, &hh) ||
        !parse_digits(t, 14, 2, &mi) || !parse_digits(t, 17, 2, &ss)) return false;
    if (y < 1 || mo < 1 || mo > 12 || dd < 1 || dd > days_in_month(y, mo) ||
        hh > 23 || mi > 59 || ss > 59) return false;
    long long days = days_from_civil(y, (unsigned)mo, (unsigned)dd);
    long long epoch = days_from_civil(2000, 1, 1);
    *out = (days - epoch) * 86400LL + hh * 3600LL + mi * 60LL + ss;
    return true;
}
static inline bool format_seconds(long long secs, string& out) {
    long long t = 0;
    if (__builtin_add_overflow(946684800LL, secs, &t)) return false;
    time_t tt = (time_t)t;
    if ((long long)tt != t) return false;
    struct tm tmv {};
    if (!gmtime_r(&tt, &tmv)) return false;
    const int year = tmv.tm_year + 1900;
    if (year < 1 || year > 9999) return false;
    char buf[64];
    snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ",
             year, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    out = string(buf);
    return true;
}
struct Times {
    vector<long long> ordered;
    unordered_map<long long, long long> ts;
    bool prediction(long long revision, long long *out) const {
        auto it = ts.find(revision);
        if (it != ts.end()) { *out = it->second; return true; }
        if (ordered.empty()) return false;
        size_t pos = lower_bound(ordered.begin(), ordered.end(), revision) - ordered.begin();
        if (pos == 0) { *out = ts.at(ordered[0]); return true; }
        if (pos == ordered.size()) { *out = ts.at(ordered[ordered.size() - 1]); return true; }
        long long l = ordered[pos - 1], r = ordered[pos];
        long long tl = ts.at(l), tr = ts.at(r);
        if (r <= l) return false;
        __int128 num = (__int128)(revision - l) * (__int128)(tr - tl);
        __int128 den = (__int128)(r - l);
        __int128 q = num / den;
        if (num % den != 0 && num < 0) --q;
        __int128 val = (__int128)tl + q;
        if (val < INT64_MIN || val > INT64_MAX) return false;
        *out = (long long)val;
        return true;
    }
    void remember(long long revision, long long stamp) {
        if (!ts.count(revision)) {
            size_t pos = lower_bound(ordered.begin(), ordered.end(), revision) - ordered.begin();
            ordered.insert(ordered.begin() + (ptrdiff_t)pos, revision);
        }
        ts[revision] = stamp;
    }
};
static inline bool is_digits(const string &s) {
    if (s.empty() || s.size() > 18) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}
static inline long long parse_rev(const string &s, bool *ok) {
    if (!is_digits(s)) { *ok = false; return 0; }
    long long v = 0;
    for (char c : s) v = v * 10 + (c - '0');
    *ok = true; return v;
}
// line bytes without trailing '\n'; returns false if malformed marker.
static inline bool encode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear(); out.reserve(in.size() + 32);
    out.insert(out.end(), HEADER.begin(), HEADER.end());
    unordered_map<string, string> users;
    Times times;
    bool have_name = false, have_rev = false;
    string name, revision_s;
    long long revision = 0;
    size_t p = 0;
    while (p < in.size()) {
        size_t e = p;
        while (e < in.size() && in[e] != '\n') ++e;
        bool nl = e < in.size();
        string line((const char*)in.data() + p, e - p);
        string raw = line + (nl ? "\n" : "");
        p = e + (nl ? 1 : 0);
        if (!have_name && !have_rev && !starts_with(raw, "^") &&
            !starts_with(raw, "      <") && !starts_with(raw, "        <")) {
            out.insert(out.end(), raw.begin(), raw.end());
            continue;
        }
        string original = line;
        string encoded = starts_with(line, "^") ? ("^" + line) : line;
        if (have_name) {
            string ident;
            if (value_of(original, USER_ID, USER_ID_END, &ident)) {
                auto it = users.find(name);
                if (it != users.end() && it->second == ident) encoded = "^u";
                users[name] = ident;
            }
        }
        if (have_rev) {
            string text;
            if (value_of(original, STAMP, STAMP_END, &text)) {
                long long stamp;
                if (seconds_of(text, &stamp)) {
                    long long estimate;
                    if (times.prediction(revision, &estimate) &&
                        llabs(stamp - estimate) <= 86400LL) {
                        encoded = "^t" + to_string(stamp - estimate);
                    }
                    times.remember(revision, stamp);
                }
            }
        }
        string v;
        if (value_of(original, USER, USER_END, &v)) { name = v; have_name = true; }
        else if (value_of(original, REV_ID, REV_ID_END, &v)) {
            bool ok = false; long long rv = parse_rev(v, &ok);
            if (ok) { revision = rv; have_rev = true; }
            else { have_rev = false; }
        }
        out.insert(out.end(), encoded.begin(), encoded.end());
        if (nl) out.push_back('\n');
    }
    return true;
}
static inline bool decode(const vector<uint8_t> &in, vector<uint8_t> &out) {
    out.clear(); out.reserve(in.size() + 32);
    size_t p = 0;
    size_t e = 0;
    while (e < in.size() && in[e] != '\n') ++e;
    if (e >= in.size() || string((const char*)in.data(), e + 1) != HEADER) return false;
    p = e + 1;
    unordered_map<string, string> users;
    Times times;
    bool have_name = false, have_rev = false;
    string name;
    long long revision = 0;
    while (p < in.size()) {
        e = p;
        while (e < in.size() && in[e] != '\n') ++e;
        bool nl = e < in.size();
        string line((const char*)in.data() + p, e - p);
        string raw = line + (nl ? "\n" : "");
        p = e + (nl ? 1 : 0);
        if (!have_name && !have_rev && !starts_with(raw, "^") &&
            !starts_with(raw, "      <") && !starts_with(raw, "        <")) {
            out.insert(out.end(), raw.begin(), raw.end());
            continue;
        }
        string original = line;
        if (starts_with(line, "^")) {
            if (starts_with(line, "^^")) original = line.substr(1);
            else if (line == "^u" && have_name) {
                auto it = users.find(name);
                if (it == users.end()) return false;
                original = xml_node(USER_ID, USER_ID_END, it->second);
            } else if (starts_with(line, "^t") && have_rev) {
                long long d = 0;
                try { d = stoll(line.substr(2)); } catch (...) { return false; }
                long long estimate = 0;
                if (!times.prediction(revision, &estimate)) return false;
                long long stamp = 0;
                if (__builtin_add_overflow(estimate, d, &stamp)) return false;
                string stamp_text;
                if (!format_seconds(stamp, stamp_text)) return false;
                original = xml_node(STAMP, STAMP_END, stamp_text);
            } else {
                return false;
            }
        }
        string v;
        if (have_name) {
            string ident;
            if (value_of(original, USER_ID, USER_ID_END, &ident)) users[name] = ident;
        }
        if (have_rev) {
            string text;
            if (value_of(original, STAMP, STAMP_END, &text)) {
                long long stamp;
                if (seconds_of(text, &stamp)) times.remember(revision, stamp);
            }
        }
        if (value_of(original, USER, USER_END, &v)) { name = v; have_name = true; }
        else if (value_of(original, REV_ID, REV_ID_END, &v)) {
            bool ok = false; long long rv = parse_rev(v, &ok);
            if (ok) { revision = rv; have_rev = true; }
            else have_rev = false;
        }
        out.insert(out.end(), original.begin(), original.end());
        if (nl) out.push_back('\n');
    }
    return true;
}
} // namespace idfields
