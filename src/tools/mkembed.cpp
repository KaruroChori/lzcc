// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "../support/sha256.h"
#if FTLC_CUDA
#include "../cuda/tools/embed.h"
#else
#include "embed.h"
#endif

namespace {

namespace fs = std::filesystem;
using std::string, std::string_view;

[[noreturn]] void die(const string& message) {
    std::fprintf(stderr, "mkembed: %s\n", message.c_str());
    std::exit(1);
}

void write_if_changed(const fs::path& path, const string& text) {
    std::error_code error;
    if (fs::is_regular_file(path, error) && Embed::read(path) == text) return;
    fs::path tmp = path.string() + ".tmp";
    std::ofstream(tmp, std::ios::binary) << text;
    fs::rename(tmp, path, error);
    if (error) die("cannot write " + path.string());
}

}

int main(int argc, char** argv) {
    try {
        std::vector<const char*> args;
        std::vector<fs::path> plugin_runtime;
        std::string runtime_order = "order.txt";
        bool compress = false;
        for (int i = 1; i < argc; ++i) {
            if (string_view(argv[i]) == "--compress-embedded") compress = true;
            else if (string_view(argv[i]) == "--plugin-runtime") {
                if (++i >= argc) die("--plugin-runtime needs a file");
                plugin_runtime.emplace_back(argv[i]);
            } else if (string_view(argv[i]) == "--runtime-order") {
                if (++i >= argc) die("--runtime-order needs a file");
                runtime_order = argv[i];
            } else args.push_back(argv[i]);
        }
        if (args.size() == 3 && string_view(args[0]) == "--rtmemo") {
            fs::create_directories(args[2]);
            string summary;
            write_if_changed(fs::path(args[2]) / "rtmemo.inc", Embed::rtmemo(args[1], &summary));
            std::printf("rtmemo: %s\n", summary.c_str());
            return 0;
        }
#if FTLC_CUDA
        if (args.size() == 4 && string_view(args[0]) == "--cuda") {
            std::vector<char*> cuda_argv;
            cuda_argv.reserve(args.size() + 1);
            cuda_argv.push_back(const_cast<char*>("mkembed"));
            for (const char* a : args) cuda_argv.push_back(const_cast<char*>(a));
            return Embed::cuda_image_files(cuda_argv.data(), write_if_changed);
        }
        if (args.size() < 2 || args.size() > 3)
            die("usage: mkembed [--compress-embedded] [--plugin-runtime FILE]... [--runtime-order FILE] SRC GEN [ARCH-OS] | mkembed --rtmemo RECORDS GEN | mkembed --cuda LOW HIGH GEN");
#else
        if (args.size() < 2 || args.size() > 3)
            die("usage: mkembed [--compress-embedded] [--plugin-runtime FILE]... [--runtime-order FILE] SRC GEN [ARCH-OS] | mkembed --rtmemo RECORDS GEN");
#endif
        fs::path src = args[0], gen = args[1];
        fs::create_directories(gen);
#if FTLC_CUDA
        const fs::path rt = Embed::cuda_rt(src, gen);
        write_if_changed(gen / "runtime_embed.cpp", Embed::runtime_embed(rt, "x64-linux", compress, plugin_runtime, runtime_order));
        write_if_changed(gen / "own_files_embed.cpp", Embed::own_files(rt, {}));
        Embed::cuda_files(src, gen, write_if_changed);
#else
        write_if_changed(gen / "runtime_embed.cpp",
                         Embed::runtime_embed(src / "rt", args.size() == 3 ? args[2] : "x64-linux", compress, plugin_runtime, runtime_order));
#endif
        std::vector<fs::path> files;
        for (const auto& entry : fs::recursive_directory_iterator(src))
            if (entry.is_regular_file() && !entry.path().filename().string().contains(".extracted"))
                files.push_back(entry.path().lexically_relative(src));
        std::sort(files.begin(), files.end());
        string lines;
        for (const fs::path& file : files) lines += file.string() + '\0' + Ftl::sha256_hex(Embed::read(src / file)) + '\n';
        for (const fs::path& file : plugin_runtime)
            lines += "plugin-runtime:" + file.string() + '\0' + Ftl::sha256_hex(Embed::read(file)) + '\n';
        lines += "runtime-order:" + runtime_order + '\n';
#if FTLC_CUDA
        lines += "FTLC_CUDA\n";
#endif
        write_if_changed(gen / "ftlc_src_digest.h", "#define FTLC_SRC_DIGEST \"" + Ftl::sha256_hex(lines) + "\"\n");
    } catch (const std::exception& e) {
        die(e.what());
    }
}
