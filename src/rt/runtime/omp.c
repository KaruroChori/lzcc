// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// CPU OpenMP runtime used by the omp plugin. It lives in the shared runtime so all
// translation units in a program use one thread pool and one state per thread.
struct __ftl_omp_rt_slot {
    unsigned long long id;
    long long count, next, turn;
};
struct __ftl_omp_rt_team {
    int n;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int arrived, gen, initialized;
    long long turn_next;
    int loop_count;
    void* bcast;
    struct __ftl_omp_rt_team* parent;
    int level, active;
    struct __ftl_omp_rt_slot loops[32];
};
struct __ftl_omp_rt_loop {
    long long count, begin, end, chunk;
    int kind, ordered, nowait, started;
    unsigned long long site;
    struct __ftl_omp_rt_slot* slot;
    struct __ftl_omp_rt_team* team;
    long long ordered_at;
};
struct __ftl_omp_rt_state {
    struct __ftl_omp_rt_team* team;
    struct __ftl_omp_rt_loop* loop;
    int id, size, depth;
    int req_threads, dyn, kind;
    long long chunk;
    int max_levels;
    int anc_id[16];
    int anc_size[16];
};
static struct __ftl_omp_rt_state* __ftl_omp_state_get(void);
static pthread_key_t __ftl_omp_key;
static pthread_once_t __ftl_omp_once = 0;
static void __ftl_omp_state_free(void* p) { free(p); }
static void __ftl_omp_key_init(void) { pthread_key_create(&__ftl_omp_key, __ftl_omp_state_free); }
static struct __ftl_omp_rt_state* __ftl_omp_state_get(void) {
    struct __ftl_omp_rt_state* s;
    pthread_once(&__ftl_omp_once, __ftl_omp_key_init);
    s = (struct __ftl_omp_rt_state*)pthread_getspecific(__ftl_omp_key);
    if (!s) {
        s = (struct __ftl_omp_rt_state*)calloc(1, sizeof(*s));
        s->anc_size[0] = 1;
        pthread_setspecific(__ftl_omp_key, s);
    }
    return s;
}
static int __ftl_omp_hw_threads(void) {
    long n = sysconf(84);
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
int __ftl_omp_resolve_threads(int nt, int cond) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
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
static void __ftl_omp_schedule_env(int* kind, long long* chunk) {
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
struct __ftl_omp_rt_run_ctx {
    void (*fn)(void*);
    void* ctx;
    struct __ftl_omp_rt_team* team;
};
struct __ftl_omp_rt_nested_arg {
    void (*fn)(void*);
    void* ctx;
    struct __ftl_omp_rt_team* team;
    int id, size;
    int anc_id[16];
    int anc_size[16];
};
static void* __ftl_omp_nested_worker(void* p) {
    struct __ftl_omp_rt_nested_arg* a = (struct __ftl_omp_rt_nested_arg*)p;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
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
struct __ftl_omp_rt_pool {
    pthread_mutex_t mu;
    pthread_cond_t start_cv, done_cv;
    pthread_t workers[255];
    int nworkers;
    unsigned long long gen, done, need;
    void (*fn)(void*, int, int);
    void* ctx;
    int stop;
};
static struct __ftl_omp_rt_pool __ftl_omp_pool = {
    {0}, {0}, {0}, {0}, 0, 0, 0, 0, 0, 0, 0
};
static pthread_mutex_t __ftl_omp_run_lock = {0};
static void __ftl_omp_trampoline(void* p, int id, int size) {
    struct __ftl_omp_rt_run_ctx* rc = (struct __ftl_omp_rt_run_ctx*)p;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_team* old_team = s->team;
    int old_id = s->id, old_size = s->size;
    s->team = rc->team, s->id = id, s->size = size;
    rc->fn(rc->ctx);
    s->team = old_team, s->id = old_id, s->size = old_size;
}
static void* __ftl_omp_worker(void* arg) {
    int id = (int)(long)arg;
    struct __ftl_omp_rt_pool* p = &__ftl_omp_pool;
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
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    if (requested < 1) requested = 1;
    if (requested > 256) requested = 256;
    struct __ftl_omp_rt_team* parent = s->team;
    int parent_active = parent ? parent->active : 0;
    int max_levels = s->max_levels > 0 ? s->max_levels : __ftl_omp_env_max_active();
    int allowed = parent ? parent_active < max_levels : 1;
    if (requested <= 1 || !allowed) {
        struct __ftl_omp_rt_team one;
        struct __ftl_omp_rt_team* old_team = s->team;
        int old_id = s->id, old_size = s->size;
        one.n = 1, one.parent = parent, one.level = (parent ? parent->level : 0) + 1, one.active = parent_active;
        s->team = &one, s->id = 0, s->size = 1;
        if (one.level < 16) s->anc_id[one.level] = 0, s->anc_size[one.level] = 1;
        fn(ctx);
        s->team = old_team, s->id = old_id, s->size = old_size;
        return;
    }
    if (parent) {
        struct __ftl_omp_rt_team team;
        team.n = requested, team.arrived = 0, team.gen = 0, team.loop_count = 0, team.turn_next = 0, team.bcast = 0;
        team.parent = parent, team.level = parent->level + 1, team.active = parent_active + 1;
        team.initialized = 1;
        pthread_mutex_init(&team.mu, 0);
        pthread_cond_init(&team.cv, 0);
        struct __ftl_omp_rt_nested_arg* args = (struct __ftl_omp_rt_nested_arg*)calloc((size_t)requested, sizeof(*args));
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
        struct __ftl_omp_rt_team* old_team = s->team;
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
    struct __ftl_omp_rt_pool* p = &__ftl_omp_pool;
    pthread_mutex_lock(&p->mu);
    while (p->nworkers < requested - 1) {
        int id = p->nworkers + 1;
        if (pthread_create(&p->workers[p->nworkers], 0, __ftl_omp_worker, (void*)(long)id) != 0) break;
        p->nworkers++;
    }
    int actual = p->nworkers + 1;
    if (actual > requested) actual = requested;
    pthread_mutex_unlock(&p->mu);
    struct __ftl_omp_rt_team team;
    team.n = actual, team.arrived = 0, team.gen = 0, team.loop_count = 0, team.turn_next = 0, team.bcast = 0;
    team.parent = 0, team.level = 1, team.active = actual > 1 ? 1 : 0;
    team.initialized = 1;
    pthread_mutex_init(&team.mu, 0);
    pthread_cond_init(&team.cv, 0);
    struct __ftl_omp_rt_run_ctx rc;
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
    struct __ftl_omp_rt_team* old_team = s->team;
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
void __ftl_omp_barrier(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_team* t = s->team;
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
long long __ftl_omp_iterations(long long first, long long limit, long long step, int cmp, int inclusive) {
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
void __ftl_omp_loop_schedule(void* lp, unsigned long long site, int kind, long long chunk, int ordered, int nowait) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    l->count = 0, l->begin = 0, l->end = 0, l->started = 0;
    l->kind = kind, l->ordered = ordered, l->nowait = nowait;
    l->site = site, l->chunk = chunk;
    l->slot = 0, l->team = 0, l->ordered_at = 0;
    if (kind == 3) {
        struct __ftl_omp_rt_state* st = __ftl_omp_state_get();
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
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    if (!s->team || s->team->n <= 1) l->kind = -1;
    if (l->kind == 1 || l->kind == 2) {
        if (l->chunk <= 0) l->chunk = 1;
    }
}
void __ftl_omp_loop_start(void* lp, long long count) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    l->count = count, l->started = 0;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_team* t = s->team;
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
        struct __ftl_omp_rt_slot* slot = &t->loops[i];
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
int __ftl_omp_loop_next(void* lp) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_team* t = s->team;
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
void __ftl_omp_ordered(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_loop* l = s->loop;
    struct __ftl_omp_rt_team* t = s->team;
    if (!l || !l->slot || !t || t->n <= 1) return;
    pthread_mutex_lock(&t->mu);
    while (l->slot->turn != l->ordered_at) pthread_cond_wait(&t->cv, &t->mu);
    pthread_mutex_unlock(&t->mu);
}
void __ftl_omp_iteration(void* lp, long long k) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    s->loop = l;
    l->ordered_at = k;
}
void __ftl_omp_iteration_end(void* lp) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    struct __ftl_omp_rt_team* t = s->team;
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
void __ftl_omp_loop_end(void* lp) {
    struct __ftl_omp_rt_loop* l = (struct __ftl_omp_rt_loop*)lp;
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    if (s->loop == l) s->loop = 0;
    if (!l->nowait) __ftl_omp_barrier();
}
void __ftl_omp_flush(void) { __atomic_thread_fence(5); }
void __ftl_omp_bcast_set(void* p) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    if (s->team) s->team->bcast = p;
}
void* __ftl_omp_bcast_get(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->team ? s->team->bcast : 0;
}
int __ftl_omp_thread_num(void) { return __ftl_omp_state_get()->id; }
int __ftl_omp_team_size(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->team && s->team->n > 1 ? s->team->n : 1;
}
int __ftl_omp_in_parallel(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->team && s->team->active > 0;
}
int __ftl_omp_max_threads(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    if (s->req_threads > 0) return s->req_threads;
    int n = __ftl_omp_env_int("OMP_NUM_THREADS");
    return n > 0 ? n : __ftl_omp_hw_threads();
}
void __ftl_omp_set_num_threads(int n) { __ftl_omp_state_get()->req_threads = n > 0 ? n : 1; }
int __ftl_omp_num_procs(void) { return __ftl_omp_hw_threads(); }
int __ftl_omp_thread_limit(void) {
    int n = __ftl_omp_env_int("OMP_THREAD_LIMIT");
    return n > 0 ? n : 256;
}
int __ftl_omp_get_level(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->team ? s->team->level : 0;
}
int __ftl_omp_get_active_level(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->team ? s->team->active : 0;
}
int __ftl_omp_max_active_levels(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->max_levels > 0 ? s->max_levels : __ftl_omp_env_max_active();
}
void __ftl_omp_set_max_active_levels(int n) {
    __ftl_omp_state_get()->max_levels = n > 0 ? (n > 16 ? 16 : n) : 1;
}
int __ftl_omp_get_nested(void) { return __ftl_omp_max_active_levels() > 1; }
void __ftl_omp_set_nested(int on) { __ftl_omp_set_max_active_levels(on ? 16 : 1); }
int __ftl_omp_ancestor_thread_num(int level) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return level >= 0 && level < 16 && s->anc_size[level] > 0 ? s->anc_id[level] : -1;
}
int __ftl_omp_ancestor_team_size(int level) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return level >= 0 && level < 16 && s->anc_size[level] > 0 ? s->anc_size[level] : -1;
}
int __ftl_omp_get_dynamic(void) { return 0; }
void __ftl_omp_set_dynamic(int n) { (void)n; }
int __ftl_omp_get_cancellation(void) { return 0; }
int __ftl_omp_in_final(void) { return 0; }
int __ftl_omp_num_teams(void) { return 1; }
int __ftl_omp_team_num(void) { return 0; }
int __ftl_omp_num_places(void) { return 0; }
int __ftl_omp_max_task_priority(void) { return 0; }
int __ftl_omp_proc_bind(void) { return 0; }
int __ftl_omp_get_schedule_kind(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->kind ? s->kind - 1 : 0;
}
long long __ftl_omp_get_schedule_chunk(void) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    return s->chunk > 0 ? s->chunk : 0;
}
void __ftl_omp_set_schedule(int kind, long long chunk) {
    struct __ftl_omp_rt_state* s = __ftl_omp_state_get();
    s->kind = kind >= 0 && kind < 5 ? kind + 1 : 0;
    s->chunk = chunk > 0 ? chunk : 0;
}
double __ftl_omp_wtime(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}
double __ftl_omp_wtick(void) { return 1e-9; }
struct __ftl_omp_rt_named_lock {
    const char* name;
    pthread_mutex_t mu;
    struct __ftl_omp_rt_named_lock* next;
};
static pthread_mutex_t __ftl_omp_named_guard = {0};
static struct __ftl_omp_rt_named_lock* __ftl_omp_named_locks = 0;
void* __ftl_omp_critical_lock(const char* name) {
    pthread_mutex_lock(&__ftl_omp_named_guard);
    for (struct __ftl_omp_rt_named_lock* n = __ftl_omp_named_locks; n; n = n->next)
        if (!strcmp(n->name, name)) {
            pthread_mutex_unlock(&__ftl_omp_named_guard);
            return &n->mu;
        }
    struct __ftl_omp_rt_named_lock* n = (struct __ftl_omp_rt_named_lock*)malloc(sizeof(*n));
    n->name = name;
    pthread_mutex_init(&n->mu, 0);
    n->next = __ftl_omp_named_locks;
    __ftl_omp_named_locks = n;
    pthread_mutex_unlock(&__ftl_omp_named_guard);
    return &n->mu;
}
void __ftl_omp_mutex_lock(void* p) { pthread_mutex_lock((pthread_mutex_t*)p); }
void __ftl_omp_mutex_unlock(void* p) { pthread_mutex_unlock((pthread_mutex_t*)p); }
void __ftl_omp_init_lock(int* l) { *l = 0; }
void __ftl_omp_spin_lock(int* l) {
    while (__atomic_exchange_n(l, 1, 2)) sched_yield();
}
void __ftl_omp_spin_unlock(int* l) { __atomic_store_n(l, 0, 3); }
int __ftl_omp_spin_trylock(int* l) { return !__atomic_exchange_n(l, 1, 2); }
static void __ftl_omp_critical_enter(const char* name) {
    __ftl_omp_mutex_lock(__ftl_omp_critical_lock(name));
}
static void __ftl_omp_critical_leave(const char* name) {
    __ftl_omp_mutex_unlock(__ftl_omp_critical_lock(name));
}
