// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant
//
// A small, header-only helper for writing runnable C++ build scripts.
//
// It describes compiler commands as argument vectors and executes them without
// going through a shell on POSIX hosts. Only compiler command-line conventions
// are assumed, so it can drive lzcc/ftlc as well as compatible C/C++ compilers
// such as cc, c++, gcc, g++, clang and clang++.
//
// On WASI there is no process spawning. Command::run()/capture() report an
// error there; a host shim can instead inspect argv()/to_string() or install a
// CompileTask runner callback.

#pragma once

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(__wasi__)
#  define LZCC_BUILD_DETAIL_WASI 1
#elif defined(_WIN32) || defined(__ftl_windows__)
#  define LZCC_BUILD_DETAIL_WINDOWS 1
#else
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#  define LZCC_BUILD_DETAIL_POSIX 1
#endif

namespace lzcc {

struct RunResult {
    int status = -1;
    std::string output;

    [[nodiscard]] bool ok() const noexcept { return status == 0; }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }
};

struct Command {
    std::string program;
    std::vector<std::string> args;
    std::string cwd;
    std::vector<std::pair<std::string, std::string>> env;

    [[nodiscard]] std::vector<std::string> argv() const {
        std::vector<std::string> out;
        out.reserve(args.size() + 1);
        out.push_back(program);
        for (const std::string& a : args) out.push_back(a);
        return out;
    }

    // A human-readable command line, using POSIX shell quoting. This is meant
    // for logging/planning; execution does not use a shell on POSIX hosts.
    [[nodiscard]] std::string to_string() const;

    // Run with inherited stdio, or capture combined stdout and stderr.
    [[nodiscard]] RunResult run() const;
    [[nodiscard]] RunResult capture() const;
};

struct CompileTask {
    using CommandRunner = RunResult (*)(const Command&, void*);

    std::string compiler;
    std::string output;
    std::vector<std::string> sources;
    std::vector<std::string> flags;
    std::vector<std::string> link_flags;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::vector<std::string> undefines;
    std::vector<std::string> library_dirs;
    std::vector<std::string> libraries;
    std::string language;
    std::string cwd;
    std::vector<std::pair<std::string, std::string>> env;

    bool compile_only = false;
    bool shared = false;
    bool preprocess = false;
    bool assembly = false;
    bool syntax_only = false;
    bool freestanding = false;
    bool pic = false;
    bool debug = false;
    int optimization = -1;

    // Optional custom executor for hosts without native process spawning.
    // On WASI a shim can route this to the compiler running as a module.
    CommandRunner runner = nullptr;
    void* runner_context = nullptr;

    CompileTask() : compiler(default_compiler()) {}
    explicit CompileTask(std::string program) : compiler(std::move(program)) {}

    static std::string default_compiler() {
        if (const char* v = std::getenv("LZCC"); v && *v) return std::string(v);
        if (const char* v = std::getenv("FTLC"); v && *v) return std::string(v);
        return std::string("lzcc");
    }

    CompileTask& set_compiler(std::string program) {
        compiler = std::move(program);
        return *this;
    }
    CompileTask& set_output(std::string path) {
        output = std::move(path);
        return *this;
    }
    CompileTask& set_language(std::string lang) {
        language = std::move(lang);
        return *this;
    }
    CompileTask& set_cwd(std::string dir) {
        cwd = std::move(dir);
        return *this;
    }
    CompileTask& add_source(std::string source) {
        sources.push_back(std::move(source));
        return *this;
    }
    CompileTask& add_sources(std::initializer_list<std::string_view> list) {
        for (std::string_view s : list) sources.emplace_back(s.data(), s.size());
        return *this;
    }
    CompileTask& add_flag(std::string flag) {
        flags.push_back(std::move(flag));
        return *this;
    }
    CompileTask& add_flags(std::initializer_list<std::string_view> list) {
        for (std::string_view s : list) flags.emplace_back(s.data(), s.size());
        return *this;
    }
    CompileTask& add_link_flag(std::string flag) {
        link_flags.push_back(std::move(flag));
        return *this;
    }
    CompileTask& add_include(std::string dir) {
        include_dirs.push_back(std::move(dir));
        return *this;
    }
    CompileTask& add_define(std::string def) {
        defines.push_back(std::move(def));
        return *this;
    }
    CompileTask& add_undefine(std::string name) {
        undefines.push_back(std::move(name));
        return *this;
    }
    CompileTask& add_library_dir(std::string dir) {
        library_dirs.push_back(std::move(dir));
        return *this;
    }
    CompileTask& add_library(std::string name) {
        libraries.push_back(std::move(name));
        return *this;
    }
    CompileTask& add_env(std::string name, std::string value) {
        env.emplace_back(std::move(name), std::move(value));
        return *this;
    }
    CompileTask& set_optimization(int level) {
        optimization = level;
        return *this;
    }
    CompileTask& set_debug(bool on = true) {
        debug = on;
        return *this;
    }
    CompileTask& set_pic(bool on = true) {
        pic = on;
        return *this;
    }
    CompileTask& set_freestanding(bool on = true) {
        freestanding = on;
        return *this;
    }
    CompileTask& set_compile_only(bool on = true) {
        compile_only = on;
        return *this;
    }
    CompileTask& set_shared(bool on = true) {
        shared = on;
        return *this;
    }
    CompileTask& set_preprocess(bool on = true) {
        preprocess = on;
        return *this;
    }
    CompileTask& set_assembly(bool on = true) {
        assembly = on;
        return *this;
    }
    CompileTask& set_syntax_only(bool on = true) {
        syntax_only = on;
        return *this;
    }
    CompileTask& set_runner(CommandRunner fn, void* context = nullptr) {
        runner = fn;
        runner_context = context;
        return *this;
    }

    [[nodiscard]] Command command() const {
        Command cmd;
        cmd.program = compiler.empty() ? default_compiler() : compiler;
        cmd.cwd = cwd;
        cmd.env = env;

        for (const std::string& f : flags) cmd.args.push_back(f);
        if (optimization >= 0) cmd.args.push_back("-O" + std::to_string(optimization));
        if (debug) cmd.args.push_back("-g");
        if (pic) cmd.args.push_back("-fPIC");
        if (freestanding) cmd.args.push_back("-ffreestanding");
        if (compile_only) cmd.args.push_back("-c");
        if (shared) cmd.args.push_back("-shared");
        if (preprocess) cmd.args.push_back("-E");
        if (assembly) cmd.args.push_back("-S");
        if (syntax_only) cmd.args.push_back("-fsyntax-only");

        for (const std::string& dir : include_dirs) {
            if (dir.rfind("-I", 0) == 0) cmd.args.push_back(dir);
            else cmd.args.push_back("-I" + dir);
        }
        for (const std::string& def : defines) {
            if (def.rfind("-D", 0) == 0) cmd.args.push_back(def);
            else cmd.args.push_back("-D" + def);
        }
        for (const std::string& name : undefines) {
            if (name.rfind("-U", 0) == 0) cmd.args.push_back(name);
            else cmd.args.push_back("-U" + name);
        }
        if (!language.empty()) {
            cmd.args.push_back("-x");
            cmd.args.push_back(language);
        }
        if (!output.empty()) {
            cmd.args.push_back("-o");
            cmd.args.push_back(output);
        }
        for (const std::string& source : sources) cmd.args.push_back(source);

        for (const std::string& dir : library_dirs) {
            if (dir.rfind("-L", 0) == 0) cmd.args.push_back(dir);
            else cmd.args.push_back("-L" + dir);
        }
        for (const std::string& lib : libraries) {
            if (!lib.empty() && lib.front() == '-') cmd.args.push_back(lib);
            else cmd.args.push_back("-l" + lib);
        }
        for (const std::string& f : link_flags) cmd.args.push_back(f);
        return cmd;
    }

    // A simple staleness check: output exists and is not older than any named
    // source. Header dependencies are intentionally not tracked here.
    [[nodiscard]] bool up_to_date() const {
        if (output.empty()) return false;
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::exists(output, ec) || ec) return false;
        fs::file_time_type built = fs::last_write_time(output, ec);
        if (ec) return false;
        for (const std::string& source : sources) {
            if (!fs::exists(source, ec) || ec) return false;
            fs::file_time_type written = fs::last_write_time(source, ec);
            if (ec || written > built) return false;
        }
        return true;
    }

    [[nodiscard]] bool needs_build() const { return !up_to_date(); }

    [[nodiscard]] RunResult run() const {
        Command cmd = command();
        if (runner) return runner(cmd, runner_context);
        return cmd.run();
    }

    [[nodiscard]] RunResult capture() const {
        Command cmd = command();
        if (runner) return runner(cmd, runner_context);
        return cmd.capture();
    }

    [[nodiscard]] RunResult build() const { return run(); }
};

namespace detail {

inline bool plain_shell_arg(std::string_view arg) {
    if (arg.empty()) return false;
    for (char c : arg) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                  c == '@' || c == '%' || c == '+' || c == '=' || c == ':' || c == ',' || c == '.' || c == '/' ||
                  c == '-';
        if (!ok) return false;
    }
    return true;
}

inline std::string shell_quote(std::string_view arg) {
    if (arg.empty()) return "''";
    if (plain_shell_arg(arg)) return std::string(arg);
    std::string out = "'";
    for (char c : arg) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

inline std::string windows_quote(std::string_view arg) {
    if (arg.empty()) return "\"\"";
    if (plain_shell_arg(arg)) return std::string(arg);
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"') out += "\\\"";
        else out += c;
    }
    out += '"';
    return out;
}

inline RunResult failed_to_start(const std::string& program, const std::string& why) {
    RunResult r;
    r.status = -1;
    r.output = "cannot run '" + program + "': " + why;
    return r;
}

inline int decode_wait_status(int status) {
    if ((status & 0x7f) == 0) return (status >> 8) & 0xff;
    if ((status & 0x7f) != 0x7f) return 128 + (status & 0x7f);
    return 127;
}

#if defined(LZCC_BUILD_DETAIL_POSIX)

inline RunResult run_native(const Command& cmd, bool capture) {
    std::vector<std::string> words = cmd.argv();
    std::vector<char*> argv;
    argv.reserve(words.size() + 1);
    for (std::string& w : words) argv.push_back(const_cast<char*>(w.c_str()));
    argv.push_back(nullptr);

    int fds[2] = {-1, -1};
    if (capture && ::pipe(fds) != 0) return failed_to_start(cmd.program, std::strerror(errno));

    std::fflush(nullptr);
    pid_t pid = ::fork();
    if (pid < 0) {
        int e = errno;
        if (capture) {
            ::close(fds[0]);
            ::close(fds[1]);
        }
        return failed_to_start(cmd.program, std::strerror(e));
    }
    if (pid == 0) {
        if (!cmd.cwd.empty() && ::chdir(cmd.cwd.c_str()) != 0) ::_exit(127);
        for (const auto& kv : cmd.env) ::setenv(kv.first.c_str(), kv.second.c_str(), 1);
        if (capture) {
            ::dup2(fds[1], 1);
            ::dup2(fds[1], 2);
            ::close(fds[0]);
            ::close(fds[1]);
        }
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    RunResult result;
    if (capture) {
        ::close(fds[1]);
        char buffer[4096];
        for (;;) {
            long n = static_cast<long>(::read(fds[0], buffer, sizeof buffer));
            if (n > 0) result.output.append(buffer, static_cast<std::size_t>(n));
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        ::close(fds[0]);
    }

    int status = 0;
    for (;;) {
        pid_t waited = ::waitpid(pid, &status, 0);
        if (waited >= 0) break;
        if (errno == EINTR) continue;
        return failed_to_start(cmd.program, std::strerror(errno));
    }
    result.status = decode_wait_status(status);
    return result;
}

#elif defined(LZCC_BUILD_DETAIL_WINDOWS)

inline std::string read_file_text(const std::string& path) {
    std::string out;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char buffer[4096];
        for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) out.append(buffer, n);
        std::fclose(f);
    }
    return out;
}

inline RunResult run_native(const Command& cmd, bool capture) {
    std::vector<std::string> words = cmd.argv();
    std::string line;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i) line += ' ';
        line += windows_quote(words[i]);
    }

    std::filesystem::path old_cwd;
    std::error_code current_ec;
    if (!cmd.cwd.empty()) {
        old_cwd = std::filesystem::current_path(current_ec);
        if (current_ec) return failed_to_start(cmd.program, current_ec.message());
        std::filesystem::current_path(cmd.cwd, current_ec);
        if (current_ec) return failed_to_start(cmd.program, current_ec.message());
    }
#if defined(__ftl_windows__)
    for (const auto& kv : cmd.env) setenv(kv.first.c_str(), kv.second.c_str(), 1);
#elif defined(_MSC_VER)
    for (const auto& kv : cmd.env) _putenv_s(kv.first.c_str(), kv.second.c_str());
#endif

    std::string log_path;
    if (capture) {
        static unsigned counter = 0;
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
        if (ec) dir = std::filesystem::path(".");
        log_path = (dir / ("lzcc-build-" + std::to_string(counter++) + ".log")).string();
        line += " > " + windows_quote(log_path) + " 2>&1";
    }

    int rc = std::system(line.c_str());
    if (!cmd.cwd.empty() && !current_ec) std::filesystem::current_path(old_cwd, current_ec);

    RunResult result;
    result.status = rc;
    if (capture) {
        result.output = read_file_text(log_path);
        std::remove(log_path.c_str());
    }
    return result;
}

#else

inline RunResult run_native(const Command& cmd, bool /*capture*/) {
    return failed_to_start(cmd.program,
        "native process execution is not available on this target; use CompileTask::set_runner or execute command().argv()");
}

#endif

}  // namespace detail

inline std::string Command::to_string() const {
    std::string out = detail::shell_quote(program);
    for (const std::string& arg : args) {
        out += ' ';
        out += detail::shell_quote(arg);
    }
    return out;
}

inline RunResult Command::run() const { return detail::run_native(*this, false); }
inline RunResult Command::capture() const { return detail::run_native(*this, true); }

}  // namespace lzcc
