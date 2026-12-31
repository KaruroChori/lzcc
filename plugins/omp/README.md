# OpenMP plugin status

This branch turns the `omp` plugin from a source-compatibility stub into a useful C++ OpenMP subset.

## What is done

- Added a compiler statement-pragma hook (`.statement_pragmas` / `.statement_pragma`, `StatementPragmaIn`,
  `Out::keep_statement`) so a plugin can rewrite the statement following a pragma. Nested statement pragmas
  are expanded inside-out before the outer handler runs.
- Fixed plugin support-header propagation through the driver's `scan_after` / `add_scan` path, so pragma-only
  plugins get the headers named in `support_headers`.
- Implemented `omp` directives:
  - `parallel for`
  - `parallel` regions
  - `for` worksharing inside a parallel region
  - `simd` (accepted as a serial hint)
  - `barrier`, `flush`, `critical`, `atomic`, `single`, `master`
- Implemented clauses:
  - `num_threads`, `if`, `default(shared)`, `nowait`
  - `schedule(static|dynamic|guided|auto|runtime[, chunk])`
  - `reduction(+|-|*|&|||^|&&|||min|max: var, ...)` on `parallel for`
- Added a standard-library runtime embedded as plugin support code:
  - persistent worker team with reusable pool
  - implicit barriers and worksharing counters
  - reductions and critical/atomic mutual exclusion
  - serial fallback when only one thread is available, including WASI
  - `OMP_NUM_THREADS`, `omp_set_num_threads` / `omp_get_max_threads`
- Added global runtime queries and a virtual `<omp.h>`:
  `omp_get_thread_num`, `omp_get_num_threads`, `omp_get_max_threads`, `omp_set_num_threads`,
  `omp_get_num_procs`, `omp_in_parallel`, `omp_get_wtime`, `omp_get_wtick`.
- Enabled `-fopenmp` on plugin-enabled drivers (defines `_OPENMP`); plain builds give a clear error.
- Unsupported directives, clauses, malformed canonical loops, and C input are compile-time diagnostics rather
  than silently serial code.
- Added `plugins/omp/example.cpp` and documentation updates.

## What is missing / not done

- C support: the generated implementation uses lambdas, templates, and namespaces, so the plugin currently
  accepts C++ only.
- Tasking: `task`, `taskwait`, `taskgroup`, `taskloop`.
- `sections` / `section`, `ordered`, `collapse`, `linear`, `aligned`, `safelen`, `simdlen`, `proc_bind`,
  `allocate`, `copyin`, `copyprivate`.
- Custom reductions and `declare reduction`; reductions on standalone `for` worksharing constructs inside a
  parallel region (use `parallel for`).
- `teams`, `target`, offload, and nested parallel teams (nested constructs run with a one-thread team).
- `threadprivate`, `declare target`, `critical` with distinct named locks (all `critical`/atomically guarded
  sections currently share one runtime lock per kind), and the `omp_lock_t` / lock API.
- `runtime` and `auto` schedules currently behave like `static`; `OMP_SCHEDULE` is not read.
- Parallel loop bodies must not `break` out of the loop or `return` from the enclosing function.
- Only the runtime query functions listed above are provided; the rest of the OpenMP C/C++ runtime API is not.

## Verification

```sh
FTLC="$PWD/build/ftlc" sh plugins/build.sh
./ftlc-plugins -fopenmp plugins/omp/example.cpp -o /tmp/omp-example && /tmp/omp-example
```

The example checks a static `parallel for` reduction and a `parallel` region with `single`, worksharing
`for`, and `atomic`.
