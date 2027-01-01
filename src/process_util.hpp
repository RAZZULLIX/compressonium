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
#include <utility>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>

// Small argv-based subprocess runner. Helpers receive paths as argv entries
// instead of being interpolated into a shell command line.
namespace process_util {

static inline std::string resolve_executable(const std::string& exe) {
    if (exe.empty()) return exe;
    char resolved[PATH_MAX];
    if (realpath(exe.c_str(), resolved)) return std::string(resolved);
    if (exe[0] == '/') return exe;
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd))) return std::string(cwd) + "/" + exe;
    return exe;
}

static inline int run(const std::string& exe,
                      const std::vector<std::string>& args,
                      const std::string& cwd = std::string(),
                      const std::vector<std::string>& unset_env = {},
                      const std::vector<std::pair<std::string, std::string>>& set_env = {},
                      bool quiet = false) {
    const std::string path = resolve_executable(exe);
    std::vector<char*> argv;
    argv.reserve(args.size() + 2);
    argv.push_back(const_cast<char*>(path.c_str()));
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        for (const auto& k : unset_env) ::unsetenv(k.c_str());
        for (const auto& kv : set_env) {
            if (::setenv(kv.first.c_str(), kv.second.c_str(), 1) != 0) _exit(126);
        }
        if (!cwd.empty() && ::chdir(cwd.c_str()) != 0) _exit(126);
        if (quiet) {
            const int fd = ::open("/dev/null", O_WRONLY);
            if (fd >= 0) {
                ::dup2(fd, STDOUT_FILENO);
                ::dup2(fd, STDERR_FILENO);
                if (fd > STDERR_FILENO) ::close(fd);
            }
        }
        ::execv(path.c_str(), argv.data());
        _exit(127);
    }
    int status = 0;
    for (;;) {
        const pid_t r = ::waitpid(pid, &status, 0);
        if (r == pid) break;
        if (r < 0 && errno == EINTR) continue;
        return -1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}

} // namespace process_util
