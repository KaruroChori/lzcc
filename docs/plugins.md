> [!NOTE]  
> This document is most surely correct but LLM written slop. It will be made readable by humans soon TM

# Plugins

A plugin adds to the language. It runs inside the compiler while your program builds: it reads a data file,
a SQL schema or a pattern and turns it into C++ that the compiler checks against your types. Its errors are
FTLC errors, at the line and column of the file they are about. It costs nothing at run time.

Use one where a program would otherwise parse, interpret or look something up at run time: the work moves into
the build, and what is left goes through the same optimizer as the rest of your code. A plugin can add a literal
(``re`[a-z]+` ``), load a file as typed constants (`__load("config.toml")`), import a file as code
(`__import("schema.sql")`) or act on an attribute (`[[soa::layout]]`).

`plugins/` has data (JSON, CSV, TOML), regex, omp, git, interp, layout, sql, si, and soa. Every standard build
includes the default plugin set: data, regex, omp, git, interp, and layout. Custom builds can change the manifest
as described below. Plugins are experimental: how they are written may change between releases.

## Build a compiler with plugins

With an installed `ftl-lzcc`:

```sh
sh plugins/build.sh
```

It writes `ftl-lzcc-plugins` in the top directory of this repository and lists the plugins in it. `ftl-lzcc-plugins`
is used like `ftl-lzcc`, and is as fast; it can also be copied or symlinked as `lzcc` to use plugin options
(`--plugins`, `--plugin-trace`, `--plugin-out`, `--emit-vscode`) through the driver. The first run builds it twice: the first build records the precompiled
runtime code that the second one carries, as in [build from source](build.md). Set `FTLC` to build with an
`ftl-lzcc` that is not on the `PATH`.

Building with xmake installs `lzcc`/`ftl-lzcc` with the default plugins compiled in. See
[build from source](build.md#with-xmake).

For the manual plugin build, `plugins/ftlc_plugins.inc` lists the plugins to build in. It is written with the
default set (json, csv, toml, re, omp, git, layout, interp) when missing: leave some out, or add your own, and
rebuild.

### Plugin runtime code

A plugin that needs C-compatible runtime support (for example OpenMP's thread pool) places it in
`runtime.c` beside its plugin sources, such as `plugins/omp/runtime.c`. When any source from that directory is
selected in `plugins/ftlc_plugins.inc`, the build passes `--plugin-runtime plugins/<group>/runtime.c` to
`mkembed`, which appends it to the embedded runtime source once. The plugin's `.support` text should then contain
only the declarations and types needed by generated code and headers; `.include` or `support_headers` can provide
the headers. A compiler built without that plugin does not carry its runtime code.

## data: JSON, CSV and TOML

`__load("file")` fills a variable from a data file while compiling. The file is found like `#include "file"`
and checked against the variable's type. The result is constant data, usable in `constexpr` code.

```cpp
struct Limits { int max_items; };
struct Config { std::string_view name; int port; Limits limits; };
constexpr Config config = __load("example.toml");
static_assert(config.port == 8080);
```

Keys fill fields of the same name; a key without a field of that name is an error. Arrays fill `T[]`,
`std::array` or `std::span`; a missing key or `null` fills a `std::optional`; `auto` takes the type from the
file. In a header, write `inline constexpr`, or each `.cpp` file gets its own copy. JSON follows RFC 8259 strictly, CSV RFC 4180 (a first row of field names is a
header; lines end with LF or CRLF; blank lines are skipped), TOML 1.0. Run the example:
`./ftl-lzcc-plugins plugins/data/example.cpp -o example && ./example`

## sql: tables as structs

`__import("schema.sql")` turns each `CREATE TABLE` into a struct with one field per column, typed by SQLite's
rules: `INTEGER` is `long long`, `TEXT` is `std::string`, `REAL` is `double`, `BLOB` is
`std::vector<unsigned char>`. Some types go by their name instead: `BOOLEAN` is `bool`; `DATE`, `DATETIME`,
`TIMESTAMP`, `JSON` and `UUID` are `std::string`; `NUMERIC` and `DECIMAL` are `double`. A column that can be NULL
is a `std::optional`; a primary key counts as NOT NULL. `sql_create` holds the statement. The structs are plain
data; the plugin does not connect to a database.

```cpp
__import("example.sql");  // CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT NOT NULL, email TEXT);
users u{1, "Ada", std::nullopt};
```

The output of `sqlite3`'s `.schema` and `.dump` can be imported as it is: views, triggers, indexes, other
statements and SQLite's own `sqlite_` tables are skipped. Run the example:
`./ftl-lzcc-plugins plugins/sql/example.cpp -o example && ./example`

## regex: patterns compiled while building

``re`pattern` `` becomes a matcher at compile time, and a bad pattern is a build error. The syntax is
ECMAScript's, on bytes, without backreferences, lookaround or `\b`. One search takes time linear in the
text. `find_all` and `count` run one search per match, so a pattern such as `a.*b|a` can take time that grows
with the square of a long line.

```cpp
bool ok = re`\d+(\.\d+)?`.match("3.14");
for (re::Found f : re`[a-z]+`.find_all(text)) n += f.text.size();  // also search, count, match_groups
```

Run the example: `./ftl-lzcc-plugins plugins/regex/example.cpp -o example && ./example`

## OpenMP (`omp`)

`plugins/omp/omp.cpp` implements a practical CPU OpenMP subset for C and C++: `parallel for`, `parallel`
regions, worksharing `for` and `sections`/`section`, `simd` (accepted as a hint), `barrier`, `flush`,
`critical` (with named locks), `atomic`, `single`, `master`, and `ordered`. It uses a persistent pthread-based
team with a serial fallback when only one thread is available (including WASI), and does not offload to GPUs.

```c
long long sum = 0;
#pragma omp parallel for schedule(static) reduction(+:sum)
for (int i = 0; i < 100000; ++i) sum += i;

#pragma omp parallel num_threads(4)
{
    #pragma omp single
    printf("team size: %d\n", omp_get_num_threads());
    #pragma omp for schedule(dynamic, 64)
    for (int i = 0; i < 10000; ++i) {
        #pragma omp atomic
        total += i;
    }
}
```

Supported clauses are `num_threads`, `if`, `schedule(static|dynamic|guided|auto|runtime[, chunk])`,
`reduction(op: var, ...)` on `parallel for` (`+`, `-`, `*`, `&`, `|`, `^`, `&&`, `||`, `min`, `max`),
`default(shared)`, `nowait`, `private`, `firstprivate`, `lastprivate`, `linear`, `copyprivate`,
`collapse(n)` on canonical nested loops with independent bounds, and `ordered` on loops. Canonical loops declare an integer loop variable in the `for` initializer, use `<`, `<=`, `>`, or
`>=`, and increment it with `++`, `--`, `+=`, or `-=`. `<omp.h>` provides basic runtime queries and lock
operations; `OMP_NUM_THREADS`, `OMP_THREAD_LIMIT`, and `OMP_SCHEDULE` are read. With the `lzcc` driver,
`-fopenmp` is accepted by plugin-enabled builds and defines `_OPENMP`.

This is not full OpenMP: tasking, custom reductions, `copyin`/`threadprivate`, array sections, nested parallel teams,
and `target`/GPU offload are not implemented; unsupported directives or clauses are errors instead of
silently serial code. Parallel loop bodies must not `break` out of the loop or `return` from the enclosing
function. Run the examples:
`./ftl-lzcc-plugins -fopenmp plugins/omp/example.cpp -o example && ./example` and
`./ftl-lzcc-plugins -fopenmp plugins/omp/example.c -o example-c && ./example-c`

## Pragmas: `#pragma` and `_Pragma` hooks

A plugin can claim pragma names with `.pragmas` and handle them with `.pragma`. The compiler calls the hook
for both `#pragma name ...` and `_Pragma("name ...")`, including `_Pragma` produced by a macro. The pragma text
is the logical line after line splicing and comment removal, so a pragma continued with `\` arrives as one
piece; `pos` points at the pragma name.

```cpp
#include "plugin/plugin.h"
void my_pragma(const Ftl::Plugin::PragmaIn& in, Ftl::Plugin::Out& out) {
    if (in.text == "answer") out.code("inline constexpr int my_answer = 42;", 0);
}
FTLC_PLUGIN({.name = "my", .pragmas = {"my"}, .pragma = my_pragma});
```

Use it as `#pragma my answer` or `_Pragma("my answer")`. `PragmaIn` has:
- `name`: the matched pragma name (for example `"my"`);
- `full`: the whole logical pragma text after `#pragma` (for example `"my answer"`);
- `text`: the rest after `name` with surrounding whitespace trimmed;
- `pos`: the location of the pragma name.

`Out::code` and `Out::string` emit C++ at the pragma's place; `Out::source(at, end)` slices `in.full` back into
code. Diagnostics are reported at the pragma (`out.error(0, "...")`), plugin support code and
`support_headers` work as for other hooks, and `--plugin-trace` prints what each pragma produced. The emitted
code is not preprocessed again; emit declarations or statements, not preprocessor directives.

A pragma that applies to the statement after it can use `.statement_pragmas = {"omp"}` together with
`.statement_pragma`. Its handler receives a `StatementPragmaIn` (the same `name`, `text`, `full`, and `pos`
fields, plus `statement`: the following statement's preprocessed source, and `cxx`) and its output replaces
the pragma and that statement. Set `out.keep_statement` to emit code before the unchanged statement, as
`barrier` and `flush` do. Nested statement pragmas are expanded inside-out before the outer handler runs.

## Include prefixes

A plugin can claim include prefixes with `.include_prefixes` and handle them with `.include`. The compiler sends any
`#include` whose name starts with a claimed prefix to that handler instead of searching the filesystem. This lets an
extension implement virtual headers, package managers or remote checkouts without adding dependencies to the core
compiler.

```cpp
#include "plugin/plugin.h"
void my_include(const Ftl::Plugin::IncludeIn& in, Ftl::Plugin::IncludeOut& out) {
    if (in.name == "my:answer") {
        out.path = "/path/to/materialized/answer.h";
        out.dirs.push_back("/path/to/materialized/include");  // optional extra search directories
    } else {
        out.error(0, "unknown my: include");
    }
}
FTLC_PLUGIN({.name = "my", .include_prefixes = {"my:"}, .include = my_include});
```

`IncludeIn` has the full `name`, matched `prefix`, `from_dir` (the including file's directory when known), and
`angle` (whether `<...>` was used). On success set `path` to an existing file and optionally append directories that
should be searched for nested includes; on failure report an error through `out.error`. Prefixes owned by two plugins
are rejected when the compiler starts.

The bundled `git` plugin uses this hook for `#include <git:repository@ref#path>`; see
[Git includes](fork.md#git-includes).
## si: units in the type

``si`9.81 m/s^2` `` is a quantity: a `double` in SI base units whose type holds the unit, so adding meters to
seconds or passing a speed where a length is expected is a build error. `*` and `/` combine units
(`si::Length / si::Time` is `si::Velocity`); a quantity without units, such as meters over meters, is a plain
`double`. ``${x}`` puts a value in: ``si`${grams} g` ``. A literal without a number is one of its unit, which
`in` converts to.

```cpp
si::Velocity v = si`${km} km` / si`2 h`;
double kmh = v.in(si`km/h`);
auto bad = si`3 km` + si`2 s`;  // error: units do not match: length (m) and time (s)
```

Units: m, g, s, A, K, mol, Hz, N, Pa, J, W, C, V, F, ohm, H, T, Wh, eV, L, bar, t, and with SI prefixes from
`p` to `T` (`u` or `µ` for micro); min, h, day, in, ft, mi, nmi, kn, lb, psi, atm and rad take no prefix. A unit is
written as in `kg*m/s^2`, `kg m s^-2`, `J/(mol K)` or `m2`. `si::Length`, `si::Mass`, `si::Energy` and other aliases
name common units. Run the example: `./ftl-lzcc-plugins plugins/si/example.cpp -o example && ./example`

## soa: a struct stored as one array per field

`[[soa::layout]]` on a struct gives it `soa::Vector<T>`, a vector that keeps each field in an array of its own,
each starting a cache line. A loop that reads two fields of a million rows then reads only those two arrays,
and the compiler can vectorize it.

```cpp
struct [[soa::layout]] Particle { float x, y, vx, vy; int id; };
soa::Vector<Particle> ps;
ps.push_back({0, 0, 1, 2, 7});
for (float& x : ps.x()) x += 1;  // ps.x() is a std::span<float>
ps[0].id = 8;                    // a row reads and writes like the struct
```

`soa::Vector` has `push_back`, `pop_back`, `resize`, `reserve`, `clear`, `size`, `capacity`, `empty`,
`swap_remove` (removes a row in constant time, the last row taking its place) and a `std::span` per field; a
`const` vector gives spans of `const` and rows by value. Fields must be trivially copyable: not a
`std::string` (store an index or a view), a reference, a const field, a bit-field or a C array (use
`std::array`); the struct has no base classes. Run the example:
`./ftl-lzcc-plugins plugins/soa/example.cpp -o example && ./example`

## layout: rules for how a struct lies in memory

The attributes state what a struct's layout must be, and the build fails when it is not, with the order of
fields that would meet the rule.

```cpp
struct [[layout::tight]] Order { double price; long id; int quantity; char side; };  // error: 3 bytes of padding
struct [[layout::fits(64)]] Node { Node* children[5]; unsigned keys[4]; };          // at most 64 bytes
struct alignas(64) Ring {
    alignas(64) [[layout::alone]] std::atomic<long> head;  // no other field on its cache line
    alignas(64) [[layout::alone]] std::atomic<long> tail;
};
struct [[layout::show]] Trade { char side; double price; bool open; };              // only drawn
```

The rules are checked over the whole program, when it links (with `-c`, at the final link). Every struct
with one of these is drawn in `layout.svg`: one row per cache line, a box per field, padding
hatched. Like every file a plugin writes, it goes in `<output>.out/` (`example.out/layout.svg` for
`-o example`), or in the directory `--plugin-out` names. Run the example:
`./ftl-lzcc-plugins plugins/layout/example.cpp -o example && ./example`

## interp: string interpolation (`fmt`)

``fmt`Hello ${name}, ${2 + 2}` `` expands to a `std::format` call at compile time. A template argument selects
another serializer: ``fmt<my_format>`...` ``. Braces inside `${...}` stay ordinary C++ syntax, and nested
interpolations work. Run the example:
`./ftl-lzcc-plugins plugins/interp/example.cpp -o example && ./example`

## Write a plugin

A plugin is one C++ file that includes `plugin/plugin.h` and registers with `FTLC_PLUGIN`. This one turns
``upper`hi` `` into the string `"HI"`:

```cpp
#include "plugin/plugin.h"
void upper(const Ftl::Plugin::LiteralIn& in, Ftl::Plugin::Out& out) {
    std::string s(in.text);
    for (char& c : s) if (c >= 'a' && c <= 'z') c -= 32;
    out.string(s, 0);
}
FTLC_PLUGIN({.name = "upper", .literals = {"upper"}, .literal = upper});
```

Save it as `plugins/upper.cpp`, add `#include "upper.cpp"` to `plugins/ftlc_plugins.inc` and run
`sh plugins/build.sh` again. `--plugins` now lists `upper`, and ``std::puts(upper`hi`);`` prints `HI`.
`./ftl-lzcc-plugins --plugin-trace file.cpp` shows the C++ that plugins write.

A literal's function gets the text between the backticks and writes C++: `out.code(text, at)` adds code,
`out.string(value, at)` a string literal, `out.error(at, "message")` an error. `at` is a byte offset in the
input, so the error shows at that place in the user's file. A tagged literal may carry optional template arguments
(`tag<Args...>`...``); their raw source text is available as `LiteralIn::args`. Instead of `.literals`, `.providers = {".sql"}`
with `.provide` (a `FileIn` with the file's `bytes`, the same `Out`) declares things for `__import`, and
`.loaders = {".json"}` with `.load` (from `plugin/load.h`) reads a format for `__load`, filling a `Doc`: a
tree of values that the compiler fits to the variable's type.

Attributes reach a plugin in two ways. `.derives = {"layout"}` with `.derive` runs on each declaration marked
`[[soa::layout]]`: it gets a `DeriveIn`, the declaration as the compiler sees it (its fields with their names,
types, sizes and offsets), and writes C++ that goes right after it; `out.code_at(text, field.pos)` puts code,
and so its errors, at a field. `.attributes = {"tight", "fits"}` declares marks for the whole-program hooks:
`.check` gets the `Program` (every declaration of every file, after parsing) and reports errors and warnings
with `out.error(pos, "message")` and `out.note(pos, ...)`, and `.emit` gets the same and writes files with
`files.write("layout.svg", bytes)`. `.support` is C++ added once to each file that uses the plugin (`si::Q`,
`soa::Vector`); `.named_use = true` counts `si::...` as a use. `.explain` rewrites the compiler's errors about the
plugin's types in its own words. Plugins that share a function tell themselves apart by
`out.plugin` or `in.plugin`, and `.userdata` holds anything of their own. A function must not throw and may run on
several threads at once.

### Source transforms and companion generation

A plugin can claim attributes with `.transforms = {"name"}` and `.transform`. The hook receives the declaration
view plus its original source spelling and, for functions, the balanced body text:

```cpp
struct TransformIn {
    const Decl& decl;
    const Attr& attr;
    StringView source;  // complete declaration source, including the body
    StringView body;    // function body including braces, when present
};
```

The `Out` pieces are inserted immediately after the marked declaration, like a derive. This is a general
source-aware code-generation hook: a plugin can parse or copy the declaration spelling and emit a companion
function, specialization, trait, or wrapper without changing the compiler's AST representation. Because
emitted pieces are parsed as ordinary C++ at the declaration's location, they participate in normal lookup,
overload resolution, diagnostics, and ODR checking.

```cpp
void transform(const Ftl::Plugin::TransformIn& in, Ftl::Plugin::Out& out) {
    if (!in.decl.has_body) return;
    out.code(generate_companion(in.decl, in.source, in.body), 0);
}
FTLC_PLUGIN({.name = "my", .transforms = {"transform"}, .transform = transform});
```

Use `[[my::transform]]` on a function or declaration. The declaration itself remains unchanged; the generated
companion is placed after it. Transform attributes currently require a non-template declaration, matching the
restriction on derive attributes.

Full examples: `plugins/regex/re.cpp` (a literal), `plugins/sql/sql.cpp` (an import), `plugins/data/json.cpp` (a
loader), `plugins/si/si.cpp` (a literal with support code and an explainer), `plugins/soa/soa.cpp` (a derive),
`plugins/layout/layout.cpp` (a check and an emitter) and `plugins/interp/interp.cpp` (the `fmt` interpolation literal).

## Highlighting in VS Code

`./ftl-lzcc-plugins --emit-vscode=<dir>` writes a small VS Code extension to `<dir>` (`package.json` and grammars in
`<dir>/syntaxes`) and exits. In C++ files it shows tagged literals such as ``re`[a-z]+` `` as strings and
`__load` and `__import` as built-ins; a plugin that sets `.grammar` (a TextMate scope such as `"source.sql"`) and
`.language` (a VS Code language id such as `"sql"`) has its literals highlighted as that language. Copy `<dir>`
into `~/.vscode/extensions/` and restart VS Code. Run it again after you change the plugins you build in.
