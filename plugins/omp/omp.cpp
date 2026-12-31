// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include "plugin/plugin.h"

namespace Ftl::Plugins::Omp {

using Ftl::Plugin::Out;
using Ftl::Plugin::StatementPragmaIn;

inline constexpr const char* support = R"OMP(
namespace omp {
namespace detail {
struct WSSlot {
    unsigned long long id;
    long long next;
};
struct Team {
    int n;
    std::mutex mu;
    std::condition_variable cv;
    long long arrived = 0, generation = 0;
    std::vector<WSSlot> slots;
    explicit Team(int count) : n(count) {}
    void barrier() {
        if (n <= 1) return;
        std::unique_lock<std::mutex> lk(mu);
        long long g = generation;
        if (++arrived == n) {
            arrived = 0;
            ++generation;
            cv.notify_all();
        } else {
            cv.wait(lk, [&]() { return generation != g; });
        }
    }
};
inline thread_local Team* tls_team = nullptr;
inline thread_local int tls_tid = 0;
inline thread_local int tls_depth = 0;
inline thread_local int tls_requested_threads = 0;

struct Pool {
    std::mutex mu;
    std::condition_variable start_cv, done_cv;
    std::vector<std::thread> workers;
    unsigned long long gen = 0, done = 0, need = 0;
    void (*fn)(void*, long) = nullptr;
    void* ctx = nullptr;
    bool stop = false;
};
inline Pool& pool() {
    static Pool* p = new Pool();
    return *p;
}
inline std::mutex& run_mutex() {
    static std::mutex m;
    return m;
}
inline void pool_worker(Pool* p, long long id, unsigned long long seen) {
    for (;;) {
        void (*fn)(void*, long) = nullptr;
        void* ctx = nullptr;
        unsigned long long need = 0;
        {
            std::unique_lock<std::mutex> lk(p->mu);
            p->start_cv.wait(lk, [&]() { return p->stop || p->gen != seen; });
            if (p->stop) return;
            seen = p->gen;
            fn = p->fn;
            ctx = p->ctx;
            need = p->need;
        }
        if ((unsigned long long)id <= need && fn) fn(ctx, (long)id);
        {
            std::unique_lock<std::mutex> lk(p->mu);
            if ((unsigned long long)id <= need) {
                ++p->done;
                if (p->done == p->need) p->done_cv.notify_one();
            }
        }
    }
}
inline int prepare_team(int want) {
    if (want < 1) want = 1;
    if (want > 256) want = 256;
    Pool& p = pool();
    std::lock_guard<std::mutex> lk(p.mu);
    while ((int)p.workers.size() < want - 1) {
        unsigned long long seen = p.gen;
        long long id = (long long)p.workers.size() + 1;
        p.workers.emplace_back(pool_worker, &p, id, seen);
    }
    int actual = (int)p.workers.size() + 1;
    return actual < want ? actual : want;
}
template <class F> inline void run_team(int requested, F& body) {
    if (requested < 1) requested = 1;
    if (tls_depth > 0 || requested <= 1) {
        Team local(1);
        Team* old_team = tls_team;
        int old_tid = tls_tid;
        tls_team = &local;
        tls_tid = 0;
        ++tls_depth;
        body(0, 1);
        --tls_depth;
        tls_team = old_team;
        tls_tid = old_tid;
        return;
    }
    std::lock_guard<std::mutex> run(run_mutex());
    int actual = prepare_team(requested);
    Team team(actual);
    struct Ctx {
        F* fn;
        Team* team;
        int n;
    } ctx{&body, &team, actual};
    auto thunk = [](void* p, long tid) {
        Ctx* c = (Ctx*)p;
        Team* old_team = tls_team;
        int old_tid = tls_tid;
        tls_team = c->team;
        tls_tid = (int)tid;
        ++tls_depth;
        (*c->fn)((int)tid, c->n);
        --tls_depth;
        tls_team = old_team;
        tls_tid = old_tid;
    };
    if (actual > 1) {
        Pool& p = pool();
        {
            std::lock_guard<std::mutex> lk(p.mu);
            p.fn = thunk;
            p.ctx = &ctx;
            p.need = (unsigned long long)(actual - 1);
            p.done = 0;
            ++p.gen;
        }
        p.start_cv.notify_all();
    }
    thunk(&ctx, 0);
    if (actual > 1) {
        Pool& p = pool();
        std::unique_lock<std::mutex> lk(p.mu);
        p.done_cv.wait(lk, [&]() { return p.done == p.need; });
        p.fn = nullptr;
        p.ctx = nullptr;
    }
}
inline long long loop_count(long long first, long long limit, long long step, int cmp, bool inclusive) {
    if (step > 0) {
        if (cmp > 1) return 0;
        if (first > limit || (first == limit && !inclusive)) return 0;
        long long diff = limit - first;
        if (!inclusive) {
            if (diff <= 0) return 0;
            return (diff - 1) / step + 1;
        }
        return diff / step + 1;
    }
    if (step < 0) {
        if (cmp < 2) return 0;
        if (first < limit || (first == limit && !inclusive)) return 0;
        long long diff = first - limit;
        long long s = -step;
        if (!inclusive) {
            if (diff <= 0) return 0;
            return (diff - 1) / s + 1;
        }
        return diff / s + 1;
    }
    return 0;
}
template <class F>
inline void workshare_impl(long long n, unsigned long long site, int sched, long long chunk, bool nowait, F& body) {
    Team* t = tls_team;
    int tid = tls_tid;
    int team_n = t && t->n > 1 ? t->n : 1;
    if (team_n <= 1) {
        if (n > 0) body(tid, 0LL, n);
        return;
    }
    if (n <= 0) {
        if (!nowait) t->barrier();
        return;
    }
    if (sched == 0) {
        if (chunk <= 0) {
            long long lo = n * tid / team_n;
            long long hi = n * (tid + 1) / team_n;
            if (lo < hi) body(tid, lo, hi);
        } else {
            long long chunks = (n + chunk - 1) / chunk;
            for (long long c = tid; c < chunks; c += team_n) {
                long long lo = c * chunk;
                long long hi = lo + chunk;
                if (hi > n) hi = n;
                body(tid, lo, hi);
            }
        }
        if (!nowait) t->barrier();
        return;
    }
    t->barrier();
    {
        std::lock_guard<std::mutex> lk(t->mu);
        if (tid == 0) {
            bool found = false;
            for (std::size_t i = 0; i < t->slots.size(); ++i)
                if (t->slots[i].id == site) {
                    t->slots[i].next = 0;
                    found = true;
                    break;
                }
            if (!found) t->slots.push_back({site, 0});
        }
    }
    t->barrier();
    long long slot = -1;
    {
        std::lock_guard<std::mutex> lk(t->mu);
        for (std::size_t i = 0; i < t->slots.size(); ++i)
            if (t->slots[i].id == site) {
                slot = (long long)i;
                break;
            }
    }
    if (slot < 0) return;
    for (;;) {
        long long lo = -1, hi = -1;
        {
            std::lock_guard<std::mutex> lk(t->mu);
            WSSlot& s = t->slots[(std::size_t)slot];
            long long cur = s.next;
            if (cur >= n) break;
            long long c;
            if (sched == 1) {
                c = chunk > 0 ? chunk : 1;
            } else {
                long long remaining = n - cur;
                c = remaining / (team_n * 2);
                if (c < 1) c = 1;
                if (chunk > 0 && c < chunk) c = chunk;
                if (c > remaining) c = remaining;
            }
            lo = cur;
            hi = cur + c;
            if (hi > n) hi = n;
            s.next = hi;
        }
        body(tid, lo, hi);
    }
    if (!nowait) t->barrier();
}
}

inline std::recursive_mutex& critical_mutex() {
    static std::recursive_mutex m;
    return m;
}
inline std::recursive_mutex& atomic_mutex() {
    static std::recursive_mutex m;
    return m;
}

inline int default_threads() {
    const char* e = std::getenv("OMP_NUM_THREADS");
    int n = e ? std::atoi(e) : 0;
    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 1;
    if (n <= 0) n = (int)hw;
    if (n > 256) n = 256;
    return n;
}
inline int resolve_threads(int nt, bool cond) {
    if (!cond) return 1;
    if (nt <= 0) nt = detail::tls_requested_threads > 0 ? detail::tls_requested_threads : default_threads();
    if (nt < 1) nt = 1;
    if (nt > 256) nt = 256;
    return nt;
}
inline long long loop_count(long long first, long long limit, long long step, int cmp, bool inclusive) {
    return detail::loop_count(first, limit, step, cmp, inclusive);
}
inline int thread_num() { return detail::tls_tid; }
inline int team_size() {
    detail::Team* t = detail::tls_team;
    return t ? t->n : 1;
}
inline int in_parallel() { return detail::tls_team != nullptr; }
inline int get_max_threads() { return detail::tls_requested_threads > 0 ? detail::tls_requested_threads : default_threads(); }
inline void set_num_threads(int n) { detail::tls_requested_threads = n > 0 ? n : 1; }
inline int get_num_procs() {
    unsigned hw = std::thread::hardware_concurrency();
    return hw ? (int)hw : 1;
}
inline void barrier() {
    detail::Team* t = detail::tls_team;
    if (t) t->barrier();
}
inline void flush() { std::atomic_thread_fence(std::memory_order_seq_cst); }
inline double get_wtime() {
    std::chrono::duration<double> d = std::chrono::steady_clock::now().time_since_epoch();
    return d.count();
}
inline double get_wtick() { return 1e-9; }

template <class F> inline void parallel_region(int requested, F&& body) {
    F* bp = &body;
    auto work = [&](int, int) { (*bp)(); };
    detail::run_team(requested, work);
}
template <class F> inline void parallel_for(long long n, int requested, int sched, long long chunk, F&& body) {
    F* bp = &body;
    auto work = [&](int, int) { detail::workshare_impl(n, 0ull, sched, chunk, false, *bp); };
    detail::run_team(requested, work);
}
template <class F>
inline void workshare_for(unsigned long long site, long long n, int sched, long long chunk, bool nowait, F&& body) {
    F* bp = &body;
    detail::workshare_impl(n, site, sched, chunk, nowait, *bp);
}

template <class T> inline T identity_add() { return T{}; }
template <class T> inline T identity_sub() { return T{}; }
template <class T> inline T identity_mul() { return T(1); }
template <class T> inline T identity_and() { return ~T{}; }
template <class T> inline T identity_or() { return T{}; }
template <class T> inline T identity_xor() { return T{}; }
template <class T> inline T identity_land() { return T(true); }
template <class T> inline T identity_lor() { return T(false); }
template <class T> inline T identity_min() { return std::numeric_limits<T>::max(); }
template <class T> inline T identity_max() { return std::numeric_limits<T>::lowest(); }
template <class T> inline T combine_add(T a, T b) { return a + b; }
template <class T> inline T combine_sub(T a, T b) { return a - b; }
template <class T> inline T combine_mul(T a, T b) { return a * b; }
template <class T> inline T combine_and(T a, T b) { return a & b; }
template <class T> inline T combine_or(T a, T b) { return a | b; }
template <class T> inline T combine_xor(T a, T b) { return a ^ b; }
template <class T> inline T combine_land(T a, T b) { return T(a && b); }
template <class T> inline T combine_lor(T a, T b) { return T(a || b); }
template <class T> inline T combine_min(T a, T b) { return b < a ? b : a; }
template <class T> inline T combine_max(T a, T b) { return a < b ? b : a; }
}
inline int omp_get_thread_num() { return ::omp::thread_num(); }
inline int omp_get_num_threads() { return ::omp::team_size(); }
inline int omp_get_max_threads() { return ::omp::get_max_threads(); }
inline void omp_set_num_threads(int n) { ::omp::set_num_threads(n); }
inline int omp_get_num_procs() { return ::omp::get_num_procs(); }
inline int omp_in_parallel() { return ::omp::in_parallel(); }
inline double omp_get_wtime() { return ::omp::get_wtime(); }
inline double omp_get_wtick() { return ::omp::get_wtick(); }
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

enum class Kind : u8 { ParallelFor, Parallel, For, Simd, Barrier, Flush, Critical, Atomic, Single, Master };

struct Clauses {
    bool has_nt = false;
    String nt;
    bool has_if = false;
    String cond;
    int sched = 0;
    String chunk;
    Vec<Reduction> reductions;
    bool nowait = false;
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
    else if (k == "auto" || k == "runtime") sched = 0;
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
        chunk = sched == 1 ? "1" : "0";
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
        } else {
            kind = Kind::Parallel;
            directive = "parallel";
        }
    } else if (d == "for") {
        kind = Kind::For;
        directive = "for";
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
    } else {
        error_at(in, out, toks[0].begin,
                 "OpenMP directive '" + String(d) +
                     "' is not supported by the omp plugin (supported: parallel for, parallel, for, simd, barrier, "
                     "flush, critical, atomic, single, master)");
        return false;
    }
    if (kind == Kind::Critical && i < toks.size() && toks[i].text == "(") {
        StringView arg;
        String err;
        if (!parse_paren_arg(in.text, toks, i, arg, err)) {
            error_at(in, out, toks[i].begin, err);
            return false;
        }
        StringView n = trim(arg);
        if (!is_ident(n)) {
            error_at(in, out, toks[i - 1].begin, "critical name must be an identifier");
            return false;
        }
        cl.critical_name = String(n);
    }
    if (kind == Kind::Flush && i < toks.size() && toks[i].text == "(") {
        StringView arg;
        String err;
        if (!parse_paren_arg(in.text, toks, i, arg, err)) {
            error_at(in, out, toks[i].begin, err);
            return false;
        }
    }
    if (kind == Kind::Simd) {
        while (i < toks.size()) {
            if (toks[i].text == "(") {
                StringView arg;
                String err;
                if (!parse_paren_arg(in.text, toks, i, arg, err)) {
                    error_at(in, out, toks[i].begin, err);
                    return false;
                }
            } else if (toks[i].text == ")" || toks[i].text == ",") {
                error_at(in, out, toks[i].begin, "unexpected token '" + String(toks[i].text) + "'");
                return false;
            } else {
                ++i;
            }
        }
        return true;
    }
    while (i < toks.size()) {
        Tok ct = toks[i++];
        if (ct.text == "(" || ct.text == ")" || ct.text == ",") {
            error_at(in, out, ct.begin, "unexpected token '" + String(ct.text) + "' in '#pragma omp " + directive + "'");
            return false;
        }
        bool has_arg = i < toks.size() && toks[i].text == "(";
        StringView arg;
        String err;
        if (has_arg && !parse_paren_arg(in.text, toks, i, arg, err)) {
            error_at(in, out, ct.begin, err);
            return false;
        }
        StringView name = ct.text;
        bool ok = true;
        if (name == "num_threads") {
            if (!has_arg) ok = error_at(in, out, ct.begin, "num_threads needs an argument"), false;
            else if (kind != Kind::ParallelFor && kind != Kind::Parallel)
                ok = error_at(in, out, ct.begin, "num_threads is not allowed on '#pragma omp " + directive + "'"), false;
            else if (cl.has_nt) ok = error_at(in, out, ct.begin, "duplicate num_threads clause"), false;
            else if (trim(arg).empty()) ok = error_at(in, out, ct.begin, "empty num_threads expression"), false;
            else {
                cl.has_nt = true;
                cl.nt = String(trim(arg));
            }
        } else if (name == "if") {
            if (!has_arg) ok = error_at(in, out, ct.begin, "if needs an argument"), false;
            else if (kind != Kind::ParallelFor && kind != Kind::Parallel)
                ok = error_at(in, out, ct.begin, "if is not allowed on '#pragma omp " + directive + "'"), false;
            else if (cl.has_if) ok = error_at(in, out, ct.begin, "duplicate if clause"), false;
            else if (trim(arg).empty()) ok = error_at(in, out, ct.begin, "empty if expression"), false;
            else {
                cl.has_if = true;
                cl.cond = String(trim(arg));
            }
        } else if (name == "schedule") {
            if (!has_arg) ok = error_at(in, out, ct.begin, "schedule needs an argument"), false;
            else if (kind != Kind::ParallelFor && kind != Kind::For)
                ok = error_at(in, out, ct.begin, "schedule is not allowed on '#pragma omp " + directive + "'"), false;
            else {
                String err2;
                if (!parse_schedule(arg, cl.sched, cl.chunk, err2)) ok = error_at(in, out, ct.begin, err2), false;
            }
        } else if (name == "reduction") {
            if (!has_arg) ok = error_at(in, out, ct.begin, "reduction needs an argument"), false;
            else if (kind == Kind::For)
                ok = error_at(in, out, ct.begin,
                              "reduction on '#pragma omp for' is not supported yet: use '#pragma omp parallel for'"),
                false;
            else if (kind != Kind::ParallelFor)
                ok = error_at(in, out, ct.begin, "reduction is not supported on '#pragma omp " + directive + "'"), false;
            else {
                String err2;
                Reduction r;
                if (!parse_reduction(arg, r, err2)) ok = error_at(in, out, ct.begin, err2), false;
                else cl.reductions.push_back(std::move(r));
            }
        } else if (name == "nowait") {
            if (has_arg) ok = error_at(in, out, ct.begin, "nowait takes no argument"), false;
            else if (kind != Kind::ParallelFor && kind != Kind::For && kind != Kind::Single)
                ok = error_at(in, out, ct.begin, "nowait is not allowed here"), false;
            else cl.nowait = true;
        } else if (name == "default") {
            if (!has_arg) ok = error_at(in, out, ct.begin, "default needs an argument"), false;
            else if (kind != Kind::Parallel)
                ok = error_at(in, out, ct.begin, "default is only allowed on parallel"), false;
            else if (trim(arg) != "shared")
                ok = error_at(in, out, ct.begin, "only 'default(shared)' is supported"), false;
        } else if (kind == Kind::Atomic && (name == "read" || name == "write" || name == "update" || name == "capture"
                                            || name == "seq_cst")) {
            if (has_arg) ok = error_at(in, out, ct.begin, String(name) + " takes no argument"), false;
        } else if (kind == Kind::Critical || kind == Kind::Barrier || kind == Kind::Flush) {
            ok = false;
            error_at(in, out, ct.begin, "unexpected clause '" + String(name) + "'");
        } else {
            ok = false;
            error_at(in, out, ct.begin,
                     "clause '" + String(name) + "' is not supported on '#pragma omp " + directive + "'");
        }
        if (!ok) return false;
    }
    return true;
}

struct LoopInfo {
    String type, var, start, limit, step, body;
    int cmp = 0;
    bool inclusive = false;
};

bool parse_for(const StatementPragmaIn& in, Out& out, LoopInfo& lp) {
    StringView s = trim(in.statement);
    auto fail = [&](const String& msg) {
        error_at(in, out, 0, msg);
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
    StringView body = trim(s.substr(close + 1));
    if (body.empty()) return fail("missing loop body after '#pragma omp'");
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
    if (op == "<") {
        lp.cmp = 0;
        lp.inclusive = false;
    } else if (op == "<=") {
        lp.cmp = 1;
        lp.inclusive = true;
    } else if (op == ">") {
        lp.cmp = 2;
        lp.inclusive = false;
    } else if (op == ">=") {
        lp.cmp = 3;
        lp.inclusive = true;
    } else {
        return fail("canonical loop condition must use <, <=, > or >=");
    }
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
    lp.body = String(body);
    return true;
}

String op_tag(StringView op) {
    if (op == "+") return "add";
    if (op == "-") return "sub";
    if (op == "*") return "mul";
    if (op == "&") return "and";
    if (op == "|") return "or";
    if (op == "^") return "xor";
    if (op == "&&") return "land";
    if (op == "||") return "lor";
    if (op == "min") return "min";
    return "max";
}

String red_type(const String& var) { return "::std::remove_reference_t<decltype(" + var + ")>"; }

bool emit_loop(const StatementPragmaIn& in, const LoopInfo& lp, const Clauses& cl, bool parallel, Out& out) {
    u64 site = pragma_site(in);
    String code = "{ ";
    if (parallel) {
        String nt = cl.has_nt ? cl.nt : String("0");
        String cond = cl.has_if ? cl.cond : String("true");
        code += "int __omp_threads = ::omp::resolve_threads((" + nt + "), (" + cond + ")); ";
        for (usize i = 0; i < cl.reductions.size(); ++i) {
            const Reduction& r = cl.reductions[i];
            String tag = op_tag(r.op);
            for (const String& v : r.vars) {
                String T = red_type(v);
                code += "std::vector<" + T + "> __omp_red_" + num(i) + "_" + v + "(__omp_threads, ::omp::identity_" + tag
                    + "<" + T + ">()); ";
            }
        }
    }
    code += "long long __omp_first = (long long)(" + lp.start + "); ";
    code += "long long __omp_limit = (long long)(" + lp.limit + "); ";
    code += "long long __omp_step = (long long)(" + lp.step + "); ";
    code += "long long __omp_count = ::omp::loop_count(__omp_first, __omp_limit, __omp_step, " + num(u64(lp.cmp)) + ", "
        + (lp.inclusive ? "true" : "false") + "); ";
    String sched = num(u64(cl.sched));
    String chunk = cl.chunk.empty() ? String("0") : cl.chunk;
    if (parallel) {
        code += "::omp::parallel_for(__omp_count, __omp_threads, " + sched + ", (" + chunk
            + "), [&](long __omp_tid, long long __omp_lo, long long __omp_hi) { ";
    } else {
        code += "::omp::workshare_for(" + num(site) + "ull, __omp_count, " + sched + ", (" + chunk + "), "
            + (cl.nowait ? "true" : "false") + ", [&](long __omp_tid, long long __omp_lo, long long __omp_hi) { ";
    }
    for (usize i = 0; i < cl.reductions.size(); ++i) {
        const Reduction& r = cl.reductions[i];
        for (const String& v : r.vars) code += "auto& " + v + " = __omp_red_" + num(i) + "_" + v + "[__omp_tid]; ";
    }
    code += "for (long long __omp_k = __omp_lo; __omp_k < __omp_hi; ++__omp_k) { ";
    code += lp.type + " " + lp.var + " = (" + lp.type + ")(__omp_first + __omp_k * __omp_step); ";
    code += lp.body + " } }); ";
    if (parallel) {
        for (usize i = 0; i < cl.reductions.size(); ++i) {
            const Reduction& r = cl.reductions[i];
            String tag = op_tag(r.op);
            for (const String& v : r.vars) {
                code += "for (int __omp_r = 0; __omp_r < __omp_threads; ++__omp_r) " + v + " = ::omp::combine_" + tag
                    + "(" + v + ", __omp_red_" + num(i) + "_" + v + "[__omp_r]); ";
            }
        }
    }
    code += "}";
    out.code(code, 0);
    return true;
}

void statement_pragma(const StatementPragmaIn& in, Out& out) {
    if (!in.cxx) {
        error_at(in, out, 0, "the omp plugin supports C++ only");
        return;
    }
    Kind kind = Kind::Parallel;
    Clauses cl;
    String directive;
    if (!parse_directive(in, out, kind, cl, directive)) return;
    StringView stmt = trim(in.statement);
    if (kind == Kind::Barrier) {
        out.code("::omp::barrier();", 0);
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Flush) {
        out.code("::omp::flush();", 0);
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::Simd) {
        out.keep_statement = true;
        return;
    }
    if (kind == Kind::ParallelFor || kind == Kind::For) {
        LoopInfo lp;
        if (!parse_for(in, out, lp)) return;
        emit_loop(in, lp, cl, kind == Kind::ParallelFor, out);
        return;
    }
    if (kind == Kind::Parallel) {
        String nt = cl.has_nt ? cl.nt : String("0");
        String cond = cl.has_if ? cl.cond : String("true");
        String code = "{ int __omp_threads = ::omp::resolve_threads((" + nt + "), (" + cond
            + ")); ::omp::parallel_region(__omp_threads, [&]() ";
        if (!stmt.empty() && stmt[0] == '{') code += String(stmt);
        else code += "{ " + String(stmt) + " }";
        code += "); }";
        out.code(code, 0);
        return;
    }
    if (kind == Kind::Critical) {
        u64 site = pragma_site(in);
        String code = "{ std::lock_guard<std::recursive_mutex> __omp_crit_" + num(site)
            + "(::omp::critical_mutex()); " + String(stmt) + " }";
        out.code(code, 0);
        return;
    }
    if (kind == Kind::Atomic) {
        u64 site = pragma_site(in);
        String code = "{ std::lock_guard<std::recursive_mutex> __omp_atom_" + num(site)
            + "(::omp::atomic_mutex()); " + String(stmt) + " }";
        out.code(code, 0);
        return;
    }
    if (kind == Kind::Single || kind == Kind::Master) {
        String code = "{ if (::omp::thread_num() == 0) { " + String(stmt) + " } ";
        if (kind == Kind::Single && !cl.nowait) code += "::omp::barrier(); ";
        code += "}";
        out.code(code, 0);
        return;
    }
}

const char* omp_header = R"OMP(#pragma once
#ifndef _OPENMP
#define _OPENMP 201511
#endif
inline int omp_get_thread_num();
inline int omp_get_num_threads();
inline int omp_get_max_threads();
inline void omp_set_num_threads(int);
inline int omp_get_num_procs();
inline int omp_in_parallel();
inline double omp_get_wtime();
inline double omp_get_wtick();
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
             .support_headers = {"thread", "mutex", "condition_variable", "vector", "limits", "type_traits",
                                 "cstdlib", "atomic", "chrono"}});
