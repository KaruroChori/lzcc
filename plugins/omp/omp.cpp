// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include "plugin/plugin.h"

namespace Ftl::Plugins::Omp {

using Ftl::Plugin::Out;
using Ftl::Plugin::StatementPragmaIn;

inline constexpr const char* support = R"OMP(
struct __ftl_omp_slot {
    unsigned long long id;
    long long count, next, turn;
};
struct __ftl_omp_team {
    int n;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int arrived, gen, initialized;
    long long turn_next;
    int loop_count;
    void* bcast;
    struct __ftl_omp_team* parent;
    int level, active;
    struct __ftl_omp_slot loops[32];
};
struct __ftl_omp_loop {
    long long count, begin, end, chunk;
    int kind, ordered, nowait, started;
    unsigned long long site;
    struct __ftl_omp_slot* slot;
    struct __ftl_omp_team* team;
    long long ordered_at;
};
struct __ftl_omp_state {
    struct __ftl_omp_team* team;
    struct __ftl_omp_loop* loop;
    int id, size, depth;
    int req_threads, dyn, kind;
    long long chunk;
    int max_levels;
    int anc_id[16];
    int anc_size[16];
};
static struct __ftl_omp_state* __ftl_omp_state_get(void);
static pthread_key_t __ftl_omp_key;
static pthread_once_t __ftl_omp_once = PTHREAD_ONCE_INIT;
static void __ftl_omp_state_free(void* p) { free(p); }
static void __ftl_omp_key_init(void) { pthread_key_create(&__ftl_omp_key, __ftl_omp_state_free); }
static struct __ftl_omp_state* __ftl_omp_state_get(void) {
    struct __ftl_omp_state* s;
    pthread_once(&__ftl_omp_once, __ftl_omp_key_init);
    s = (struct __ftl_omp_state*)pthread_getspecific(__ftl_omp_key);
    if (!s) {
        s = (struct __ftl_omp_state*)calloc(1, sizeof(*s));
        s->anc_size[0] = 1;
        pthread_setspecific(__ftl_omp_key, s);
    }
    return s;
}
static int __ftl_omp_hw_threads(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 256) n = 256;
    return (int)n;
}
static int __ftl_omp_env_int(const char* name) {
    const char* v = getenv(name);
    if (!v || !*v) return 0;
    long n = strtol(v, 0, 10);
    if (n < 1) return 0;
    if (n > 256) n = 256;
    return (int)n;
}
static int __ftl_omp_env_max_active(void) {
    int n = __ftl_omp_env_int("OMP_MAX_ACTIVE_LEVELS");
    if (n > 0) return n > 16 ? 16 : n;
    const char* v = getenv("OMP_NESTED");
    if (v && (!strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "TRUE"))) return 16;
    return 1;
}
static int __ftl_omp_resolve_threads(int nt, int cond) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    int limit = __ftl_omp_env_int("OMP_THREAD_LIMIT");
    if (limit <= 0) limit = 256;
    if (!cond) return 1;
    if (nt <= 0) nt = s->req_threads;
    if (nt <= 0) nt = __ftl_omp_env_int("OMP_NUM_THREADS");
    if (nt <= 0) nt = __ftl_omp_hw_threads();
    if (nt < 1) nt = 1;
    if (nt > limit) nt = limit;
    if (nt > 256) nt = 256;
    return nt;
}
void __ftl_omp_schedule_env(int* kind, long long* chunk) {
    const char* v = getenv("OMP_SCHEDULE");
    if (!v || !*v) return;
    if (!strncmp(v, "dynamic", 7)) *kind = 1;
    else if (!strncmp(v, "guided", 6)) *kind = 2;
    else if (!strncmp(v, "static", 6)) *kind = 0;
    else return;
    const char* c = strchr(v, ',');
    if (c) {
        long long n = (long long)strtol(c + 1, 0, 10);
        if (n > 0) *chunk = n;
    }
}
struct __ftl_omp_run_ctx {
    void (*fn)(void*);
    void* ctx;
    struct __ftl_omp_team* team;
};
struct __ftl_omp_nested_arg {
    void (*fn)(void*);
    void* ctx;
    struct __ftl_omp_team* team;
    int id, size;
    int anc_id[16];
    int anc_size[16];
};
static void* __ftl_omp_nested_worker(void* p) {
    struct __ftl_omp_nested_arg* a = (struct __ftl_omp_nested_arg*)p;
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    for (int i = 0; i < 16; ++i) s->anc_id[i] = a->anc_id[i], s->anc_size[i] = a->anc_size[i];
    s->team = a->team, s->id = a->id, s->size = a->size;
    if (a->team->level > 0 && a->team->level < 16) {
        s->anc_id[a->team->level] = a->id;
        s->anc_size[a->team->level] = a->size;
    }
    a->fn(a->ctx);
    s->team = 0, s->id = 0, s->size = 0;
    return 0;
}
struct __ftl_omp_pool {
    pthread_mutex_t mu;
    pthread_cond_t start_cv, done_cv;
    pthread_t workers[255];
    int nworkers;
    unsigned long long gen, done, need;
    void (*fn)(void*, int, int);
    void* ctx;
    int stop;
};
static struct __ftl_omp_pool __ftl_omp_pool = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER, {0}, 0, 0, 0, 0, 0, 0, 0
};
static pthread_mutex_t __ftl_omp_run_lock = PTHREAD_MUTEX_INITIALIZER;
static void __ftl_omp_trampoline(void* p, int id, int size) {
    struct __ftl_omp_run_ctx* rc = (struct __ftl_omp_run_ctx*)p;
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_team* old_team = s->team;
    int old_id = s->id, old_size = s->size;
    s->team = rc->team, s->id = id, s->size = size;
    rc->fn(rc->ctx);
    s->team = old_team, s->id = old_id, s->size = old_size;
}
static void* __ftl_omp_worker(void* arg) {
    int id = (int)(long)arg;
    struct __ftl_omp_pool* p = &__ftl_omp_pool;
    unsigned long long seen = 0;
    for (;;) {
        pthread_mutex_lock(&p->mu);
        while (!p->stop && p->gen == seen) pthread_cond_wait(&p->start_cv, &p->mu);
        if (p->stop) {
            pthread_mutex_unlock(&p->mu);
            return 0;
        }
        seen = p->gen;
        void (*fn)(void*, int, int) = p->fn;
        void* ctx = p->ctx;
        unsigned long long need = p->need;
        pthread_mutex_unlock(&p->mu);
        if ((unsigned long long)id <= need) {
            fn(ctx, id, (int)need + 1);
            pthread_mutex_lock(&p->mu);
            if ((unsigned long long)id <= need) {
                p->done++;
                if (p->done == p->need) pthread_cond_signal(&p->done_cv);
            }
            pthread_mutex_unlock(&p->mu);
        }
    }
}
void __ftl_omp_run_team(int requested, void (*fn)(void*), void* ctx) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    if (requested < 1) requested = 1;
    if (requested > 256) requested = 256;
    struct __ftl_omp_team* parent = s->team;
    int parent_active = parent ? parent->active : 0;
    int max_levels = s->max_levels > 0 ? s->max_levels : __ftl_omp_env_max_active();
    int allowed = parent ? parent_active < max_levels : 1;
    if (requested <= 1 || !allowed) {
        struct __ftl_omp_team one;
        struct __ftl_omp_team* old_team = s->team;
        int old_id = s->id, old_size = s->size;
        one.n = 1, one.parent = parent, one.level = (parent ? parent->level : 0) + 1, one.active = parent_active;
        s->team = &one, s->id = 0, s->size = 1;
        if (one.level < 16) s->anc_id[one.level] = 0, s->anc_size[one.level] = 1;
        fn(ctx);
        s->team = old_team, s->id = old_id, s->size = old_size;
        return;
    }
    if (parent) {
        struct __ftl_omp_team team;
        team.n = requested, team.arrived = 0, team.gen = 0, team.loop_count = 0, team.turn_next = 0, team.bcast = 0;
        team.parent = parent, team.level = parent->level + 1, team.active = parent_active + 1;
        team.initialized = 1;
        pthread_mutex_init(&team.mu, 0);
        pthread_cond_init(&team.cv, 0);
        struct __ftl_omp_nested_arg* args = (struct __ftl_omp_nested_arg*)calloc((size_t)requested, sizeof(*args));
        pthread_t* threads = (pthread_t*)calloc((size_t)requested, sizeof(*threads));
        int made = 0;
        for (int i = 1; i < requested; ++i) {
            args[i].fn = fn, args[i].ctx = ctx, args[i].team = &team, args[i].id = i, args[i].size = requested;
            for (int j = 0; j < 16; ++j) args[i].anc_id[j] = s->anc_id[j], args[i].anc_size[j] = s->anc_size[j];
            if (team.level < 16) args[i].anc_id[team.level] = i, args[i].anc_size[team.level] = requested;
            if (pthread_create(&threads[i], 0, __ftl_omp_nested_worker, &args[i]) != 0) break;
            ++made;
        }
        team.n = made + 1;
        if (team.level < 16) s->anc_id[team.level] = 0, s->anc_size[team.level] = team.n;
        struct __ftl_omp_team* old_team = s->team;
        int old_id = s->id, old_size = s->size;
        s->team = &team, s->id = 0, s->size = team.n;
        fn(ctx);
        for (int i = 1; i <= made; ++i) pthread_join(threads[i], 0);
        s->team = old_team, s->id = old_id, s->size = old_size;
        pthread_cond_destroy(&team.cv);
        pthread_mutex_destroy(&team.mu);
        free(threads);
        free(args);
        return;
    }
    pthread_mutex_lock(&__ftl_omp_run_lock);
    struct __ftl_omp_pool* p = &__ftl_omp_pool;
    pthread_mutex_lock(&p->mu);
    while (p->nworkers < requested - 1) {
        int id = p->nworkers + 1;
        if (pthread_create(&p->workers[p->nworkers], 0, __ftl_omp_worker, (void*)(long)id) != 0) break;
        p->nworkers++;
    }
    int actual = p->nworkers + 1;
    if (actual > requested) actual = requested;
    pthread_mutex_unlock(&p->mu);
    struct __ftl_omp_team team;
    team.n = actual, team.arrived = 0, team.gen = 0, team.loop_count = 0, team.turn_next = 0, team.bcast = 0;
    team.parent = 0, team.level = 1, team.active = actual > 1 ? 1 : 0;
    team.initialized = 1;
    pthread_mutex_init(&team.mu, 0);
    pthread_cond_init(&team.cv, 0);
    struct __ftl_omp_run_ctx rc;
    rc.fn = fn, rc.ctx = ctx, rc.team = &team;
    if (actual > 1) {
        pthread_mutex_lock(&p->mu);
        p->fn = __ftl_omp_trampoline;
        p->ctx = &rc;
        p->need = (unsigned long long)(actual - 1);
        p->done = 0;
        p->gen++;
        pthread_cond_broadcast(&p->start_cv);
        pthread_mutex_unlock(&p->mu);
    }
    struct __ftl_omp_team* old_team = s->team;
    int old_id = s->id, old_size = s->size;
    s->team = &team, s->id = 0, s->size = actual;
    s->anc_id[1] = 0, s->anc_size[1] = actual;
    fn(ctx);
    s->team = old_team, s->id = old_id, s->size = old_size;
    if (actual > 1) {
        pthread_mutex_lock(&p->mu);
        while (p->done < p->need) pthread_cond_wait(&p->done_cv, &p->mu);
        p->fn = 0, p->ctx = 0;
        pthread_mutex_unlock(&p->mu);
    }
    pthread_cond_destroy(&team.cv);
    pthread_mutex_destroy(&team.mu);
    pthread_mutex_unlock(&__ftl_omp_run_lock);
}
static void __ftl_omp_barrier(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_team* t = s->team;
    if (!t || t->n <= 1) return;
    pthread_mutex_lock(&t->mu);
    int g = t->gen;
    if (++t->arrived >= t->n) {
        t->arrived = 0;
        t->gen++;
        pthread_cond_broadcast(&t->cv);
    } else {
        while (t->gen == g) pthread_cond_wait(&t->cv, &t->mu);
    }
    pthread_mutex_unlock(&t->mu);
}
static long long __ftl_omp_iterations(long long first, long long limit, long long step, int cmp, int inclusive) {
    if (step > 0) {
        if (cmp > 1) return 0;
        if (first > limit || (first == limit && !inclusive)) return 0;
        long long diff = limit - first;
        if (!inclusive) return (diff - 1) / step + 1;
        return diff / step + 1;
    }
    if (step < 0) {
        if (cmp < 2) return 0;
        if (first < limit || (first == limit && !inclusive)) return 0;
        long long diff = first - limit, s = -step;
        if (!inclusive) return (diff - 1) / s + 1;
        return diff / s + 1;
    }
    return 0;
}
static void __ftl_omp_loop_schedule(struct __ftl_omp_loop* l, unsigned long long site, int kind, long long chunk, int ordered, int nowait) {
    l->count = 0, l->begin = 0, l->end = 0, l->started = 0;
    l->kind = kind, l->ordered = ordered, l->nowait = nowait;
    l->site = site, l->chunk = chunk;
    l->slot = 0, l->team = 0, l->ordered_at = 0;
    if (kind == 3) {
        struct __ftl_omp_state* st = __ftl_omp_state_get();
        l->kind = 0;
        if (st->kind) {
            l->kind = st->kind - 1;
            if (st->chunk > 0) l->chunk = st->chunk;
        } else {
            __ftl_omp_schedule_env(&l->kind, &l->chunk);
        }
    } else if (kind == 4) {
        l->kind = 0;
    }
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    if (!s->team || s->team->n <= 1) l->kind = -1;
    if (l->kind == 1 || l->kind == 2) {
        if (l->chunk <= 0) l->chunk = 1;
    }
}
static void __ftl_omp_loop_start(struct __ftl_omp_loop* l, long long count) {
    l->count = count, l->started = 0;
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_team* t = s->team;
    if (!t || t->n <= 1) return;
    unsigned long long site = l->site;
    l->team = t;
    if (l->kind == 0 && l->chunk <= 0 && !l->ordered) {
        l->slot = 0;
        return;
    }
    __ftl_omp_barrier();
    if (s->id == 0) {
        pthread_mutex_lock(&t->mu);
        int i;
        for (i = 0; i < t->loop_count; ++i)
            if (t->loops[i].id == site) break;
        if (i == t->loop_count && t->loop_count < 32) t->loop_count++;
        struct __ftl_omp_slot* slot = &t->loops[i];
        slot->id = site;
        slot->count = count;
        slot->next = 0;
        slot->turn = 0;
        pthread_mutex_unlock(&t->mu);
    }
    __ftl_omp_barrier();
    pthread_mutex_lock(&t->mu);
    l->slot = 0;
    for (int i = 0; i < t->loop_count; ++i)
        if (t->loops[i].id == site) {
            l->slot = &t->loops[i];
            break;
        }
    pthread_mutex_unlock(&t->mu);
}
static int __ftl_omp_loop_next(struct __ftl_omp_loop* l) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_team* t = s->team;
    if (!t || t->n <= 1 || l->kind < 0) {
        if (l->started) return 0;
        l->started = 1;
        l->begin = 0;
        l->end = l->count;
        return l->end > 0;
    }
    if (l->kind == 0) {
        if (l->chunk <= 0) {
            long long n = l->count, each = n / t->n, more = n % t->n;
            if (l->started) return 0;
            l->started = 1;
            l->begin = s->id * each + (s->id < more ? s->id : more);
            l->end = l->begin + each + (s->id < more ? 1 : 0);
            return l->begin < l->end;
        }
        long long chunk = l->chunk;
        l->begin = l->started ? l->begin + (long long)t->n * chunk : (long long)s->id * chunk;
        l->started = 1;
        l->end = l->begin + chunk;
        if (l->end > l->count) l->end = l->count;
        return l->begin < l->end;
    }
    if (!l->slot) return 0;
    pthread_mutex_lock(&t->mu);
    long long cur = l->slot->next;
    if (cur >= l->count) {
        pthread_mutex_unlock(&t->mu);
        return 0;
    }
    long long chunk;
    if (l->kind == 1) chunk = l->chunk;
    else {
        long long left = l->count - cur;
        chunk = left / ((long long)t->n * 2);
        if (chunk < l->chunk) chunk = l->chunk;
        if (chunk > left) chunk = left;
    }
    long long hi = cur + chunk;
    if (hi > l->count) hi = l->count;
    l->slot->next = hi;
    pthread_mutex_unlock(&t->mu);
    l->begin = cur;
    l->end = hi;
    l->started = 1;
    return l->begin < l->end;
}
static void __ftl_omp_ordered(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_loop* l = s->loop;
    struct __ftl_omp_team* t = s->team;
    if (!l || !l->slot || !t || t->n <= 1) return;
    pthread_mutex_lock(&t->mu);
    while (l->slot->turn != l->ordered_at) pthread_cond_wait(&t->cv, &t->mu);
    pthread_mutex_unlock(&t->mu);
}
static void __ftl_omp_iteration(struct __ftl_omp_loop* l, long long k) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    s->loop = l;
    l->ordered_at = k;
}
static void __ftl_omp_iteration_end(struct __ftl_omp_loop* l) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    struct __ftl_omp_team* t = s->team;
    if (l->slot && t && t->n > 1) {
        __ftl_omp_ordered();
        pthread_mutex_lock(&t->mu);
        if (l->slot->turn == l->ordered_at) {
            l->slot->turn = l->ordered_at + 1;
            pthread_cond_broadcast(&t->cv);
        }
        pthread_mutex_unlock(&t->mu);
    }
    if (s->loop == l) s->loop = 0;
}
static void __ftl_omp_loop_end(struct __ftl_omp_loop* l) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    if (s->loop == l) s->loop = 0;
    if (!l->nowait) __ftl_omp_barrier();
}
static void __ftl_omp_flush(void) { __atomic_thread_fence(5); }
static void __ftl_omp_bcast_set(void* p) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    if (s->team) s->team->bcast = p;
}
static void* __ftl_omp_bcast_get(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->team ? s->team->bcast : 0;
}
static int __ftl_omp_thread_num(void) { return __ftl_omp_state_get()->id; }
static int __ftl_omp_team_size(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->team && s->team->n > 1 ? s->team->n : 1;
}
static int __ftl_omp_in_parallel(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->team && s->team->active > 0;
}
static int __ftl_omp_max_threads(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    if (s->req_threads > 0) return s->req_threads;
    int n = __ftl_omp_env_int("OMP_NUM_THREADS");
    return n > 0 ? n : __ftl_omp_hw_threads();
}
static void __ftl_omp_set_num_threads(int n) { __ftl_omp_state_get()->req_threads = n > 0 ? n : 1; }
static int __ftl_omp_num_procs(void) { return __ftl_omp_hw_threads(); }
static int __ftl_omp_thread_limit(void) {
    int n = __ftl_omp_env_int("OMP_THREAD_LIMIT");
    return n > 0 ? n : 256;
}
static int __ftl_omp_get_level(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->team ? s->team->level : 0;
}
static int __ftl_omp_get_active_level(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->team ? s->team->active : 0;
}
static int __ftl_omp_max_active_levels(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->max_levels > 0 ? s->max_levels : __ftl_omp_env_max_active();
}
static void __ftl_omp_set_max_active_levels(int n) {
    __ftl_omp_state_get()->max_levels = n > 0 ? (n > 16 ? 16 : n) : 1;
}
static int __ftl_omp_get_nested(void) { return __ftl_omp_max_active_levels() > 1; }
static void __ftl_omp_set_nested(int on) { __ftl_omp_set_max_active_levels(on ? 16 : 1); }
static int __ftl_omp_ancestor_thread_num(int level) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return level >= 0 && level < 16 && s->anc_size[level] > 0 ? s->anc_id[level] : -1;
}
static int __ftl_omp_ancestor_team_size(int level) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return level >= 0 && level < 16 && s->anc_size[level] > 0 ? s->anc_size[level] : -1;
}
static int __ftl_omp_get_dynamic(void) { return 0; }
static void __ftl_omp_set_dynamic(int n) { (void)n; }
static int __ftl_omp_get_cancellation(void) { return 0; }
static int __ftl_omp_in_final(void) { return 0; }
static int __ftl_omp_num_teams(void) { return 1; }
static int __ftl_omp_team_num(void) { return 0; }
static int __ftl_omp_num_places(void) { return 0; }
static int __ftl_omp_max_task_priority(void) { return 0; }
static int __ftl_omp_proc_bind(void) { return 0; }
static int __ftl_omp_get_schedule_kind(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->kind ? s->kind - 1 : 0;
}
static long long __ftl_omp_get_schedule_chunk(void) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    return s->chunk > 0 ? s->chunk : 0;
}
static void __ftl_omp_set_schedule(int kind, long long chunk) {
    struct __ftl_omp_state* s = __ftl_omp_state_get();
    s->kind = kind >= 0 && kind < 5 ? kind + 1 : 0;
    s->chunk = chunk > 0 ? chunk : 0;
}
static double __ftl_omp_wtime(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}
static double __ftl_omp_wtick(void) { return 1e-9; }
struct __ftl_omp_named_lock {
    const char* name;
    pthread_mutex_t mu;
    struct __ftl_omp_named_lock* next;
};
static pthread_mutex_t __ftl_omp_named_guard = PTHREAD_MUTEX_INITIALIZER;
static struct __ftl_omp_named_lock* __ftl_omp_named_locks = 0;
static void* __ftl_omp_critical_lock(const char* name) {
    pthread_mutex_lock(&__ftl_omp_named_guard);
    for (struct __ftl_omp_named_lock* n = __ftl_omp_named_locks; n; n = n->next)
        if (!strcmp(n->name, name)) {
            pthread_mutex_unlock(&__ftl_omp_named_guard);
            return &n->mu;
        }
    struct __ftl_omp_named_lock* n = (struct __ftl_omp_named_lock*)malloc(sizeof(*n));
    n->name = name;
    pthread_mutex_init(&n->mu, 0);
    n->next = __ftl_omp_named_locks;
    __ftl_omp_named_locks = n;
    pthread_mutex_unlock(&__ftl_omp_named_guard);
    return &n->mu;
}
static void __ftl_omp_mutex_lock(void* p) { pthread_mutex_lock((pthread_mutex_t*)p); }
static void __ftl_omp_mutex_unlock(void* p) { pthread_mutex_unlock((pthread_mutex_t*)p); }
static void __ftl_omp_init_lock(int* l) { *l = 0; }
static void __ftl_omp_spin_lock(int* l) {
    while (__atomic_exchange_n(l, 1, 2)) sched_yield();
}
static void __ftl_omp_spin_unlock(int* l) { __atomic_store_n(l, 0, 3); }
static int __ftl_omp_spin_trylock(int* l) { return !__atomic_exchange_n(l, 1, 2); }
static void __ftl_omp_critical_enter(const char* name) {
    __ftl_omp_mutex_lock(__ftl_omp_critical_lock(name));
}
static void __ftl_omp_critical_leave(const char* name) {
    __ftl_omp_mutex_unlock(__ftl_omp_critical_lock(name));
}
)OMP";

namespace {

struct Tok {
    StringView text;
    u32 begin, end;
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }
bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_alnum(char c) { return is_alpha(c) || is_digit(c); }

StringView trim(StringView s) {
    usize b = 0, e = s.size();
    while (b < e && is_space(s[b])) ++b;
    while (e > b && is_space(s[e - 1])) --e;
    return s.substr(b, e - b);
}

bool is_ident(StringView s) {
    if (s.empty() || !is_alpha(s[0])) return false;
    for (char c : s)
        if (!is_alnum(c)) return false;
    return true;
}

Vec<Tok> lex(StringView s) {
    Vec<Tok> v;
    usize i = 0;
    while (i < s.size()) {
        char c = s[i];
        if (is_space(c)) {
            ++i;
            continue;
        }
        u32 b = u32(i);
        if (is_alpha(c)) {
            ++i;
            while (i < s.size() && is_alnum(s[i])) ++i;
        } else if (is_digit(c)) {
            ++i;
            while (i < s.size() && (is_alnum(s[i]) || s[i] == '.' || s[i] == '_')) ++i;
        } else if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    i += 2;
                    continue;
                }
                if (s[i] == q) {
                    ++i;
                    break;
                }
                ++i;
            }
        } else {
            static const char* multi[] = {"<<=", ">>=", "...", "->*", "::", "->", "++", "--", "<<", ">>", "<=", ">=",
                                          "==",  "!=",  "&&",  "||",  "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
                                          ".*"};
            bool matched = false;
            for (const char* m : multi) {
                usize n = 0;
                while (m[n]) ++n;
                if (i + n <= s.size() && s.substr(i, n) == StringView(m, n)) {
                    i += n;
                    matched = true;
                    break;
                }
            }
            if (!matched) ++i;
        }
        v.push_back({s.substr(b, u32(i - b)), b, u32(i)});
    }
    return v;
}

String num(u64 v) {
    char b[24];
    int n = 0;
    if (!v) return "0";
    while (v) {
        b[n++] = char('0' + v % 10);
        v /= 10;
    }
    String r;
    while (n) r += b[--n];
    return r;
}

u64 hash_text(StringView s, u64 h = 14695981039346656037ull) {
    for (char c : s) h = (h ^ u8(c)) * 1099511628211ull;
    return h;
}

u64 pragma_site(const StatementPragmaIn& in) {
    u64 h = hash_text(in.full);
    h = hash_text(in.statement, h);
    h = hash_text(in.pos.file, h);
    h ^= u64(in.pos.line) * 1099511628211ull;
    h ^= u64(in.pos.col) * 14695981039346656037ull;
    return h;
}

bool error_at(const StatementPragmaIn& in, Out& out, u32 off, const String& msg) {
    Plugin::Pos p = in.pos;
    if (p.loc_line) {
        u32 base = u32(in.full.size() - in.text.size());
        p.col = u32(p.col + base + off);
    }
    out.error(p, msg);
    return false;
}

bool parse_paren_arg(StringView s, const Vec<Tok>& toks, usize& i, StringView& arg, String& err) {
    if (i >= toks.size() || toks[i].text != "(") {
        err = "expected '('";
        return false;
    }
    usize open = i;
    int depth = 0;
    usize j = i;
    for (; j < toks.size(); ++j) {
        if (toks[j].text == "(") ++depth;
        else if (toks[j].text == ")") {
            if (--depth == 0) break;
        }
    }
    if (j >= toks.size()) {
        err = "missing ')'";
        return false;
    }
    arg = s.substr(toks[open].end, toks[j].begin - toks[open].end);
    i = j + 1;
    return true;
}

struct Reduction {
    String op;
    Vec<String> vars;
};
struct DataVar {
    String name;
    bool first = false, last = false, linear = false;
    String step = "1";
};

enum class Kind : u8 { ParallelFor, Parallel, For, Simd, Barrier, Flush, Critical, Atomic, Single, Master, Ordered, Sections, ParallelSections, Section };

struct Clauses {
    bool has_nt = false;
    String nt;
    bool has_if = false;
    String cond;
    int sched = 0;
    String chunk;
    Vec<Reduction> reductions;
    Vec<DataVar> data;
    Vec<String> copyprivate;
    bool nowait = false;
    int collapse = 1;
    bool ordered = false;
    int atom_mode = 0;
    String critical_name;
};

bool parse_schedule(StringView arg, int& sched, String& chunk, String& err) {
    Vec<Tok> t = lex(arg);
    if (t.empty()) {
        err = "schedule needs a kind (static, dynamic, guided, auto or runtime)";
        return false;
    }
    StringView k = t[0].text;
    if (k == "static") sched = 0;
    else if (k == "dynamic") sched = 1;
    else if (k == "guided") sched = 2;
    else if (k == "runtime") sched = 3;
    else if (k == "auto") sched = 4;
    else {
        err = "unknown schedule kind '" + String(k) + "'";
        return false;
    }
    if (t.size() > 1) {
        if (t[1].text != "," || t.size() < 3) {
            err = "schedule expects 'kind' or 'kind, chunk_size'";
            return false;
        }
        if (t.size() > 3) {
            err = "schedule expects one chunk size expression";
            return false;
        }
        StringView c = trim(arg.substr(t[2].begin, t[2].end - t[2].begin));
        if (c.empty()) {
            err = "empty schedule chunk size";
            return false;
        }
        chunk = String(c);
    } else {
        chunk = sched == 1 || sched == 2 ? "1" : "0";
    }
    return true;
}

bool parse_reduction(StringView arg, Reduction& r, String& err) {
    Vec<Tok> t = lex(arg);
    usize colon = SIZE_MAX;
    for (usize i = 0; i < t.size(); ++i)
        if (t[i].text == ":") {
            colon = i;
            break;
        }
    if (colon == SIZE_MAX || colon == 0) {
        err = "reduction expects 'op : variable, ...'";
        return false;
    }
    StringView op = trim(arg.substr(t[0].begin, t[colon - 1].end - t[0].begin));
    if (op != "+" && op != "-" && op != "*" && op != "&" && op != "|" && op != "^" && op != "&&" && op != "||"
        && op != "min" && op != "max") {
        err = "unsupported reduction operator '" + String(op) + "'";
        return false;
    }
    r.op = String(op);
    usize i = colon + 1;
    bool need_var = true;
    while (i < t.size()) {
        if (need_var) {
            if (!is_ident(t[i].text)) {
                err = "reduction variables must be plain identifiers";
                return false;
            }
            r.vars.push_back(String(t[i].text));
            need_var = false;
            ++i;
        } else {
            if (t[i].text != ",") {
                err = "reduction variables must be separated by ','";
                return false;
            }
            need_var = true;
            ++i;
        }
    }
    if (need_var || r.vars.empty()) {
        err = "reduction needs at least one variable";
        return false;
    }
    return true;
}

bool parse_ident_list(StringView arg, Vec<String>& out, String& err) {
    Vec<Tok> t = lex(arg);
    if (t.empty()) { err = "expected a variable name"; return false; }
    bool need = true;
    for (const Tok& x : t) {
        if (need) {
            if (!is_ident(x.text)) { err = "expected a variable name"; return false; }
            out.push_back(String(x.text));
            need = false;
        } else {
            if (x.text != ",") { err = "variables must be separated by ','"; return false; }
            need = true;
        }
    }
    if (need) { err = "expected a variable name after ','"; return false; }
    return true;
}

void add_data_var(Clauses& cl, const String& name, bool first, bool last, bool linear, const String& step = "1") {
    for (DataVar& d : cl.data)
        if (d.name == name) {
            d.first |= first, d.last |= last;
            if (linear) d.linear = true, d.step = step;
            return;
        }
    DataVar d;
    d.name = name, d.first = first, d.last = last, d.linear = linear, d.step = step;
    cl.data.push_back(std::move(d));
}

bool parse_directive(const StatementPragmaIn& in, Out& out, Kind& kind, Clauses& cl, String& directive) {
    Vec<Tok> toks = lex(in.text);
    if (toks.empty()) {
        error_at(in, out, 0, "missing OpenMP directive after '#pragma omp'");
        return false;
    }
    usize i = 0;
    StringView d = toks[i].text;
    ++i;
    if (d == "parallel") {
        if (i < toks.size() && toks[i].text == "for") {
            kind = Kind::ParallelFor;
            directive = "parallel for";
            ++i;
        } else if (i < toks.size() && toks[i].text == "sections") {
            kind = Kind::ParallelSections;
            directive = "parallel sections";
            ++i;
        } else {
            kind = Kind::Parallel;
            directive = "parallel";
        }
    } else if (d == "for") {
        kind = Kind::For;
        directive = "for";
    } else if (d == "sections") {
        kind = Kind::Sections;
        directive = "sections";
    } else if (d == "section") {
        kind = Kind::Section;
        directive = "section";
    } else if (d == "simd") {
        kind = Kind::Simd;
        directive = "simd";
    } else if (d == "barrier") {
        kind = Kind::Barrier;
        directive = "barrier";
    } else if (d == "flush") {
        kind = Kind::Flush;
        directive = "flush";
    } else if (d == "critical") {
        kind = Kind::Critical;
        directive = "critical";
    } else if (d == "atomic") {
        kind = Kind::Atomic;
        directive = "atomic";
    } else if (d == "single") {
        kind = Kind::Single;
        directive = "single";
    } else if (d == "master") {
        kind = Kind::Master;
        directive = "master";
    } else if (d == "ordered") {
        kind = Kind::Ordered;
        directive = "ordered";
    } else {
        error_at(in, out, toks[0].begin,
                 "OpenMP directive '" + String(d) +
                     "' is not supported by the omp plugin (supported: parallel, parallel for, parallel sections, for, "
                     "sections, section, simd, barrier, flush, critical, atomic, single, master, ordered)");
        return false;
    }
    if (kind == Kind::Critical && i < toks.size() && toks[i].text == "(") {
        StringView arg;
        String err;
        if (!parse_paren_arg(in.text, toks, i, arg, err)) return error_at(in, out, toks[i].begin, err);
        StringView n = trim(arg);
        if (!is_ident(n)) return error_at(in, out, toks[i - 1].begin, "critical name must be an identifier");
        cl.critical_name = String(n);
    }
    if (kind == Kind::Atomic) {
        if (i < toks.size() && toks[i].text == "(") {
            StringView arg;
            String err;
            if (!parse_paren_arg(in.text, toks, i, arg, err)) return error_at(in, out, toks[i].begin, err);
        }
        while (i < toks.size()) {
            StringView a = toks[i].text;
            if (a == "read") cl.atom_mode = 1;
            else if (a == "write") cl.atom_mode = 2;
            else if (a == "update" || a == "seq_cst") {}
            else if (a == "capture") return error_at(in, out, toks[i].begin, "'#pragma omp atomic capture' is not supported yet");
            else return error_at(in, out, toks[i].begin, "unexpected token '" + String(a) + "' in '#pragma omp atomic'");
            ++i;
        }
        return true;
    }
    if (kind == Kind::Barrier) {
        if (i < toks.size()) return error_at(in, out, toks[i].begin, "barrier takes no argument");
        return true;
    }
    if (kind == Kind::Flush) {
        if (i < toks.size() && toks[i].text == "(") {
            StringView arg;
            String err;
            if (!parse_paren_arg(in.text, toks, i, arg, err)) return error_at(in, out, toks[i].begin, err);
        }
        if (i < toks.size()) return error_at(in, out, toks[i].begin, "unexpected token '" + String(toks[i].text) + "'");
        return true;
    }
    if (kind == Kind::Critical) {
        if (i < toks.size()) return error_at(in, out, toks[i].begin, "unexpected clause '" + String(toks[i].text) + "' on critical");
        return true;
    }
    if (kind == Kind::Section || kind == Kind::Ordered) {
        if (i < toks.size()) return error_at(in, out, toks[i].begin, "unexpected token '" + String(toks[i].text) + "'");
        return true;
    }
    if (kind == Kind::Simd) {
        while (i < toks.size()) {
            if (toks[i].text == "(") {
                StringView arg;
                String err;
                if (!parse_paren_arg(in.text, toks, i, arg, err)) return error_at(in, out, toks[i].begin, err);
            } else if (toks[i].text == ")" || toks[i].text == ",") {
                return error_at(in, out, toks[i].begin, "unexpected token '" + String(toks[i].text) + "'");
            } else {
                ++i;
            }
        }
        return true;
    }
    while (i < toks.size()) {
        Tok ct = toks[i++];
        if (ct.text == "(" || ct.text == ")" || ct.text == ",")
            return error_at(in, out, ct.begin, "unexpected token '" + String(ct.text) + "' in '#pragma omp " + directive + "'");
        bool has_arg = i < toks.size() && toks[i].text == "(";
        StringView arg;
        String err;
        if (has_arg && !parse_paren_arg(in.text, toks, i, arg, err)) return error_at(in, out, ct.begin, err);
        StringView name = ct.text;
        if (name == "num_threads") {
            if (!has_arg) return error_at(in, out, ct.begin, "num_threads needs an argument");
            if (kind != Kind::ParallelFor && kind != Kind::Parallel && kind != Kind::ParallelSections)
                return error_at(in, out, ct.begin, "num_threads is not allowed on '#pragma omp " + directive + "'");
            if (cl.has_nt) return error_at(in, out, ct.begin, "duplicate num_threads clause");
            if (trim(arg).empty()) return error_at(in, out, ct.begin, "empty num_threads expression");
            cl.has_nt = true, cl.nt = String(trim(arg));
        } else if (name == "if") {
            if (!has_arg) return error_at(in, out, ct.begin, "if needs an argument");
            if (kind != Kind::ParallelFor && kind != Kind::Parallel && kind != Kind::ParallelSections)
                return error_at(in, out, ct.begin, "if is not allowed on '#pragma omp " + directive + "'");
            if (cl.has_if) return error_at(in, out, ct.begin, "duplicate if clause");
            if (trim(arg).empty()) return error_at(in, out, ct.begin, "empty if expression");
            cl.has_if = true, cl.cond = String(trim(arg));
        } else if (name == "schedule") {
            if (!has_arg) return error_at(in, out, ct.begin, "schedule needs an argument");
            if (kind != Kind::ParallelFor && kind != Kind::For)
                return error_at(in, out, ct.begin, "schedule is not allowed on '#pragma omp " + directive + "'");
            if (!parse_schedule(arg, cl.sched, cl.chunk, err)) return error_at(in, out, ct.begin, err);
        } else if (name == "reduction") {
            if (!has_arg) return error_at(in, out, ct.begin, "reduction needs an argument");
            if (kind != Kind::ParallelFor)
                return error_at(in, out, ct.begin, "reduction is not supported on '#pragma omp " + directive + "': use '#pragma omp parallel for'");
            Reduction r;
            if (!parse_reduction(arg, r, err)) return error_at(in, out, ct.begin, err);
            cl.reductions.push_back(std::move(r));
        } else if (name == "nowait") {
            if (has_arg) return error_at(in, out, ct.begin, "nowait takes no argument");
            if (kind != Kind::ParallelFor && kind != Kind::For && kind != Kind::Single && kind != Kind::Sections)
                return error_at(in, out, ct.begin, "nowait is not allowed here");
            cl.nowait = true;
        } else if (name == "default") {
            if (!has_arg) return error_at(in, out, ct.begin, "default needs an argument");
            if (kind != Kind::Parallel && kind != Kind::ParallelSections)
                return error_at(in, out, ct.begin, "default is only allowed on parallel");
            if (trim(arg) != "shared") return error_at(in, out, ct.begin, "only 'default(shared)' is supported");
        } else if (name == "collapse") {
            if (!has_arg) return error_at(in, out, ct.begin, "collapse needs an argument");
            if (kind != Kind::ParallelFor && kind != Kind::For)
                return error_at(in, out, ct.begin, "collapse is not allowed on '#pragma omp " + directive + "'");
            Vec<Tok> a = lex(arg);
            if (a.size() != 1 || !is_digit(a[0].text[0])) return error_at(in, out, ct.begin, "collapse needs a positive integer");
            long long n = atoll(String(a[0].text).c_str());
            if (n < 1 || n > 8) return error_at(in, out, ct.begin, "collapse needs an integer from 1 to 8");
            cl.collapse = int(n);
        } else if (name == "ordered") {
            if (has_arg) return error_at(in, out, ct.begin, "ordered takes no argument");
            if (kind != Kind::ParallelFor && kind != Kind::For)
                return error_at(in, out, ct.begin, "ordered is not allowed on '#pragma omp " + directive + "'");
            cl.ordered = true;
        } else if (name == "shared") {
            if (!has_arg) return error_at(in, out, ct.begin, "shared needs an argument");
            Vec<String> vars;
            if (!parse_ident_list(arg, vars, err)) return error_at(in, out, ct.begin, err);
        } else if (name == "private" || name == "firstprivate" || name == "lastprivate") {
            if (!has_arg) return error_at(in, out, ct.begin, String(name) + " needs an argument");
            if (name == "lastprivate") {
                if (kind != Kind::ParallelFor && kind != Kind::For && kind != Kind::Sections && kind != Kind::ParallelSections)
                    return error_at(in, out, ct.begin, "lastprivate is not allowed on '#pragma omp " + directive + "'");
            } else if (kind != Kind::Parallel && kind != Kind::ParallelFor && kind != Kind::For && kind != Kind::Sections
                       && kind != Kind::ParallelSections) {
                return error_at(in, out, ct.begin, String(name) + " is not allowed on '#pragma omp " + directive + "'");
            }
            Vec<String> vars;
            if (!parse_ident_list(arg, vars, err)) return error_at(in, out, ct.begin, err);
            for (const String& v : vars)
                add_data_var(cl, v, name == "firstprivate", name == "lastprivate", false);
        } else if (name == "linear") {
            if (!has_arg) return error_at(in, out, ct.begin, "linear needs an argument");
            if (kind != Kind::ParallelFor && kind != Kind::For)
                return error_at(in, out, ct.begin, "linear is not allowed on '#pragma omp " + directive + "'");
            Vec<Tok> a = lex(arg);
            usize colon = SIZE_MAX;
            int depth = 0;
            for (usize j = 0; j < a.size(); ++j) {
                if (a[j].text == "(" || a[j].text == "[" || a[j].text == "{") ++depth;
                else if (a[j].text == ")" || a[j].text == "]" || a[j].text == "}") --depth;
                else if (a[j].text == ":" && depth == 0) { colon = j; break; }
            }
            StringView names = colon == SIZE_MAX ? arg : arg.substr(0, a[colon].begin);
            String step = colon == SIZE_MAX ? String("1") : String(trim(arg.substr(a[colon].end, arg.size() - a[colon].end)));
            if (step.empty()) return error_at(in, out, ct.begin, "linear step is empty");
            Vec<String> vars;
            if (!parse_ident_list(names, vars, err)) return error_at(in, out, ct.begin, err);
            for (const String& v : vars) add_data_var(cl, v, false, true, true, step);
        } else if (name == "copyprivate") {
            if (!has_arg) return error_at(in, out, ct.begin, "copyprivate needs an argument");
            if (kind != Kind::Single) return error_at(in, out, ct.begin, "copyprivate is only allowed on single");
            Vec<String> vars;
            if (!parse_ident_list(arg, vars, err)) return error_at(in, out, ct.begin, err);
            cl.copyprivate.insert(cl.copyprivate.end(), vars.begin(), vars.end());
        } else if (name == "copyin") {
            return error_at(in, out, ct.begin, "copyin requires threadprivate, which is not supported yet");
        } else {
            return error_at(in, out, ct.begin, "clause '" + String(name) + "' is not supported on '#pragma omp " + directive + "'");
        }
    }
    if (cl.collapse > 1 && std::ranges::any_of(cl.data, [](const DataVar& d) { return d.linear; }))
        return error_at(in, out, 0, "linear is not supported with collapse");
    return true;
}

struct LoopLevel {
    String type, var, start, limit, step;
    int cmp = 0;
    bool inclusive = false;
};
struct LoopInfo {
    Vec<LoopLevel> levels;
    String body;
};

bool parse_one_loop(StringView s, LoopLevel& lp, StringView& rest, String& out_err) {
    auto fail = [&](const String& msg) {
        out_err = msg;
        return false;
    };
    if (!s.starts_with("for") || (s.size() > 3 && is_alnum(s[3]))) return fail("expected a 'for' loop after '#pragma omp'");
    usize p = 3;
    while (p < s.size() && is_space(s[p])) ++p;
    if (p >= s.size() || s[p] != '(') return fail("expected '(' after 'for'");
    usize open = p, close = SIZE_MAX;
    int depth = 0;
    for (usize i = open; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    i += 2;
                    continue;
                }
                if (s[i] == q) break;
                ++i;
            }
            continue;
        }
        if (c == '(') ++depth;
        else if (c == ')') {
            if (--depth == 0) {
                close = i;
                break;
            }
        }
    }
    if (close == SIZE_MAX) return fail("missing ')' in 'for' header");
    StringView header = s.substr(open + 1, close - open - 1);
    rest = trim(s.substr(close + 1));
    if (rest.empty()) return fail("missing loop body after '#pragma omp'");
    StringView parts[3];
    usize part_start = 0;
    int part = 0;
    depth = 0;
    for (usize i = 0; i < header.size(); ++i) {
        char c = header[i];
        if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < header.size()) {
                if (header[i] == '\\' && i + 1 < header.size()) {
                    i += 2;
                    continue;
                }
                if (header[i] == q) break;
                ++i;
            }
            continue;
        }
        if (c == '(' || c == '[' || c == '{') ++depth;
        else if (c == ')' || c == ']' || c == '}') --depth;
        else if (c == ';' && depth == 0) {
            if (part >= 2) return fail("'for' header needs three clauses");
            parts[part++] = trim(header.substr(part_start, i - part_start));
            part_start = i + 1;
        }
    }
    if (part != 2) return fail("'for' header needs three clauses");
    parts[part] = trim(header.substr(part_start));
    Vec<Tok> init = lex(parts[0]);
    usize eq = SIZE_MAX;
    depth = 0;
    for (usize i = 0; i < init.size(); ++i) {
        StringView t = init[i].text;
        if (t == "(" || t == "[" || t == "{") ++depth;
        else if (t == ")" || t == "]" || t == "}") --depth;
        else if (t == "=" && depth == 0) {
            eq = i;
            break;
        }
    }
    if (eq == SIZE_MAX || eq == 0 || eq + 1 >= init.size())
        return fail("loop initializer must declare a loop variable, as in 'for (int i = 0; ...)'");
    if (init[eq - 1].text.size() < 1 || !is_ident(init[eq - 1].text))
        return fail("loop variable name must be an identifier");
    if (eq < 2) return fail("loop initializer must declare a type and a variable");
    lp.var = String(init[eq - 1].text);
    lp.type = String(trim(parts[0].substr(init[0].begin, init[eq - 1].begin - init[0].begin)));
    if (lp.type.empty()) return fail("loop initializer needs an explicit variable type");
    if (lp.type == "auto") return fail("loop variable type must be explicit, not 'auto'");
    for (char c : lp.type)
        if (c == '*' || c == '&' || c == '[' || c == ']' || c == '(' || c == ')' || c == ',' || c == '=' || c == ';')
            return fail("unsupported loop variable type '" + lp.type + "'");
    lp.start = String(trim(parts[0].substr(init[eq + 1].begin, init.back().end - init[eq + 1].begin)));
    Vec<Tok> cond = lex(parts[1]);
    if (cond.size() < 3 || cond[0].text != lp.var)
        return fail("canonical loop condition must start with '" + lp.var + "'");
    StringView op = cond[1].text;
    if (op == "<") lp.cmp = 0, lp.inclusive = false;
    else if (op == "<=") lp.cmp = 1, lp.inclusive = true;
    else if (op == ">") lp.cmp = 2, lp.inclusive = false;
    else if (op == ">=") lp.cmp = 3, lp.inclusive = true;
    else return fail("canonical loop condition must use <, <=, > or >=");
    lp.limit = String(trim(parts[1].substr(cond[2].begin, cond.back().end - cond[2].begin)));
    Vec<Tok> incr = lex(parts[2]);
    if (incr.size() == 2) {
        if (incr[0].text == "++" && incr[1].text == lp.var) lp.step = "1";
        else if (incr[0].text == lp.var && incr[1].text == "++") lp.step = "1";
        else if (incr[0].text == "--" && incr[1].text == lp.var) lp.step = "-1";
        else if (incr[0].text == lp.var && incr[1].text == "--") lp.step = "-1";
        else return fail("canonical loop increment must be ++i, i++, --i or i--");
    } else if (incr.size() >= 3 && incr[0].text == lp.var && (incr[1].text == "+=" || incr[1].text == "-=")) {
        StringView e = trim(parts[2].substr(incr[2].begin, incr.back().end - incr[2].begin));
        if (e.empty()) return fail("empty loop increment");
        lp.step = incr[1].text == "+=" ? String(e) : "-( " + String(e) + " )";
    } else {
        return fail("canonical loop increment must be ++i, i++, --i, i--, i += k or i -= k");
    }
    return true;
}

bool strip_wrapping_block(StringView& s) {
    s = trim(s);
    if (s.empty() || s[0] != '{') return false;
    int depth = 0;
    for (usize i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    i += 2;
                    continue;
                }
                if (s[i] == q) break;
                ++i;
            }
            continue;
        }
        if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) {
            if (trim(s.substr(i + 1)).empty()) {
                s = trim(s.substr(1, i - 1));
                return true;
            }
            return false;
        }
    }
    return false;
}

bool contains_ident(StringView s, const String& name) {
    for (char c : s) (void)c;
    Vec<Tok> t = lex(s);
    for (const Tok& x : t)
        if (x.text == StringView(name)) return true;
    return false;
}

bool parse_for(const StatementPragmaIn& in, Out& out, LoopInfo& lp, int collapse, bool ordered) {
    StringView rest = trim(in.statement);
    for (int depth = 0; depth < collapse; ++depth) {
        if (depth) strip_wrapping_block(rest);
        LoopLevel lv;
        StringView next;
        String err;
        if (!parse_one_loop(rest, lv, next, err)) return error_at(in, out, 0, err);
        if (depth) {
            for (int outer = 0; outer < depth; ++outer) {
                const LoopLevel& o = lp.levels[outer];
                if (contains_ident(lv.start, o.var) || contains_ident(lv.limit, o.var) || contains_ident(lv.step, o.var))
                    return error_at(in, out, 0, "with 'collapse', inner loop bounds must not depend on outer loop variables");
            }
        }
        lp.levels.push_back(std::move(lv));
        rest = next;
    }
    if (collapse > 1) {
        while (strip_wrapping_block(rest)) {}
        if (rest.starts_with("for") && (rest.size() == 3 || !is_alnum(rest[3])))
            return error_at(in, out, 0, "collapse count is smaller than the number of nested loops");
    }
    lp.body = String(rest);
    return true;
}

String type_of(const String& v) { return "__typeof__(" + v + ")"; }

String ident_expr(const String& op, const String& v) {
    String T = type_of(v);
    if (op == "*") return "(( " + T + ")1)";
    if (op == "&") return "(~(( " + T + ")0))";
    if (op == "min") {
        return "(((" + T + ")-1 < 0) ? ((" + T + ")((~0ULL) >> (sizeof(unsigned long long) * 8 - sizeof(" + T + ") * 8 + 1))) : ((" + T + ")(~0ULL)))";
    }
    if (op == "max") {
        return "(((" + T + ")-1 < 0) ? (-((" + T + ")((~0ULL) >> (sizeof(unsigned long long) * 8 - sizeof(" + T + ") * 8 + 1))) - 1) : ((" + T + ")0))";
    }
    return "((" + T + ")0)";
}

String combine_stmt(const String& op, const String& var, const String& arr, const String& idx) {
    String src = arr + "[" + idx + "]";
    if (op == "+") return var + " = " + var + " + " + src + "; ";
    if (op == "-") return var + " = " + var + " - " + src + "; ";
    if (op == "*") return var + " = " + var + " * " + src + "; ";
    if (op == "&") return var + " = " + var + " & " + src + "; ";
    if (op == "|") return var + " = " + var + " | " + src + "; ";
    if (op == "^") return var + " = " + var + " ^ " + src + "; ";
    if (op == "&&") return var + " = (" + type_of(var) + ")(" + var + " && " + src + "); ";
    if (op == "||") return var + " = (" + type_of(var) + ")(" + var + " || " + src + "); ";
    if (op == "min") return "if (" + src + " < " + var + ") " + var + " = " + src + "; ";
    return "if (" + var + " < " + src + ") " + var + " = " + src + "; ";
}

bool data_is_loop_var(const DataVar& d, const LoopInfo* lp) {
    if (!lp) return false;
    for (const LoopLevel& lv : lp->levels)
        if (lv.var == d.name) return true;
    return false;
}

String data_outer_decls(const Clauses& cl, const String& id, const LoopInfo* lp) {
    String code;
    for (const DataVar& d : cl.data) {
        String T = type_of(d.name), v = d.name;
        if (d.first)
            code += T + " __omp_fp_" + id + "_" + v + " = " + v + "; ";
        if (d.linear) {
            (void)lp;
            code += T + " __omp_lin_orig_" + id + "_" + v + " = " + v + "; ";
            code += T + "* __omp_lin_ptr_" + id + "_" + v + " = &(" + v + "); ";
        } else if (d.last) {
            code += T + "* __omp_last_" + id + "_" + v + " = &(" + v + "); ";
        }
    }
    return code;
}

String data_thread_shadow(const Clauses& cl, const String& id, const LoopInfo* lp) {
    String code;
    for (const DataVar& d : cl.data) {
        if (d.linear) continue;
        if (data_is_loop_var(d, lp)) continue;
        String T = type_of(d.name), v = d.name;
        if (d.first)
            code += T + " " + v + " = __omp_fp_" + id + "_" + v + "; ";
        else
            code += T + " " + v + "; ";
    }
    return code;
}

String data_inner_linear(const Clauses& cl, const String& id, const LoopInfo* lp) {
    String code;
    for (const DataVar& d : cl.data) {
        if (!d.linear || data_is_loop_var(d, lp)) continue;
        String T = type_of(d.name), v = d.name;
        code += T + " " + v + " = (" + T + ")(__omp_lin_orig_" + id + "_" + v + " + (__omp_k_" + id
            + " * (" + d.step + "))); (void)" + v + "; ";
    }
    return code;
}

String data_last_updates(const Clauses& cl, const String& id, const LoopInfo* lp, const String& last_cond,
                         const String& total) {
    String code;
    for (const DataVar& d : cl.data) {
        String T = type_of(d.name), v = d.name;
        if (d.linear) {
            code += "if (" + last_cond + ") *__omp_lin_ptr_" + id + "_" + v + " = (" + T + ")(__omp_lin_orig_" + id
                + "_" + v + " + ((" + total + ") * (" + d.step + "))); ";
        } else if (d.last) {
            code += "if (" + last_cond + ") *__omp_last_" + id + "_" + v + " = ";
            if (lp && lp->levels.size() == 1 && lp->levels[0].var == v)
                code += "(" + T + ")(__omp_first_" + id + "_0 + __omp_count_" + id + "_0 * __omp_step_" + id + "_0); ";
            else
                code += v + "; ";
        }
    }
    return code;
}

String emit_loop_code(const StatementPragmaIn& in, const LoopInfo& lp, const Clauses& cl, bool parallel, Out& out) {
    u64 site = pragma_site(in);
    String id = num(site);
    String code = "{ ";
    String auto_kw = in.cxx ? "auto" : "__auto_type";
    String nt = cl.has_nt ? cl.nt : String("0");
    String cond = cl.has_if ? cl.cond : String("1");
    String sched = num(u64(cl.sched));
    String chunk = cl.chunk.empty() ? String("0") : cl.chunk;
    String body;
    if (parallel) {
        code += "int __omp_threads_" + id + " = __ftl_omp_resolve_threads((" + nt + "), (" + cond + ")); ";
        for (usize i = 0; i < cl.reductions.size(); ++i)
            for (const String& v : cl.reductions[i].vars) {
                code += type_of(v) + " __omp_red_" + id + "_" + num(i) + "_" + v + "[__omp_threads_" + id + "]; ";
                code += "for (int __omp_ri_" + id + " = 0; __omp_ri_" + id + " < __omp_threads_" + id
                    + "; ++__omp_ri_" + id + ") __omp_red_" + id + "_" + num(i) + "_" + v + "[__omp_ri_" + id + "] = "
                    + ident_expr(cl.reductions[i].op, v) + "; ";
            }
    }
    String pre;
    for (usize i = 0; i < lp.levels.size(); ++i) {
        const LoopLevel& lv = lp.levels[i];
        pre += "long long __omp_first_" + id + "_" + num(i) + " = (long long)(" + lv.start + "); ";
        pre += "long long __omp_limit_" + id + "_" + num(i) + " = (long long)(" + lv.limit + "); ";
        pre += "long long __omp_step_" + id + "_" + num(i) + " = (long long)(" + lv.step + "); ";
        pre += "long long __omp_count_" + id + "_" + num(i) + " = __ftl_omp_iterations(__omp_first_" + id + "_" + num(i)
            + ", __omp_limit_" + id + "_" + num(i) + ", __omp_step_" + id + "_" + num(i) + ", " + num(u64(lv.cmp)) + ", "
            + (lv.inclusive ? "1" : "0") + "); ";
    }
    String total = "__omp_count_" + id + "_0";
    for (usize i = 1; i < lp.levels.size(); ++i) total += " * __omp_count_" + id + "_" + num(i);
    String d_outer = data_outer_decls(cl, id, &lp);
    String d_shadow = data_thread_shadow(cl, id, &lp);
    String d_lin = data_inner_linear(cl, id, &lp);
    String d_last = data_last_updates(cl, id, &lp, "__omp_k_" + id + " == (" + total + ") - 1", total);
    String decls;
    for (usize i = cl.reductions.size(); i-- > 0;)
        for (const String& v : cl.reductions[i].vars)
            decls += type_of(v) + " " + v + " = __omp_red_" + id + "_" + num(i) + "_" + v + "[__ftl_omp_thread_num()]; ";
    String stores;
    for (usize i = cl.reductions.size(); i-- > 0;)
        for (const String& v : cl.reductions[i].vars)
            stores += "__omp_red_" + id + "_" + num(i) + "_" + v + "[__ftl_omp_thread_num()] = " + v + "; ";
    String loop_code;
    loop_code += "struct __ftl_omp_loop __omp_l_" + id + "; ";
    loop_code += "__ftl_omp_loop_schedule(&__omp_l_" + id + ", " + num(site) + "ull, " + sched + ", (" + chunk + "), "
        + (cl.ordered ? "1" : "0") + ", " + (cl.nowait ? "1" : "0") + "); ";
    loop_code += "__ftl_omp_loop_start(&__omp_l_" + id + ", " + total + "); ";
    loop_code += "while (__ftl_omp_loop_next(&__omp_l_" + id + ")) { ";
    loop_code += "for (long long __omp_k_" + id + " = __omp_l_" + id + ".begin; __omp_k_" + id + " < __omp_l_" + id
        + ".end; ++__omp_k_" + id + ") { ";
    if (lp.levels.size() == 1) {
        const LoopLevel& lv = lp.levels[0];
        loop_code += lv.type + " " + lv.var + " = (" + lv.type + ")(__omp_first_" + id + "_0 + __omp_k_" + id
            + " * __omp_step_" + id + "_0); (void)" + lv.var + "; ";
    } else {
        loop_code += "long long __omp_r_" + id + " = __omp_k_" + id + "; ";
        for (usize j = lp.levels.size(); j-- > 0;) {
            loop_code += "long long __omp_idx_" + id + "_" + num(j) + " = __omp_r_" + id + " % __omp_count_" + id + "_"
                + num(j) + "; __omp_r_" + id + " /= __omp_count_" + id + "_" + num(j) + "; ";
        }
        for (usize j = 0; j < lp.levels.size(); ++j) {
            const LoopLevel& lv = lp.levels[j];
            loop_code += lv.type + " " + lv.var + " = (" + lv.type + ")(__omp_first_" + id + "_" + num(j) + " + __omp_idx_"
                + id + "_" + num(j) + " * __omp_step_" + id + "_" + num(j) + "); (void)" + lv.var + "; ";
        }
    }
    if (!d_lin.empty()) loop_code += d_lin;
    if (cl.ordered) loop_code += "__ftl_omp_iteration(&__omp_l_" + id + ", __omp_k_" + id + "); ";
    loop_code += lp.body + " ";
    if (!d_last.empty()) loop_code += d_last;
    if (cl.ordered) loop_code += "__ftl_omp_iteration_end(&__omp_l_" + id + "); ";
    loop_code += "} } __ftl_omp_loop_end(&__omp_l_" + id + "); ";
    if (parallel) {
        code += pre;
        code += d_outer;
        code += auto_kw + " __omp_fn_" + id + " = " + (in.cxx ? "[&]() { " : "[&] { ");
        code += decls;
        code += d_shadow;
        code += loop_code;
        code += stores;
        code += "}; ";
        code += "typedef __typeof__(__omp_fn_" + id + ") __omp_fn_" + id + "_t; ";
        code += "__ftl_omp_run_team(__omp_threads_" + id + ", [](void* __omp_p_" + id + ") { (*((__omp_fn_" + id
            + "_t*)__omp_p_" + id + "))(); }, &__omp_fn_" + id + "); ";
        for (usize i = 0; i < cl.reductions.size(); ++i)
            for (const String& v : cl.reductions[i].vars) {
                code += "for (int __omp_r_" + id + " = 0; __omp_r_" + id + " < __omp_threads_" + id + "; ++__omp_r_" + id
                    + ") " + combine_stmt(cl.reductions[i].op, v,
                                           "__omp_red_" + id + "_" + num(i) + "_" + v, "__omp_r_" + id) + " ";
            }
    } else {
        code += pre;
        code += d_outer;
        code += d_shadow;
        code += loop_code;
    }
    code += "}";
    out.code(code, 0);
    return code;
}

bool emit_atomic(const StatementPragmaIn& in, const Clauses& cl, Out& out) {
    StringView s = trim(in.statement);
    Vec<Tok> t = lex(s);
    if (!t.empty() && t.back().text == ";") t.pop_back();
    auto err = [&](const String& msg) { return error_at(in, out, 0, msg); };
    auto span = [&](usize a, usize b) { return String(trim(s.substr(t[a].begin, t[b].end - t[a].begin))); };
    if (t.empty()) return err("empty statement after '#pragma omp atomic'");
    if (cl.atom_mode == 1 || cl.atom_mode == 2) {
        usize eq = SIZE_MAX;
        int depth = 0;
        for (usize i = 0; i < t.size(); ++i) {
            const StringView x = t[i].text;
            if (x == "(" || x == "[" || x == "{") ++depth;
            else if (x == ")" || x == "]" || x == "}") --depth;
            else if (x == "=" && depth == 0) { eq = i; break; }
        }
        if (eq == SIZE_MAX || eq == 0 || eq + 1 >= t.size())
            return err(cl.atom_mode == 1 ? "'#pragma omp atomic read' expects 'var = atomic_var'"
                                          : "'#pragma omp atomic write' expects 'atomic_var = value'");
        String dst = span(0, eq - 1), src = span(eq + 1, t.size() - 1);
        if (cl.atom_mode == 1) out.code(dst + " = __atomic_load_n(&(" + src + "), 5);", 0);
        else out.code("__atomic_store_n(&(" + dst + "), (" + src + "), 5);", 0);
        return true;
    }
    // Increment/decrement: postfix or prefix ++/--.
    for (usize i = 0; i < t.size(); ++i) {
        if (t[i].text != "++" && t[i].text != "--") continue;
        String target;
        if (i == 0) target = span(1, t.size() - 1);
        else if (i + 1 == t.size()) target = span(0, i - 1);
        else return err("this statement has no form that '#pragma omp atomic' allows");
        if (target.empty()) return err("atomic operator needs an lvalue");
        out.code("(void)__atomic_fetch_" + String(t[i].text == "++" ? "add" : "sub") + "(&(" + target + "), 1, 5);", 0);
        return true;
    }
    // Compound assignment (target op= value), including subscript/member targets.
    static constexpr const char* compound[] = {"+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="};
    for (usize i = 1; i < t.size(); ++i) {
        bool is = false;
        for (const char* c : compound) is |= t[i].text == StringView(c);
        if (!is) continue;
        String target = span(0, i - 1), value = span(i + 1, t.size() - 1);
        if (target.empty() || value.empty()) return err("malformed atomic assignment");
        const StringView op = t[i].text;
        if (op == "+=" || op == "-=" || op == "&=" || op == "|=" || op == "^=") {
            String fn = op == "+=" ? "add" : op == "-=" ? "sub" : op == "&=" ? "and" : op == "|=" ? "or" : "xor";
            out.code("(void)__atomic_fetch_" + fn + "(&(" + target + "), (" + value + "), 5);", 0);
        } else {
            String bin = String(op.substr(0, 1));
            String T = type_of(target);
            out.code("{ " + T + "* __omp_a = &(" + target + "); " + T + " __omp_old = __atomic_load_n(__omp_a, 5), __omp_new; "
                     "for (;;) { __omp_new = __omp_old " + bin + " (" + value + "); if (__atomic_compare_exchange_n(__omp_a, "
                     "&__omp_old, __omp_new, 0, 5, 5)) break; } }", 0);
        }
        return true;
    }
    // Assignment update: atomic_var = expression, with the old value read atomically.
    usize eq = SIZE_MAX;
    int depth = 0;
    for (usize i = 0; i < t.size(); ++i) {
        const StringView x = t[i].text;
        if (x == "(" || x == "[" || x == "{") ++depth;
        else if (x == ")" || x == "]" || x == "}") --depth;
        else if (x == "=" && depth == 0) { eq = i; break; }
    }
    if (eq != SIZE_MAX && eq > 0 && eq + 1 < t.size()) {
        String target = span(0, eq - 1), rhs = span(eq + 1, t.size() - 1);
        String T = type_of(target);
        String r2;
        for (usize k = eq + 1; k < t.size(); ++k) {
            StringView x = t[k].text;
            if (!r2.empty()) r2 += " ";
            if (x == target) r2 += "__omp_old";
            else r2 += String(s.substr(t[k].begin, t[k].end - t[k].begin));
        }
        out.code("{ " + T + "* __omp_a = &(" + target + "); " + T + " __omp_old = __atomic_load_n(__omp_a, 5), __omp_new; "
                 "for (;;) { __omp_new = (" + T + ")(" + r2 + "); if (__atomic_compare_exchange_n(__omp_a, &__omp_old, "
                 "__omp_new, 0, 5, 5)) break; } }", 0);
        return true;
    }
    return err("this statement has no form that '#pragma omp atomic' allows");
}

bool extract_sections(const StatementPragmaIn& in, StringView stmt, Vec<String>& bodies, Out& out) {
    StringView s = trim(stmt);
    while (strip_wrapping_block(s)) {}
    const String begin = "__ftl_omp_section_begin";
    const String end = "__ftl_omp_section_end";
    usize pos = 0;
    while (pos < s.size()) {
        usize b = s.find(begin, pos);
        if (b == StringView::npos) break;
        usize bq = s.find(';', b);
        if (bq == StringView::npos) break;
        usize e = s.find(end, bq + 1);
        if (e == StringView::npos) {
            error_at(in, out, 0, "'#pragma omp section' needs a matching section body");
            return false;
        }
        StringView body = trim(s.substr(bq + 1, e - bq - 1));
        if (!body.empty()) bodies.push_back(String(body));
        usize eq = s.find(';', e);
        pos = eq == StringView::npos ? s.size() : eq + 1;
    }
    if (bodies.empty()) {
        error_at(in, out, 0, "'#pragma omp sections' needs at least one '#pragma omp section'");
        return false;
    }
    return true;
}

void emit_sections(const StatementPragmaIn& in, const Vec<String>& bodies, const Clauses& cl, bool parallel, Out& out) {
    u64 site = pragma_site(in);
    String id = num(site);
    String code = "{ ";
    String auto_kw = in.cxx ? "auto" : "__auto_type";
    String nt = cl.has_nt ? cl.nt : String("0");
    String cond = cl.has_if ? cl.cond : String("1");
    String d_outer = data_outer_decls(cl, id, nullptr);
    String d_shadow = data_thread_shadow(cl, id, nullptr);
    String d_last = data_last_updates(cl, id, nullptr, "__omp_k_" + id + " == " + num(bodies.size() - 1),
                                     num(bodies.size()));
    String inner;
    inner += "long long __omp_tid_" + id + " = __ftl_omp_thread_num(); ";
    inner += "struct __ftl_omp_loop __omp_l_" + id + "; ";
    inner += "__ftl_omp_loop_schedule(&__omp_l_" + id + ", " + num(site) + "ull, 1, 1, 0, " + (cl.nowait ? "1" : "0") + "); ";
    inner += "__ftl_omp_loop_start(&__omp_l_" + id + ", " + num(bodies.size()) + "); ";
    inner += "while (__ftl_omp_loop_next(&__omp_l_" + id + ")) { ";
    inner += "for (long long __omp_k_" + id + " = __omp_l_" + id + ".begin; __omp_k_" + id + " < __omp_l_" + id
        + ".end; ++__omp_k_" + id + ") { switch (__omp_k_" + id + ") { ";
    for (usize i = 0; i < bodies.size(); ++i)
        inner += "case " + num(i) + ": { " + bodies[i] + " " + d_last + " } break; ";
    inner += "default: break; } } } __ftl_omp_loop_end(&__omp_l_" + id + "); ";
    if (parallel) {
        code += "int __omp_threads_" + id + " = __ftl_omp_resolve_threads((" + nt + "), (" + cond + ")); ";
        code += d_outer;
        code += auto_kw + " __omp_fn_" + id + " = " + (in.cxx ? "[&]() { " : "[&] { ") + d_shadow + inner + " }; ";
        code += "typedef __typeof__(__omp_fn_" + id + ") __omp_fn_" + id + "_t; ";
        code += "__ftl_omp_run_team(__omp_threads_" + id + ", [](void* __omp_p_" + id + ") { (*((__omp_fn_" + id
            + "_t*)__omp_p_" + id + "))(); }, &__omp_fn_" + id + "); ";
    } else {
        code += d_outer + d_shadow + inner;
    }
    code += "}";
    out.code(code, 0);
}

void statement_pragma(const StatementPragmaIn& in, Out& out) {
    Kind kind = Kind::Parallel;
    Clauses cl;
    String directive;
    if (!parse_directive(in, out, kind, cl, directive)) return;
    StringView stmt = trim(in.statement);
    if (kind == Kind::Barrier) {
        out.code("__ftl_omp_barrier();", 0);
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Flush) {
        out.code("__ftl_omp_flush();", 0);
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Simd) {
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Ordered) {
        out.code("__ftl_omp_ordered();", 0);
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Section) {
        out.code("__ftl_omp_section_begin; " + String(stmt) + " __ftl_omp_section_end;", 0);
        return;
    }
    if (kind == Kind::Sections || kind == Kind::ParallelSections) {
        Vec<String> bodies;
        if (!extract_sections(in, stmt, bodies, out)) return;
        emit_sections(in, bodies, cl, kind == Kind::ParallelSections, out);
        return;
    }
    if (kind == Kind::ParallelFor || kind == Kind::For) {
        LoopInfo lp;
        if (!parse_for(in, out, lp, cl.collapse, cl.ordered)) return;
        emit_loop_code(in, lp, cl, kind == Kind::ParallelFor, out);
        return;
    }
    if (kind == Kind::Parallel) {
        String id = num(pragma_site(in));
        String nt = cl.has_nt ? cl.nt : String("0");
        String cond = cl.has_if ? cl.cond : String("1");
        String auto_kw = in.cxx ? "auto" : "__auto_type";
        String code = "{ int __omp_threads_" + id + " = __ftl_omp_resolve_threads((" + nt + "), (" + cond + ")); ";
        code += data_outer_decls(cl, id, nullptr);
        code += auto_kw + " __omp_fn_" + id + " = " + (in.cxx ? "[&]() " : "[&] ");
        if (!stmt.empty() && stmt[0] == '{') code += "{ " + data_thread_shadow(cl, id, nullptr) + String(stmt.substr(1));
        else code += "{ " + data_thread_shadow(cl, id, nullptr) + String(stmt) + " }";
        code += "; typedef __typeof__(__omp_fn_" + id + ") __omp_fn_" + id + "_t; ";
        code += "__ftl_omp_run_team(__omp_threads_" + id + ", [](void* __omp_p_" + id + ") { (*((__omp_fn_" + id
            + "_t*)__omp_p_" + id + "))(); }, &__omp_fn_" + id + "); }";
        out.code(code, 0);
        return;
    }
    if (kind == Kind::Critical) {
        String id = num(pragma_site(in));
        String name = cl.critical_name.empty() ? String("default") : cl.critical_name;
        String code = "{ void* __omp_lock_" + id + " = __ftl_omp_critical_lock(\"" + name + "\"); __ftl_omp_mutex_lock(__omp_lock_"
            + id + "); " + String(stmt) + " __ftl_omp_mutex_unlock(__omp_lock_" + id + "); }";
        out.code(code, 0);
        return;
    }
    if (kind == Kind::Atomic) {
        emit_atomic(in, cl, out);
        return;
    }
    if (kind == Kind::Single || kind == Kind::Master) {
        String id = num(pragma_site(in));
        String code = "{ if (__ftl_omp_thread_num() == 0) { " + String(stmt) + " } ";
        if (kind == Kind::Single)
            for (const String& v : cl.copyprivate) {
                code += "if (__ftl_omp_thread_num() == 0) __ftl_omp_bcast_set((void*)&(" + v + ")); ";
                code += "__ftl_omp_barrier(); ";
                code += "if (__ftl_omp_thread_num() != 0) " + v + " = *(" + type_of(v) + "*)__ftl_omp_bcast_get(); ";
                code += "__ftl_omp_barrier(); ";
            }
        if (kind == Kind::Single && !cl.nowait) code += "__ftl_omp_barrier(); ";
        code += "}";
        out.code(code, id.empty() ? 0 : 0);
        return;
    }
}

const char* omp_header = R"OMP(#pragma once
#ifndef _OPENMP
#define _OPENMP 201511
#endif
typedef struct { int __lock; } omp_lock_t;
typedef struct { int __lock, __depth; const void* __owner; } omp_nest_lock_t;
static inline int omp_get_thread_num(void) { return __ftl_omp_thread_num(); }
static inline int omp_get_num_threads(void) { return __ftl_omp_team_size(); }
static inline int omp_get_max_threads(void) { return __ftl_omp_max_threads(); }
static inline void omp_set_num_threads(int n) { __ftl_omp_set_num_threads(n); }
static inline int omp_get_num_procs(void) { return __ftl_omp_num_procs(); }
static inline int omp_get_thread_limit(void) { return __ftl_omp_thread_limit(); }
static inline int omp_in_parallel(void) { return __ftl_omp_in_parallel(); }
static inline int omp_get_level(void) { return __ftl_omp_get_level(); }
static inline int omp_get_active_level(void) { return __ftl_omp_get_active_level(); }
static inline int omp_get_max_active_levels(void) { return __ftl_omp_max_active_levels(); }
static inline void omp_set_max_active_levels(int n) { __ftl_omp_set_max_active_levels(n); }
static inline int omp_get_supported_active_levels(void) { return 16; }
static inline int omp_get_nested(void) { return __ftl_omp_get_nested(); }
static inline void omp_set_nested(int n) { __ftl_omp_set_nested(n); }
static inline int omp_get_ancestor_thread_num(int level) { return __ftl_omp_ancestor_thread_num(level); }
static inline int omp_get_team_size(int level) { return __ftl_omp_ancestor_team_size(level); }
static inline int omp_get_num_teams(void) { return __ftl_omp_num_teams(); }
static inline int omp_get_team_num(void) { return __ftl_omp_team_num(); }
static inline int omp_get_num_places(void) { return __ftl_omp_num_places(); }
static inline int omp_get_cancellation(void) { return __ftl_omp_get_cancellation(); }
static inline int omp_in_final(void) { return __ftl_omp_in_final(); }
static inline int omp_get_max_task_priority(void) { return __ftl_omp_max_task_priority(); }
static inline int omp_get_proc_bind(void) { return __ftl_omp_proc_bind(); }
static inline int omp_get_num_devices(void) { return 0; }
static inline int omp_get_default_device(void) { return 0; }
static inline void omp_set_default_device(int n) { (void)n; }
static inline int omp_get_initial_device(void) { return 0; }
static inline int omp_is_initial_device(void) { return 1; }
static inline int omp_get_dynamic(void) { return __ftl_omp_get_dynamic(); }
static inline void omp_set_dynamic(int n) { __ftl_omp_set_dynamic(n); }
typedef enum { omp_sched_static = 1, omp_sched_dynamic = 2, omp_sched_guided = 3, omp_sched_auto = 4 } omp_sched_t;
static inline void omp_set_schedule(omp_sched_t k, int chunk) {
    int kind = k == omp_sched_auto ? 4 : (int)k - 1;
    __ftl_omp_set_schedule(kind, chunk);
}
static inline void omp_get_schedule(omp_sched_t* k, int* chunk) {
    int kind = __ftl_omp_get_schedule_kind();
    *k = kind == 4 ? omp_sched_auto : (omp_sched_t)(kind + 1);
    *chunk = (int)__ftl_omp_get_schedule_chunk();
}
static inline double omp_get_wtime(void) { return __ftl_omp_wtime(); }
static inline double omp_get_wtick(void) { return __ftl_omp_wtick(); }
static inline void omp_init_lock(omp_lock_t* l) { __ftl_omp_init_lock(&l->__lock); }
static inline void omp_destroy_lock(omp_lock_t* l) { (void)l; }
static inline void omp_set_lock(omp_lock_t* l) { __ftl_omp_spin_lock(&l->__lock); }
static inline void omp_unset_lock(omp_lock_t* l) { __ftl_omp_spin_unlock(&l->__lock); }
static inline int omp_test_lock(omp_lock_t* l) { return __ftl_omp_spin_trylock(&l->__lock); }
static inline void omp_init_nest_lock(omp_nest_lock_t* l) { l->__lock = 0; l->__depth = 0; l->__owner = 0; }
static inline void omp_destroy_nest_lock(omp_nest_lock_t* l) { (void)l; }
static inline void omp_set_nest_lock(omp_nest_lock_t* l) { ++l->__depth; }
static inline void omp_unset_nest_lock(omp_nest_lock_t* l) { --l->__depth; }
static inline int omp_test_nest_lock(omp_nest_lock_t* l) { return ++l->__depth; }
)OMP";

void include_omp(const Plugin::IncludeIn& in, Plugin::IncludeOut& out) {
    if (in.name != "omp.h") {
        out.error(0, "unknown omp header '" + String(in.name) + "'");
        return;
    }
    String path = temp_root() + "/lzcc-omp.h";
    String have;
    if (!read_regular_file(path, have) || have != omp_header) {
        if (int err = write_file_atomically(path, omp_header)) {
            out.error(0, "cannot write the omp header: " + String(std::strerror(err)));
            return;
        }
    }
    out.path = path;
}

} // namespace

} // namespace Ftl::Plugins::Omp

FTLC_PLUGIN({.name = "omp",
             .support = Ftl::Plugins::Omp::support,
             .pragmas = {"omp"},
             .statement_pragmas = {"omp"},
             .statement_pragma = Ftl::Plugins::Omp::statement_pragma,
             .include_prefixes = {"omp.h"},
             .include = Ftl::Plugins::Omp::include_omp,
             .support_headers = {"pthread.h", "stdlib.h", "string.h", "unistd.h", "sched.h", "time.h"},
             .support_headers_c = {"pthread.h", "stdlib.h", "string.h", "unistd.h", "sched.h", "time.h"}});
