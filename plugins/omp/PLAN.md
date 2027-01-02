# OpenMP plugin porting plan

Target: complete the useful CPU OpenMP subset for C and C++, matching and improving on upstream FTLC 0.6.0
where practical without porting CUDA or GPU OpenMP offload. The runtime lives in the shared FTLC runtime
via the plugin runtime source `plugins/omp/runtime.c` and uses lzcc's pthread/atomic runtime; there is no libgomp dependency.

## Phase 1 — Generic plugin/compiler infrastructure for type-aware clauses

- [ ] Identifier/scope query API for plugins (variable/global/static/TLS, type, constness, aggregate,
      trivial-copy information)
- [ ] Generic closure/capture request API for generated C/C++ code (shared/private/firstprivate/task capture)
- [ ] Namespace/top-level declaration emission and lookup for `declare reduction`, helpers and `threadprivate`
- [ ] Generic statement/declaration region hook with enough structure for data-clause rewriting
- [ ] Tests in lzcc plugin host

Current workaround: simple scalar/trivial data clauses use generated `__typeof__` shadows and the existing
C/C++ lambda extension; this does not cover all C++ object/array or TLS cases.

## Phase 2 — Data environment and reductions

- [x] `private` on parallel regions and loop constructs (scalar/trivial copies)
- [x] `firstprivate` on parallel regions and loop constructs
- [x] `lastprivate` on loops/sections
- [x] `linear` on loops (independent bound checks)
- [x] `copyprivate` on `single`
- [ ] `copyin` / `threadprivate`
- [ ] Array sections in data clauses/reductions
- [ ] `declare reduction` / custom reductions
- [ ] Full C++ non-trivial constructor/destructor/copy semantics
- [ ] Reductions on standalone worksharing constructs

## Phase 3 — Real tasking runtime

- [ ] `task`, `taskwait`, `taskgroup`, `taskloop`, `taskyield`
- [ ] Task clauses: `if`, `final`, `untied`, `mergeable`, `priority`, `default`, `shared`, `private`,
      `firstprivate`, `lastprivate`, `depend`, `grainsize`, `num_tasks`
- [ ] Deferred task queue, dependency handling, taskloop chunking, taskgroup completion
- [ ] Nested task/parallel capture semantics

## Phase 4 — Nested teams, scheduler and runtime API

- [x] Nested parallel teams and active-level controls (`OMP_NESTED`, `OMP_MAX_ACTIVE_LEVELS`) — temporary nested workers; persistent nested pools still pending
- [x] Accurate level/active-level/ancestor/team-size queries (fixed 16-level table)
- [ ] `OMP_DYNAMIC`, `OMP_WAIT_POLICY`, `OMP_STACKSIZE`, basic `OMP_PROC_BIND`/`OMP_PLACES`
- [x] `omp_set_schedule`/`omp_get_schedule` and basic runtime query wrappers
- [ ] Complete lock/nest-lock API and scheduler tuning

## Phase 5 — Remaining directives/details

- [ ] Numbered `ordered` where desired
- [ ] Complete atomic forms (`capture`, `compare`, full `seq_cst`)
- [ ] `simd` clauses/hints where lzcc's optimizer can honor them
- [ ] Explicit diagnostics for unsupported `cancel`/`target`/`teams`/`distribute`

## Phase 6 — Tests, docs, performance

- [ ] Dedicated C and C++ OpenMP plugin test suite (features, diagnostics, env vars, thread counts)
- [ ] Verify `ftlc-plugins` and plugin-enabled `lzcc` builds
- [ ] Update `plugins/omp/README.md` and `docs/plugins.md`
- [ ] Overhead and scaling benchmarks

## Non-goals

- GPU OpenMP offload (`target`/`teams`/`distribute`); CUDA belongs to the separate `lzcc-cuda` project.
- A second front-end/runtime or copied lzcc prelude; reuse lzcc and generic plugin hooks.
