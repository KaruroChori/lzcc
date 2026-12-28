# Plugins

A plugin adds to the language. It runs inside the compiler while your program builds: it reads a data file,
a SQL schema or a pattern and turns it into C++ that the compiler checks against your types. Its errors are
FTLC errors, at the line and column of the file they are about. It costs nothing at run time.

The `ftlc` you install has no plugins. `plugins/` in this repository has data (JSON, CSV, TOML), sql,
regex, an OpenMP pragma stub, and a git include helper. Plugins are experimental: how they are written may change between releases.

## Build a compiler with plugins

With an installed `ftlc`:

```sh
sh plugins/build.sh
```

It writes `ftlc-plugins` in the top directory of this repository and lists the plugins in it. `ftlc-plugins`
is used like `ftlc`, and is as fast; it can also be copied or symlinked as `lzcc` to use plugin options
(`--plugins`, `--plugin-trace`, `--plugin-out`, `--emit-vscode`) through the driver. The first run builds it twice: the first build records the precompiled
runtime code that the second one carries, as in [build from source](build.md). Set `FTLC` to build with an
`ftlc` that is not on the `PATH`.

Building with xmake also produces plugin-enabled compilers by default and installs them as `lzcc-plugins` and
`ftlc-plugins`; use `xmake f --plugins=n` to skip them. See [build from source](build.md#with-xmake).

`plugins/ftlc_plugins.inc` lists the plugins to build in. Both build paths write it with all seven (json, csv,
toml, sql, re, omp, git) when it is missing: leave some out, or add your own, and rebuild.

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
`./ftlc-plugins plugins/data/example.cpp -o example && ./example`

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
`./ftlc-plugins plugins/sql/example.cpp -o example && ./example`

## regex: patterns compiled while building

``re`pattern` `` becomes a matcher at compile time, and a bad pattern is a build error. The syntax is
ECMAScript's, on bytes, without backreferences, lookaround or `\b`. One search takes time linear in the
text. `find_all` and `count` run one search per match, so a pattern such as `a.*b|a` can take time that grows
with the square of a long line.

```cpp
bool ok = re`\d+(\.\d+)?`.match("3.14");
for (re::Found f : re`[a-z]+`.find_all(text)) n += f.text.size();  // also search, count, match_groups
```

Run the example: `./ftlc-plugins plugins/regex/example.cpp -o example && ./example`

## OpenMP stub (`omp`)

`plugins/omp/omp.cpp` claims `omp` pragmas and emits nothing. `#pragma omp ...` and `_Pragma("omp ...")`
are accepted, but the program remains serial; it is a source-compatibility placeholder, not an OpenMP
implementation.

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
`./ftlc-plugins --plugin-trace file.cpp` shows the C++ that plugins write.

A literal's function gets the text between the backticks and writes C++: `out.code(text, at)` adds code,
`out.string(value, at)` a string literal, `out.error(at, "message")` an error. `at` is a byte offset in the
input, so the error shows at that place in the user's file. Instead of `.literals`, `.providers = {".sql"}`
with `.provide` (a `FileIn` with the file's `bytes`, the same `Out`) declares things for `__import`, and
`.loaders = {".json"}` with `.load` (from `plugin/load.h`) reads a format for `__load`, filling a `Doc`: a
tree of values that the compiler fits to the variable's type. A function must not throw and may run on
several threads at once. Full examples: `plugins/regex/re.cpp`, `plugins/sql/sql.cpp`, `plugins/data/json.cpp`.

## Highlighting in VS Code

`./ftlc-plugins --emit-vscode=<dir>` writes a small VS Code extension to `<dir>` (`package.json` and grammars in
`<dir>/syntaxes`) and exits. In C++ files it shows tagged literals such as ``re`[a-z]+` `` as strings and
`__load` and `__import` as built-ins; a plugin that sets `.grammar` (a TextMate scope such as `"source.sql"`) and
`.language` (a VS Code language id such as `"sql"`) has its literals highlighted as that language. Copy `<dir>`
into `~/.vscode/extensions/` and restart VS Code. Run it again after you change the plugins you build in.
