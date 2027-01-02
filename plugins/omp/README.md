# OpenMP plugin

`plugins/omp/omp.cpp` implements a practical CPU OpenMP subset for C and C++ in plugin-enabled builds
(`ftlc-plugins` / `lzcc-plugins`). It does not offload to GPUs.

## Directives

- `parallel`
- `parallel for`
- `parallel sections`
- `for` worksharing inside a parallel region
- `sections` / `section`
- `simd` (accepted as a serial/vectorizer hint)
- `barrier`, `flush`
- `critical` (including distinct named critical regions)
- `atomic` (`update`, `read`, `write`)
- `single`, `master`
- `ordered` (standalone and loop clause)

## Clauses

- `num_threads`, `if`, `default(shared)`, `nowait`
- `schedule(static|dynamic|guided|auto|runtime[, chunk])`
- `collapse(n)` on canonical nested loops with independent bounds
- `ordered` on loops
- `reduction(op: var, ...)` on `parallel for` (`+`, `-`, `*`, `&`, `|`, `^`, `&&`, `||`, `min`, `max`)
- `private`, `firstprivate`, `lastprivate` on parallel/worksharing constructs (scalar/trivial copies)
- `linear(var[:step])` on loops
- `copyprivate` on `single`

Canonical loops declare an integer loop variable in the `for` initializer, use `<`, `<=`, `>`, or `>=`, and
increment it with `++`, `--`, `+=`, or `-=`.

## Runtime

The runtime lives in the shared FTLC runtime via the plugin runtime source `plugins/omp/runtime.c` and uses pthreads/atomics through FTLC's
runtime; there is no libgomp dependency. The plugin injects type definitions and declarations plus `<omp.h>`, so
all translation units in a program share one thread pool and one state per thread.

- Persistent worker pool with nested parallel regions serialized to one thread.
- Static, dynamic, guided, runtime and auto schedules; `OMP_SCHEDULE` selects the runtime schedule.
- `OMP_NUM_THREADS` and `OMP_THREAD_LIMIT` control default team size and the limit.
- Named critical locks, atomic updates/read/write, reductions, and bounded loop scheduling.
- `<omp.h>` provides basic runtime queries (`omp_get_thread_num`, `omp_get_num_threads`,
  `omp_get_max_threads`, `omp_set_num_threads`, `omp_get_num_procs`, `omp_in_parallel`,
  `omp_get_thread_limit`, `omp_get_wtime`, `omp_get_wtick`) and basic lock operations.
- `-fopenmp` on plugin-enabled drivers defines `_OPENMP`; plain builds report a clear error.

## Missing / limits

- C and C++ are supported; device offload (`target`, `teams`, `distribute`) is not implemented.
- Tasking (`task`, `taskwait`, `taskloop`, `taskgroup`) is not implemented.
- `copyin`/`threadprivate`, array sections, and full C++ non-trivial copy/destructor edge cases are not implemented.
- Custom reductions and `declare reduction` are not implemented.
- Nested parallel teams run serially; nested locks have basic behavior.
- Parallel loop bodies must not `break` out of the loop or `return` from the enclosing function.
- Reductions on a standalone `for` worksharing construct are not supported (use `parallel for`).
- `runtime`/`auto` schedules are resolved through `OMP_SCHEDULE` (defaulting to static for `auto`).

## Verification

```sh
sh plugins/build.sh
./ftlc-plugins -fopenmp plugins/omp/example.cpp -o /tmp/omp-example && /tmp/omp-example
./ftlc-plugins -fopenmp plugins/omp/example.c -o /tmp/omp-example-c && /tmp/omp-example-c
```
