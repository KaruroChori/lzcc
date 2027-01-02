--!A cross-platform build utility based on Lua
--
-- lzcc build and install script.
--
-- The compiler is a staged unity bootstrap: the host C++ compiler builds a
-- bridge compiler, lzcc builds itself, records the runtime memo, and then
-- rebuilds itself twice to verify that the final binary is reproducible.

set_project("lzcc")

option("lzcc_targets")
    set_default("host")
    set_showmenu(true)
    set_description("Targets to build and install: host, all, or a comma list of GCC triples")
option_end()

option("embed-compression")
    set_default(false)
    set_showmenu(true)
    set_description("Compress embedded runtime sources and library image (smaller binary, slower startup)")
option_end()

option("legacy-math")
    set_default(false)
    set_showmenu(true)
    set_description("Use the legacy pre-0.6.3 math implementation instead of the default 0.6.3 math library")
option_end()

local function helpers(os, io, path, hash, option, try, catch)
    local projectdir = os.projectdir()
    local builddir = "build/xmake"

    local targets = {
        ["x86_64-linux-gnu"] = {
            short = "amd64-linux",
            defines = {"-DFTL_ARCH_X64", "-DFTL_OS_LINUX"},
            unix = true,
            native = true,
        },
        ["x86_64-linux-gnu-cuda"] = {
            short = "amd64-linux-cuda",
            defines = {"-DFTL_ARCH_X64", "-DFTL_OS_LINUX"},
            unix = true,
            cuda = true,
        },
        ["aarch64-linux-gnu"] = {
            short = "arm64-linux",
            defines = {"-DFTL_ARCH_A64", "-DFTL_OS_LINUX"},
            unix = true,
        },
        ["arm64-apple-darwin"] = {
            short = "arm64-macos",
            defines = {"-DFTL_ARCH_A64", "-DFTL_OS_MACOS"},
            unix = true,
        },
        ["x86_64-w64-mingw32"] = {
            short = "amd64-windows",
            defines = {"-DFTL_ARCH_X64", "-DFTL_OS_WINDOWS"},
        },
        ["wasm32-wasi"] = {
            short = "wasm32-wasi",
            defines = {"-DFTL_ARCH_WASM32", "-DFTL_OS_WASI"},
            wasm = true,
        },
        ["wasm64-wasi"] = {
            short = "wasm64-wasi",
            defines = {"-DFTL_ARCH_WASM64", "-DFTL_OS_WASI"},
            wasm = true,
        },
    }
    local target_order = {"x86_64-linux-gnu", "x86_64-linux-gnu-cuda", "aarch64-linux-gnu", "arm64-apple-darwin",
                          "x86_64-w64-mingw32", "wasm32-wasi", "wasm64-wasi"}
    -- Legacy short target names are accepted for now; they will be deprecated shortly.
    local target_aliases = {
        ["amd64-linux"] = "x86_64-linux-gnu",
        ["amd64-linux-cuda"] = "x86_64-linux-gnu-cuda",
        ["arm64-linux"] = "aarch64-linux-gnu",
        ["arm64-macos"] = "arm64-apple-darwin",
        ["amd64-windows"] = "x86_64-w64-mingw32",
        ["x64-linux"] = "x86_64-linux-gnu",
        ["x86_64-linux"] = "x86_64-linux-gnu",
        ["x64-linux-cuda"] = "x86_64-linux-gnu-cuda",
        ["x86_64-linux-cuda"] = "x86_64-linux-gnu-cuda",
        ["a64-linux"] = "aarch64-linux-gnu",
        ["aarch64-linux"] = "aarch64-linux-gnu",
        ["a64-macos"] = "arm64-apple-darwin",
        ["aarch64-apple-darwin"] = "arm64-apple-darwin",
        ["x64-windows"] = "x86_64-w64-mingw32",
        ["wasm32-wasi"] = "wasm32-wasi",
        ["wasm64-wasi"] = "wasm64-wasi",
    }
    local plugin_groups = {
        data = {"data/json.cpp", "data/csv.cpp", "data/toml.cpp"},
        regex = {"regex/re.cpp"},
        omp = {"omp/omp.cpp"},
        git = {"git/git.cpp"},
        interp = {"interp/interp.cpp"},
        layout = {"layout/layout.cpp"},
        sql = {"sql/sql.cpp"},
        si = {"si/si.cpp"},
        soa = {"soa/soa.cpp"},
    }
    local default_plugin_order = {"data", "regex", "omp", "git", "interp", "layout"}

    local function log(message)
        print("[lzcc] " .. message)
    end

    local function fail(message)
        os.raise("[lzcc] " .. message)
    end

    local function absolute(pathname)
        if path.is_absolute(pathname) then
            return pathname
        end
        return path.join(projectdir, pathname)
    end

    local function join_args(...)
        local result = {}
        for _, args in ipairs({...}) do
            for _, value in ipairs(args) do
                result[#result + 1] = value
            end
        end
        return result
    end

    local function host_target()
        local host = os.host()
        local arch = os.arch()
        if host == "linux" then
            if arch == "x86_64" or arch == "x64" then return "x86_64-linux-gnu" end
            if arch == "arm64" or arch == "aarch64" then return "aarch64-linux-gnu" end
        elseif host == "macosx" or host == "macos" then
            if arch == "arm64" or arch == "aarch64" then return "arm64-apple-darwin" end
        elseif host == "windows" then
            if arch == "x86_64" or arch == "x64" then return "x86_64-w64-mingw32" end
        end
        fail("unsupported host: " .. tostring(host) .. "/" .. tostring(arch))
    end

    local function normalize_target(name)
        if name == "host" or name == "" or name == nil then
            return host_target()
        end
        local trimmed = tostring(name):gsub("^%s+", ""):gsub("%s+$", "")
        local canonical = target_aliases[trimmed] or (targets[trimmed] and trimmed)
        if not canonical then
            fail("unknown target '" .. tostring(name) .. "' (expected host or one of " ..
                table.concat(target_order, ", ") .. ")")
        end
        return canonical
    end

    local function config_value(name, default)
        local value = get_config(name)
        if value == nil then
            value = option.get(name)
        end
        if value == nil then
            value = default
        end
        return value
    end

    local function selected_targets()
        local spec = config_value("lzcc_targets", "host")
        local list, seen = {}, {}
        local function add(name)
            local canonical = normalize_target(name)
            if not seen[canonical] then
                seen[canonical] = true
                list[#list + 1] = canonical
            end
        end
        for raw in string.gmatch(tostring(spec), "[^,]+") do
            local name = raw:gsub("^%s+", ""):gsub("%s+$", "")
            if name == "all" then
                for _, triple in ipairs(target_order) do add(triple) end
            elseif name == "host" or name ~= "" then
                add(name)
            end
        end
        if #list == 0 then
            fail("--lzcc_targets is empty (use host, all, or a comma list of target triples)")
        end
        return list
    end

    local function host_is_windows()
        return os.host() == "windows"
    end

    local function ensure_alias(dir, alias_name, target_name)
        local source = path.join(dir, target_name)
        if not os.isfile(source) then return end
        local destination = path.join(dir, alias_name)
        os.tryrm(destination)
        if host_is_windows() then
            os.cp(source, destination)
        else
            os.ln(target_name, destination)
        end
    end

    local function target_is_windows(name)
        return targets[name] and targets[name].windows == true
    end

    local function target_is_wasi(name)
        return targets[name] and targets[name].wasm == true
    end

    local function target_is_unix(name)
        return targets[name] and targets[name].unix == true
    end

    local function selected_plugins()
        local files = {}
        for _, name in ipairs(default_plugin_order) do
            for _, filepath in ipairs(plugin_groups[name]) do
                files[#files + 1] = filepath
            end
        end
        return files
    end

    local function plugin_manifest_path()
        return absolute(builddir .. "/gen/ftlc_plugins.inc")
    end

    local function write_plugin_manifest(files)
        local pathname = plugin_manifest_path()
        os.mkdir(absolute(builddir .. "/gen"))
        local lines = {}
        for _, filepath in ipairs(files) do
            lines[#lines + 1] = '#include "' .. filepath .. '"'
        end
        io.writefile(pathname, table.concat(lines, "\n") .. "\n")
        return pathname
    end

    local function plugin_flags(files)
        write_plugin_manifest(files)
        return {"-DFTLC_PLUGINS", "-I" .. builddir .. "/gen", "-Iplugins"}
    end

    local function plugin_description(files)
        return table.concat(files, ",")
    end

    local function plugin_runtime_files(files)
        local seen = {}
        local result = {}
        for _, filepath in ipairs(files) do
            local dir = path.directory(filepath)
            local candidate = dir and dir ~= "" and (dir .. "/runtime.c") or "runtime.c"
            local full = "plugins/" .. candidate
            if not seen[full] and os.isfile(absolute(full)) then
                seen[full] = true
                result[#result + 1] = full
            end
        end
        table.sort(result)
        return result
    end

    local function plugin_runtime_flags(files)
        local flags = {}
        for _, filepath in ipairs(plugin_runtime_files(files)) do
            flags[#flags + 1] = "--plugin-runtime"
            flags[#flags + 1] = filepath
        end
        return flags
    end

    local function target_artifact(triple, host)
        if triple == host then
            return builddir .. "/lzcc"
        end
        return builddir .. "/targets/" .. triple .. "/lzcc"
    end

    local function add_file_hash(parts, seen, filepath)
        if seen[filepath] or not os.isfile(absolute(filepath)) then
            return
        end
        seen[filepath] = true
        parts[#parts + 1] = filepath .. ":" .. hash.sha256(absolute(filepath))
    end

    local function tree_signature(patterns, extra)
        local files = {}
        for _, pattern in ipairs(patterns) do
            local matched = os.files(pattern)
            if matched then
                for _, filepath in ipairs(matched) do
                    if os.isfile(absolute(filepath)) then
                        files[#files + 1] = filepath
                    end
                end
            end
        end
        table.sort(files)

        local parts = {extra or ""}
        local seen = {}
        for _, filepath in ipairs(files) do
            add_file_hash(parts, seen, filepath)
        end
        add_file_hash(parts, seen, "xmake.lua")
        return table.concat(parts, "\n")
    end

    local function host_signature(host_cxx)
        local output, errors = os.iorunv(host_cxx, {"--version"})
        local version = output and tostring(output) or tostring(errors or "")
        return "host=" .. tostring(host_cxx) .. "\n" .. version
    end

    local function current_memo()
        return "-DFTLC_RTMEMO_IMAGE=" .. hash.sha256(absolute(builddir .. "/gen/rtmemo.inc"))
    end

    local function build_host_stage(target, host_cxx, host, files)
        local stamp = absolute(builddir .. "/main.stamp")
        local plugin_desc = plugin_description(files)
        local compress = config_value("embed-compression", false)
        local embed_flags = compress and {"--compress-embedded"} or {}
        local legacy_math = config_value("legacy-math", false)
        local order_flags = legacy_math and {"--runtime-order", "order-legacy-math.txt"} or {}
        local signature = tree_signature({"src/**", "plugins/**"},
            host_signature(host_cxx) .. "\nhost=" .. host .. "\nplugins=" .. plugin_desc ..
            "\nembed-compression=" .. tostring(compress) .. "\nlegacy-math=" .. tostring(legacy_math))
        local stage2 = absolute(builddir .. "/stage2")
        local expected = {
            stage2,
            absolute(builddir .. "/gen/rtmemo.inc"),
            absolute(builddir .. "/lzcc")
        }
        local fresh = os.isfile(stamp) and io.readfile(stamp) == signature
        if fresh then
            for _, filepath in ipairs(expected) do
                if not os.isfile(filepath) then
                    fresh = false
                    break
                end
            end
        end
        if fresh and not target:is_rebuilt() and not option.get("rebuild") then
            ensure_alias(absolute(builddir), "ftl-lzcc", "lzcc")
            log("host compiler is up to date")
            return
        end

        local top = projectdir
        local mkembed = absolute(builddir .. "/mkembed")
        local mkimage = absolute(builddir .. "/mkimage")
        local stage0 = absolute(builddir .. "/stage0")
        local stage1 = absolute(builddir .. "/stage1")
        local stage3 = absolute(builddir .. "/stage3")
        local rtmemo_dir = absolute(builddir .. "/rtmemo")

        local function find_seed()
            local candidates = {}
            local env_lzcc = os.getenv("LZCC")
            local env_ftlc = os.getenv("FTLC")
            if env_lzcc and env_lzcc ~= "" then candidates[#candidates + 1] = absolute(env_lzcc) end
            if env_ftlc and env_ftlc ~= "" then candidates[#candidates + 1] = absolute(env_ftlc) end
            candidates[#candidates + 1] = stage2
            candidates[#candidates + 1] = absolute(builddir .. "/lzcc")
            candidates[#candidates + 1] = stage1
            for _, candidate in ipairs(candidates) do
                if os.isfile(candidate) then
                    return candidate
                end
            end
            return nil
        end

        os.mkdir(absolute(builddir .. "/gen"))

        local seed = find_seed()
        local base_flags = {
            "-std=c++23", "-O3", "-Wall", "-Wextra", "-Wno-unused-parameter",
            "-Isrc", "-I" .. builddir .. "/gen"
        }
        local pflags = plugin_flags(files)
        local runtime_flags = plugin_runtime_flags(files)

        if seed then
            log("building mkembed and mkimage with " .. seed)
            os.execv(seed, {
                "--driver=ftlc", "-std=c++23", "-O3", "src/tools/mkembed.cpp", "-o", mkembed
            }, {curdir = top})
        else
            log("building mkembed and mkimage with " .. tostring(host_cxx))
            os.execv(host_cxx, {
                "-std=c++23", "-O3", "src/tools/mkembed.cpp", "-o", mkembed
            }, {curdir = top})
        end
        os.execv(mkembed, join_args(embed_flags, runtime_flags, order_flags, {"src", builddir .. "/gen"}), {curdir = top})

        if seed then
            os.execv(seed, {
                "--driver=ftlc", "-std=c++23", "-O3", "-Isrc", "-I" .. builddir .. "/gen",
                "src/tools/mkimage.cpp", "-o", mkimage
            }, {curdir = top})
        else
            os.execv(host_cxx, {
                "-std=c++23", "-O3", "-Isrc", "-I" .. builddir .. "/gen",
                "src/tools/mkimage.cpp", "-o", mkimage
            }, {curdir = top})
        end
        os.execv(mkimage, join_args(embed_flags, {
            builddir .. "/gen/libimage.bin", builddir .. "/gen/libimage_embed.cpp"
        }), {curdir = top})

        log("building self-hosted compiler (stage1)")
        local self_hosted = false
        if seed then
            log("using seed compiler " .. seed)
            try {
                function ()
                    os.execv(seed, join_args({"--driver=ftlc"}, base_flags, pflags,
                        {"src/unity.cpp", "-static", "-o", stage1}), {curdir = top})
                    self_hosted = true
                end,
                catch {
                    function (errors)
                        self_hosted = false
                    end
                }
            }
        end
        if not self_hosted then
            log("building bridge compiler (stage0) with " .. tostring(host_cxx))
            local static_ok = false
            try {
                function ()
                    os.execv(host_cxx, {
                        "-std=c++23", "-O0", "-w", "-Isrc", "-I" .. builddir .. "/gen",
                        "src/unity.cpp", "-static", "-o", stage0
                    }, {curdir = top})
                    static_ok = true
                end,
                catch {
                    function (errors)
                        static_ok = false
                    end
                }
            }
            if not static_ok then
                log("host compiler cannot link a static stage0; retrying without -static")
                os.execv(host_cxx, {
                    "-std=c++23", "-O0", "-w", "-Isrc", "-I" .. builddir .. "/gen",
                    "src/unity.cpp", "-o", stage0
                }, {curdir = top})
            end
            os.execv(stage0, join_args(base_flags, pflags, {"src/unity.cpp", "-static", "-o", stage1}), {curdir = top})
        end

        log("recording runtime memo from src/tools/train")
        os.tryrm(rtmemo_dir)
        os.mkdir(rtmemo_dir)
        local train = {}
        for _, pattern in ipairs({"src/tools/train/*.c", "src/tools/train/*.cpp"}) do
            local matched = os.files(pattern) or {}
            table.sort(matched)
            for _, filepath in ipairs(matched) do
                train[#train + 1] = filepath
            end
        end
        local n = 0
        for _, filepath in ipairs(train) do
            for _, optimization in ipairs({"-O0", "-O3"}) do
                n = n + 1
                local recorddir = path.join(rtmemo_dir, tostring(n))
                os.mkdir(recorddir)
                os.execv(stage1, {
                    optimization, absolute(filepath), "-o", os.nuldev()
                }, {
                    curdir = rtmemo_dir,
                    envs = {
                        FTLC_RTMEMO_RECORD = recorddir,
                        FTLC_NOCACHE = "1"
                    }
                })
            end
        end
        os.execv(mkembed, {
            "--rtmemo", builddir .. "/rtmemo", builddir .. "/gen"
        }, {curdir = top})

        log("building reproducible compiler (stages 2 and 3)")
        local memo = current_memo()
        local self_flags = join_args(base_flags, pflags, {memo, "src/unity.cpp", "-static"})
        os.execv(stage1, join_args(self_flags, {"-o", stage2}), {curdir = top})
        os.execv(stage2, join_args(self_flags, {"-o", stage3}), {curdir = top})
        if hash.sha256(stage2) ~= hash.sha256(stage3) then
            fail("stage2 and stage3 binaries differ; the compiler build is not reproducible")
        end

        os.tryrm(absolute(builddir .. "/lzcc"))
        os.cp(stage2, absolute(builddir .. "/lzcc"))
        ensure_alias(absolute(builddir), "ftl-lzcc", "lzcc")
        io.writefile(stamp, signature)
        log("built host compiler successfully")
    end

    local function build_cross_target(triple, host, host_cxx, files)
        if triple == host then
            return
        end
        local meta = targets[triple]
        local top = projectdir
        local stage2 = absolute(builddir .. "/stage2")
        if not os.isfile(stage2) then
            fail("missing host stage2 compiler; build the host compiler first")
        end
        local output = absolute(target_artifact(triple, host))
        local tdir = absolute(builddir .. "/targets/" .. triple)
        local gen = tdir .. "/gen"
        local stamp = absolute(tdir .. "/build.stamp")
        local plugin_desc = plugin_description(files)
        local compress = config_value("embed-compression", false)
        local embed_flags = compress and {"--compress-embedded"} or {}
        local legacy_math = config_value("legacy-math", false)
        local order_flags = legacy_math and {"--runtime-order", "order-legacy-math.txt"} or {}
        local signature = tree_signature({"src/**", "plugins/**"},
            host_signature(host_cxx) .. "\ntarget=" .. triple .. "\nplugins=" .. plugin_desc ..
            "\nembed-compression=" .. tostring(compress) .. "\nlegacy-math=" .. tostring(legacy_math))
        local fresh = os.isfile(stamp) and io.readfile(stamp) == signature and os.isfile(output)
        if fresh and not option.get("rebuild") then
            ensure_alias(path.directory(output), "ftl-lzcc", "lzcc")
            log("compiler for " .. triple .. " is up to date")
            return
        end

        log("building compiler targeting " .. triple)
        os.mkdir(tdir)
        os.mkdir(gen)
        local defines = meta.defines
        local pflags = plugin_flags(files)
        local runtime_flags = plugin_runtime_flags(files)
        local flags = {"-std=c++23", "-O3", "-Wall", "-Wextra", "-Wno-unused-parameter"}
        local mkembed = absolute(builddir .. "/mkembed")
        local mkimage = tdir .. "/mkimage"
        os.execv(mkembed, join_args(embed_flags, runtime_flags, order_flags, {"src", gen, meta.short}), {curdir = top})
        os.execv(stage2, join_args(flags, defines, {"-Isrc", "-I" .. gen, "src/tools/mkimage.cpp", "-o", mkimage}),
            {curdir = top})
        os.execv(mkimage, join_args(embed_flags, {gen .. "/libimage.bin", gen .. "/libimage_embed.cpp"}),
            {curdir = top})
        os.execv(stage2, join_args(flags, defines, {"-Isrc", "-I" .. gen}, pflags,
            {"src/unity.cpp", "-static", "-o", output}), {curdir = top})
        ensure_alias(path.directory(output), "ftl-lzcc", "lzcc")
        io.writefile(stamp, signature)
        log("built compiler targeting " .. triple .. " successfully")
    end

    local function build_cuda_target(triple, host, host_cxx, files)
        local meta = targets[triple]
        local top = projectdir
        local stage2 = absolute(builddir .. "/stage2")
        if not os.isfile(stage2) then
            fail("missing host stage2 compiler; build the host compiler first")
        end
        local output = absolute(builddir .. "/targets/" .. triple .. "/lzcc")
        local tdir = absolute(builddir .. "/targets/" .. triple)
        local gen = tdir .. "/gen"
        local stamp = absolute(tdir .. "/build.stamp")
        local plugin_desc = plugin_description(files)
        local legacy_math = config_value("legacy-math", false)
        local order_flags = legacy_math and {"--runtime-order", "order-legacy-math.txt"} or {}
        local signature = tree_signature({"src/**", "plugins/**"},
            host_signature(host_cxx) .. "\ntarget=" .. triple .. "\nplugins=" .. plugin_desc ..
            "\ncuda=1\nlegacy-math=" .. tostring(legacy_math))
        if os.isfile(stamp) and io.readfile(stamp) == signature and os.isfile(output) and not option.get("rebuild") then
            ensure_alias(path.directory(output), "ftl-lzcc", "lzcc")
            log("compiler for " .. triple .. " is up to date")
            return
        end
        log("building CUDA compiler for " .. triple)
        os.mkdir(tdir)
        os.mkdir(gen)
        local cuda_flags = {"-DFTLC_CUDA=1", "-include", "src/cuda/core_includes.h"}
        local flags = {"-std=c++23", "-O3", "-Wall", "-Wextra", "-Wno-unused-parameter"}
        local defines = meta.defines
        local pflags = plugin_flags(files)
        local runtime_flags = plugin_runtime_flags(files)
        local mkembed = tdir .. "/mkembed-cuda"
        local mkimage = tdir .. "/mkimage-cuda"
        os.execv(stage2, join_args({"--driver=ftlc", "-std=c++23", "-O3"}, cuda_flags,
            {"src/tools/mkembed.cpp", "-o", mkembed}), {curdir = top})
        os.execv(mkembed, join_args(runtime_flags, order_flags, {"src", gen}), {curdir = top})
        os.execv(stage2, join_args({"--driver=ftlc", "-std=c++23", "-O3"}, cuda_flags, defines,
            {"-Isrc", "-I" .. gen, "src/tools/mkimage.cpp", "-o", mkimage}), {curdir = top})
        os.execv(mkimage, {gen .. "/libimage.bin", gen .. "/libimage_embed.cpp"}, {curdir = top})
        local cuda_stage1 = tdir .. "/cuda-stage1"
        local cuda_stage1c = tdir .. "/cuda-stage1c"
        os.execv(stage2, join_args({"--driver=ftlc"}, flags, defines, cuda_flags, pflags,
            {"-Isrc", "-I" .. gen, "src/unity.cpp", "-static", "-o", cuda_stage1}), {curdir = top})
        local imgs = {}
        for _, at in ipairs({"0x10000000", "0x20000000"}) do
            local img = tdir .. "/cuda-" .. at
            os.execv(cuda_stage1, join_args({"-std=c++23", "-O3", "-Isrc/cuda/rt/include", "-I" .. gen,
                "--cuda-image=" .. at, "src/cuda/rt/image.cpp", "-o", img}), {curdir = top})
            imgs[#imgs + 1] = img
        end
        os.execv(mkembed, {"--cuda", imgs[1], imgs[2], gen}, {curdir = top})
        os.execv(cuda_stage1, join_args(flags, defines, cuda_flags, {"-DFTLC_CUDA_PREBUILT"}, pflags,
            {"-Isrc", "-I" .. gen, "src/unity.cpp", "-static", "-o", cuda_stage1c}), {curdir = top})
        log("recording CUDA runtime memo")
        local rtmemo = tdir .. "/rtmemo-cuda"
        os.tryrm(rtmemo)
        os.mkdir(rtmemo)
        local train = {}
        for _, pattern in ipairs({"src/tools/train/*.c", "src/tools/train/*.cpp", "src/cuda/train/*.cu"}) do
            local matched = os.files(pattern) or {}
            table.sort(matched)
            for _, filepath in ipairs(matched) do
                train[#train + 1] = filepath
            end
        end
        local n = 0
        for _, filepath in ipairs(train) do
            for _, optimization in ipairs({"-O0", "-O3"}) do
                n = n + 1
                local recorddir = path.join(rtmemo, tostring(n))
                os.mkdir(recorddir)
                os.execv(cuda_stage1c, {optimization, absolute(filepath), "-o", os.nuldev()}, {
                    curdir = rtmemo,
                    envs = {FTLC_RTMEMO_RECORD = recorddir, FTLC_NOCACHE = "1"}
                })
            end
        end
        os.execv(mkembed, {"--rtmemo", rtmemo, gen}, {curdir = top})
        local memo = {"-DFTLC_CUDA_PREBUILT",
            "-DFTLC_RTMEMO_IMAGE=" .. hash.sha256(absolute(gen .. "/rtmemo.inc"))}
        local cuda_stage2 = tdir .. "/cuda-stage2"
        local cuda_stage3 = tdir .. "/cuda-stage3"
        local self_flags = join_args(flags, defines, cuda_flags, memo, pflags,
            {"-Isrc", "-I" .. gen, "src/unity.cpp", "-static"})
        os.execv(cuda_stage1, join_args(self_flags, {"-o", cuda_stage2}), {curdir = top})
        os.execv(cuda_stage2, join_args(self_flags, {"-o", cuda_stage3}), {curdir = top})
        if hash.sha256(cuda_stage2) ~= hash.sha256(cuda_stage3) then
            fail("CUDA stage2 and stage3 binaries differ; the compiler build is not reproducible")
        end
        os.tryrm(output)
        os.cp(cuda_stage2, output)
        ensure_alias(path.directory(output), "ftl-lzcc", "lzcc")
        io.writefile(stamp, signature)
        log("built CUDA compiler successfully")
    end

    local function cross_cxx(triple, host, host_cxx)
        if triple == host then
            return host_cxx
        end
        local key = "LZCC_CROSS_CXX_" .. tostring(triple):gsub("[^%w]", "_"):upper()
        local value = os.getenv(key)
        if value and value ~= "" then
            return value
        end
        return nil
    end

    local function build_libraries(triple, host, host_cxx, files)
        local meta = targets[triple]
        if not meta or not meta.native then
            log("runtime libraries are not supported for " .. triple .. "; installing compiler and headers only")
            return
        end
        local top = projectdir
        local libdir = absolute(builddir .. "/lib/" .. triple)
        local runtime_obj = libdir .. "/libftlc.o"
        local runtime_pic = libdir .. "/libftlc-pic.o"
        local libftlc = libdir .. "/libftlc.so"
        local libftlc_a = libdir .. "/libftlc.a"
        local liblzcc = libdir .. "/liblzcc.so"
        local liblzcc_a = libdir .. "/liblzcc.a"
        local lib_obj = libdir .. "/lzcc-lib.o"
        local stamp = libdir .. "/libraries.stamp"
        local shared_cxx = cross_cxx(triple, host, host_cxx)
        local want_shared = shared_cxx ~= nil
        local want_lzcc = triple == host
        local plugin_desc = plugin_description(files)
        local legacy_math = config_value("legacy-math", false)
        local signature = tree_signature({"src/**", "plugins/**"},
            host_signature(host_cxx) .. "\ntriple=" .. triple .. "\nhost=" .. host ..
            "\nshared=" .. tostring(want_shared) .. "\nplugins=" .. plugin_desc ..
            "\nlegacy-math=" .. tostring(legacy_math))
        local expected = {runtime_obj, runtime_pic, libftlc_a}
        if want_shared then expected[#expected + 1] = libftlc end
        if want_lzcc then
            expected[#expected + 1] = lib_obj
            expected[#expected + 1] = liblzcc
            expected[#expected + 1] = liblzcc_a
        end
        local fresh = os.isfile(stamp) and io.readfile(stamp) == signature
        if fresh then
            for _, pathname in ipairs(expected) do
                if not os.isfile(pathname) then
                    fresh = false
                    break
                end
            end
        end
        if fresh and not option.get("rebuild") then
            log("runtime libraries for " .. triple .. " are up to date")
            return
        end
        local compiler = absolute(target_artifact(triple, host))
        if not os.isfile(compiler) then
            fail("missing compiler " .. compiler .. "; run `xmake build` before building libraries")
        end
        os.mkdir(absolute(builddir .. "/lib"))
        os.mkdir(libdir)
        local ar = os.getenv("AR")
        if not ar or ar == "" then ar = "ar" end
        log("building runtime libraries for " .. triple)
        os.execv(compiler, {"--driver=ftlc", "--runtime-object", "-o", runtime_obj}, {curdir = top})
        os.execv(compiler, {"--driver=ftlc", "-fPIC", "--runtime-object", "-o", runtime_pic}, {curdir = top})
        os.execv(ar, {"rcs", libftlc_a, runtime_obj}, {curdir = top})
        if want_shared then
            log("building shared runtime " .. libftlc)
            os.execv(shared_cxx, {
                "-shared", "-Wl,-soname,libftlc.so", "-o", libftlc, runtime_pic,
                "-lm", "-lpthread", "-ldl"
            }, {curdir = top})
        else
            log("shared runtime for cross target " .. triple ..
                " is skipped (set LZCC_CROSS_CXX_" .. tostring(triple):gsub("[^%w]", "_"):upper() ..
                " to a target linker driver to build it)")
        end
        if want_lzcc then
            local stage2 = absolute(builddir .. "/stage2")
            local pflags = plugin_flags(files)
            log("building compiler libraries for " .. triple)
            os.execv(stage2, join_args({"-std=c++23", "-O2", "-fPIC", "-DLZCC_LIBRARY",
                "-Isrc", "-I" .. builddir .. "/gen"}, pflags,
                {"--module-object", "--allow-cross-tu-virtual", "-o", lib_obj, "src/unity.cpp"}), {curdir = top})
            os.execv(ar, {"rcs", liblzcc_a, lib_obj}, {curdir = top})
            os.execv(host_cxx, {"-shared", "-o", liblzcc, lib_obj, "-L" .. libdir, "-lftlc",
                "-Wl,-rpath,$ORIGIN", "-ldl", "-lm", "-lpthread"}, {curdir = top})
        end
        io.writefile(stamp, signature)
        log("built runtime libraries for " .. triple .. " successfully")
    end

    local function install_file(source, destination)
        os.mkdir(path.directory(destination))
        os.tryrm(destination)
        os.cp(source, destination)
    end

    local function install_alias(bindir, alias_name, target_name)
        local destination = path.join(bindir, alias_name)
        os.tryrm(destination)
        if host_is_windows() then
            os.cp(path.join(bindir, target_name), destination)
        else
            os.ln(target_name, destination)
        end
    end

    local function install_hardlink_or_copy(bindir, alias_name, target_name)
        local source = path.join(bindir, target_name)
        local destination = path.join(bindir, alias_name)
        os.tryrm(destination)
        if host_is_windows() then
            os.cp(source, destination)
        else
            os.execv("ln", {"-f", source, destination})
        end
    end

    local function install_tool(target, triple, host, source)
        local bindir = target:installdir("bin")
        os.mkdir(bindir)
        local ext = host_is_windows() and ".exe" or ""
        local ftl_name = triple .. "-ftl-lzcc" .. ext
        if triple == host then
            local lzcc_name = triple .. "-lzcc" .. ext
            local destination = path.join(bindir, lzcc_name)
            install_file(source, destination)
            install_hardlink_or_copy(bindir, ftl_name, lzcc_name)
            log("installed " .. destination)
        else
            local destination = path.join(bindir, ftl_name)
            install_file(source, destination)
            log("installed " .. destination)
        end
    end

    local function install_tree(source_dir, dest_dir, pattern)
        local files = os.files(path.join(source_dir, pattern)) or {}
        table.sort(files)
        if #files == 0 then
            fail("no files matching " .. source_dir .. "/" .. pattern)
        end
        os.mkdir(dest_dir)
        for _, filepath in ipairs(files) do
            if os.isfile(filepath) then
                local name = path.filename(filepath)
                install_file(filepath, path.join(dest_dir, name))
            end
        end
    end

    local function install_all(target)
        local host = host_target()
        local list = selected_targets()
        for _, triple in ipairs(list) do
            local source = absolute(target_artifact(triple, host))
            if not os.isfile(source) then
                fail("missing " .. source .. "; run `xmake build` before `xmake install`")
            end
            install_tool(target, triple, host, source)
        end

        local host_selected = false
        for _, triple in ipairs(list) do
            if triple == host then host_selected = true end
        end
        local bindir = target:installdir("bin")
        local ext = host_is_windows() and ".exe" or ""
        if host_selected then
            local lzcc_name = host .. "-lzcc" .. ext
            local ftl_name = host .. "-ftl-lzcc" .. ext
            install_alias(bindir, "lzcc" .. ext, lzcc_name)
            install_alias(bindir, "ftl-lzcc" .. ext, ftl_name)
        elseif #list == 1 then
            local triple = list[1]
            local target_name = triple .. "-ftl-lzcc" .. ext
            install_alias(bindir, "lzcc" .. ext, target_name)
            install_alias(bindir, "ftl-lzcc" .. ext, target_name)
        end

        local include_dir = target:installdir("include")
        install_tree("include/lzcc", path.join(include_dir, "lzcc"), "*.h*")

        for _, triple in ipairs(list) do
            if targets[triple] and targets[triple].native then
                local src_dir = absolute(builddir .. "/lib/" .. triple)
                if not os.isfile(path.join(src_dir, "libftlc.o")) or not os.isfile(path.join(src_dir, "libftlc.a")) then
                    fail("missing runtime libraries for " .. triple .. "; run `xmake build` before `xmake install`")
                end
                local libdir = path.join(target:installdir("lib"), triple)
                for _, lib in ipairs({"libftlc.so", "libftlc.a", "libftlc.o", "libftlc-pic.o",
                                      "liblzcc.so", "liblzcc.a", "lzcc-lib.o"}) do
                    local pathname = path.join(src_dir, lib)
                    if os.isfile(pathname) then
                        install_file(pathname, path.join(libdir, lib))
                        log("installed " .. path.join(libdir, lib))
                    end
                end
            end
        end

        if host_selected and target_is_unix(host) then
            local share_dir = path.join(target:installdir("share"), "lzcc")
            for _, filepath in ipairs({"tools/daemon/lzccd.service", "tools/daemon/lzccd.plist",
                                       "tools/daemon/lzcc-daemon-setup.sh"}) do
                local source_file = absolute(filepath)
                if not os.isfile(source_file) then
                    fail("missing " .. source_file)
                end
                local destination = path.join(share_dir, path.filename(filepath))
                install_file(source_file, destination)
                if path.filename(filepath) == "lzcc-daemon-setup.sh" then
                    local bin_destination = path.join(target:installdir("bin"), "lzcc-daemon-setup")
                    install_file(source_file, bin_destination)
                    if os.host() ~= "windows" then
                        os.execv("chmod", {"755", bin_destination})
                    end
                    log("installed " .. bin_destination)
                end
            end
        end
    end

    return {
        build_main = function(target)
            local host_cxx = target:tool("cxx")
            local host = host_target()
            local list = selected_targets()
            local files = selected_plugins()
            if files then
                write_plugin_manifest(files)
            end
            build_host_stage(target, host_cxx, host, files)
            for _, triple in ipairs(list) do
                if triple ~= host then
                    if targets[triple] and targets[triple].cuda then
                        build_cuda_target(triple, host, host_cxx, files)
                    else
                        build_cross_target(triple, host, host_cxx, files)
                    end
                end
            end
            for _, triple in ipairs(list) do
                if not (targets[triple] and targets[triple].cuda) then
                    build_libraries(triple, host, host_cxx, files)
                end
            end
        end,
        install_all = install_all
    }
end

target("lzcc")
    set_kind("phony")
    on_build(function (target)
        import("core.base.option")
        helpers(os, io, path, hash, option, try, catch).build_main(target)
    end)
    on_clean(function (target)
        os.tryrm(path.join(os.projectdir(), "build/xmake"))
    end)
    on_install(function (target)
        import("core.base.option")
        helpers(os, io, path, hash, option, try, catch).install_all(target)
    end)
