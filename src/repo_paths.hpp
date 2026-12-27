// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#pragma once
#include <string>
#include <vector>
#include <initializer_list>
#include <unistd.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>

// Portable lookup of bundled helper binaries and assets. Checks cwd-relative
// paths first, then paths relative to the executable (repo/build/<bin> ->
// repo/). No developer home directory is assumed.
namespace repo_paths {

static inline std::string dirname_of(const std::string& p) {
    const size_t pos = p.find_last_of('/');
    return pos == std::string::npos ? std::string(".") : p.substr(0, pos);
}

static inline std::vector<std::string> search_roots() {
    std::vector<std::string> roots;
    char exe[PATH_MAX];
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        const std::string ed = dirname_of(std::string(exe));
        roots.push_back(ed);
        roots.push_back(ed + "/..");
    }
    return roots;
}

static inline bool is_executable(const std::string& p) {
    return ::access(p.c_str(), X_OK) == 0;
}

static inline bool is_readable(const std::string& p) {
    return ::access(p.c_str(), R_OK) == 0;
}

static inline std::string find_executable(
    const char* env_name,
    std::initializer_list<const char*> rels,
    const std::string& fallback) {
    if (env_name) {
        const char* env = ::getenv(env_name);
        if (env && *env) return std::string(env);
    }
    for (const char* r : rels) {
        if (is_executable(r)) return std::string(r);
    }
    for (const auto& root : search_roots()) {
        for (const char* r : rels) {
            std::string p = root + "/" + r;
            if (is_executable(p)) return p;
        }
    }
    return fallback;
}

static inline std::string find_readable(
    const char* env_name,
    std::initializer_list<const char*> rels,
    const std::string& fallback) {
    if (env_name) {
        const char* env = ::getenv(env_name);
        if (env && *env) return std::string(env);
    }
    for (const char* r : rels) {
        if (is_readable(r)) return std::string(r);
    }
    for (const auto& root : search_roots()) {
        for (const char* r : rels) {
            std::string p = root + "/" + r;
            if (is_readable(p)) return p;
        }
    }
    return fallback;
}

static inline std::string find_dir_with_executable(
    const char* env_name,
    std::initializer_list<const char*> rel_dirs,
    const char* marker,
    const std::string& fallback) {
    if (env_name) {
        const char* env = ::getenv(env_name);
        if (env && *env) return std::string(env);
    }
    for (const char* d : rel_dirs) {
        std::string p = std::string(d) + "/" + marker;
        if (is_executable(p)) return std::string(d);
    }
    for (const auto& root : search_roots()) {
        for (const char* d : rel_dirs) {
            std::string dir = root + "/" + d;
            if (is_executable(dir + "/" + marker)) return dir;
        }
    }
    return fallback;
}

} // namespace repo_paths
