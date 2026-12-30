// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant
//
// In-process C ABI around the compiler core. Included by src/unity.cpp after
// driver/main.cpp so it can reuse the existing option parser and compile path.

#include "../../include/lzcc/compile.h"

namespace {

#if defined(__wasi__)
#  define LZCC_API_EXPORT(name) __attribute__((export_name(name)))
#else
#  define LZCC_API_EXPORT(name)
#endif

void api_text_sink(StringView text, void* user) {
    auto* callback = static_cast<const lzcc_compile_callbacks*>(user);
    if (callback && callback->diagnostic)
        callback->diagnostic(text.data(), static_cast<size_t>(text.size()), callback->user);
    else
        std::fwrite(text.data(), 1, text.size(), stderr);
}

void api_output_sink(StringView text, void* user) {
    auto* callback = static_cast<const lzcc_compile_callbacks*>(user);
    if (callback && callback->output)
        callback->output(text.data(), static_cast<size_t>(text.size()), callback->user);
    else
        std::fwrite(text.data(), 1, text.size(), stdout);
}

void reset_library_state() {
    using namespace Ftl;
    reset_cell_diagnostics();
    diag_set_text_sinks(nullptr, nullptr, nullptr);
    diag_capture(nullptr);
    front_end_cache_group(false);
    diag_ctx = {};
    diag_all_candidates = false;
    diag_lib_frames = false;
    diag_set_cxx_std(2023);
    set_line_map(nullptr);
    diag_set_line_marks(nullptr);
    diag_set_end_lines(nullptr);
    diag_set_line_order(nullptr);
    diag_set_line_alias(nullptr);
    set_diag_file("<input>");

    release_ast();
    parse_setup = ParseSetup{};
    lex_options = LexOptions{};
    macro_prefix_map.clear();
    unit_base_files.clear();
    runtime_forward_symbols.clear();
    load_deps.clear();
    load_dirs.clear();
    load_unit_dirs.clear();
    Plugin::whole_program = true;
    Plugin::link_warnings = false;
    dropped_members.clear();
    link_want.clear();
    asm_reads.clear();
    asm_invalid_text.clear();
    Track::recorder = nullptr;
    output_copy = nullptr;
    Backend::func_code_cache = nullptr;
    Backend::func_memo = nullptr;
    loop_stats_on = false;

    sanitize = {};
    signed_wrap = false;
    int_conversion_off = false;
    implicit_decl_off = false;
    freestanding = false;
    native_object = false;
    pic = false;
    runtime_object = false;
    external_runtime = false;
    module_object = false;
    allow_cross_tu_virtual = false;
    c_abi = false;
    profiling = false;
    stack_protector = 0;
    dynamic_loading = false;
    rounding_math = false;
    fast_math = {};
    popcnt_insn = false;
    x87_long_double = false;
    c_before_c23 = false;
    c_stdc_version = 202311;
    gnu89_inline = false;
    fcommon = false;
    unit_contracts = nullptr;
    unit_common = nullptr;
    unit_no_char8 = nullptr;
    native_libc = false;
    target_vector_bytes = 16;
    target_isa_bits = target_is_x64 ? 1 : 0;
    target_attr_isa = nullptr;

    lzcc_cli_mode = false;
    cli_display_name.clear();
    main_argc = 0;
    main_argv = nullptr;
}

struct ApiCall {
    int argc;
    char** argv;
    int result;
};

int run_api_call(void* p) {
    ApiCall* call = static_cast<ApiCall*>(p);
    try {
        call->result = main_on_large_stack(call->argc, call->argv);
    } catch (const Ftl::LibraryExit& e) {
        call->result = e.code;
    } catch (const Ftl::CellError&) {
        call->result = 1;
    } catch (...) {
        call->result = 4;
    }
    return call->result;
}

}  // namespace

extern "C" unsigned int LZCC_API_EXPORT("lzcc_compile_abi_version") lzcc_compile_abi_version(void) {
    return LZCC_COMPILE_ABI_VERSION;
}

extern "C" int LZCC_API_EXPORT("lzcc_compile_args") lzcc_compile_args(int argc, const char* const* argv,
                                                                      const lzcc_compile_callbacks* callbacks) {
    if (argc <= 1 || !argv) return 2;
    for (int i = 0; i < argc; ++i)
        if (!argv[i]) return 2;

    reset_library_state();
    Ftl::library_mode = true;
    Ftl::diag_set_text_sinks(api_text_sink, api_output_sink, const_cast<lzcc_compile_callbacks*>(callbacks));

    Vec<String> storage;
    storage.reserve(static_cast<usize>(argc));
    for (int i = 0; i < argc; ++i) {
        // Always use the standalone compiler personality; the lzcc driver
        // needs an external linker and process spawning.
        storage.emplace_back(i == 0 ? StringView("ftlc") : StringView(argv[i]));
    }
    Vec<char*> mutable_argv;
    mutable_argv.reserve(storage.size() + 1);
    for (String& s : storage) mutable_argv.push_back(s.data());
    mutable_argv.push_back(nullptr);

    int old_argc = main_argc;
    char** old_argv = main_argv;
    main_argc = argc;
    main_argv = mutable_argv.data();

    ApiCall call{argc, mutable_argv.data(), 4};
    try {
        Ftl::run_with_large_stack(usize{256} << 20, run_api_call, &call);
    } catch (const Ftl::LibraryExit& e) {
        call.result = e.code;
    } catch (...) {
        call.result = 4;
    }

    main_argc = old_argc;
    main_argv = old_argv;
    Ftl::library_mode = false;
    Ftl::diag_set_text_sinks(nullptr, nullptr, nullptr);
    Ftl::diag_capture(nullptr);
    return call.result;
}
