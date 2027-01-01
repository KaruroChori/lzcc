// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

typedef struct { const char* dli_fname; void* dli_fbase; const char* dli_sname; void* dli_saddr; } Dl_info;
static void __ftl_dl_say(const char* s) {
  long n = 0;
  while (s[n]) n++;
  __builtin_syscall(__FTL_NR_write, 2, (long)s, n);
}
__attribute__((noinline, cold)) void __ftl_foreign_bad_call(long fn) {
  if ((unsigned long)fn < 0x10000) return;
  __ftl_dl_say("ftlc: a call to a loaded library's function whose type FTLC cannot pass to other compilers' code\n");
  abort();
}
void __ftl_callback_prepare(long fn) {
  if (__ftl_threaded || (unsigned long)fn < 16) return;
#if defined(__linux__)
  __FTL_OSB(1), __ftl_sin_share();
#endif
  __ftl_threaded = 1;
}
long __ftl_callback_other(long fn) {
  if ((unsigned long)fn < 16 || (unsigned long)fn >= 0x10000) return fn;
  __ftl_dl_say("ftlc: a library was given a function that it cannot call, because of the function's type\n");
  abort();
}
void __ftl_visitor_gone(void) {
  __ftl_tls_fini();
  __ftl_tls_dtors();
  if (__ftl_exit_notes_run) __ftl_exit_notes_run();
  __ftl_free_later(0);
  if (__ftl_alloca_base) __builtin_syscall(__FTL_NR_munmap, (long)__ftl_alloca_base, __ftl_alloca_cap);
  __ftl_owner_exit();
  __ftl_spare_put_all_at_exit();
//@cuda
  for (int k = 0; k < __ftl_big_count; k++) __ftl_big_unmap(__ftl_big_cache[k]);
//@else
  for (int k = 0; k < 2; k++)
    if (__ftl_big_cache[k]) __builtin_syscall(__FTL_NR_munmap, (long)(__ftl_big_cache[k] - 16), __ftl_big_size(__ftl_big_cache[k]) + 16);
//@end-cuda
}
void __ftl_glibc_bridge_enter(void);
#if defined(__APPLE__) || defined(__ftl_windows__)
static __thread struct __ftl_thread __ftl_visitor;
static __thread int __ftl_visitor_known;
static unsigned long __ftl_visitor_key;
static int __ftl_visitor_key_lock;
static int __ftl_visitor_key_made;
#if defined(__APPLE__)
long __ftl_clone(long stack, char*, int* ptid, int*, char*, struct __ftl_thread* t);
void* __darwin_pthread_getspecific(unsigned long); int __darwin_munmap(void*, unsigned long); int __darwin_pthread_main_np(void);
static long __ftl_visitor_block(long align) { return (__ftl_tls_info[1] + 128 + 3 * align + 16383) & ~16383L; }
static void __ftl_visitor_attach(void) {
  if (__darwin_pthread_getspecific(__ftl_tls_key)) return;
  if (__FTL_LOAD4(&__ftl_visitor_key_made) > 0) {
    void* tcb = __darwin_pthread_getspecific(__ftl_visitor_key);
    if (tcb) return (void)__darwin_pthread_setspecific(__ftl_tls_key, tcb);
  }
  long align = __ftl_tls_info[3], tls = __ftl_tls_info[1], init = __ftl_tls_info[4];
  char* map = (char*)__darwin_mmap(0, (unsigned long)__ftl_visitor_block(align), 3, 0x1002, -1, 0);
  if (map == (char*)-1L) __darwin__exit(134);
  if (map == (char*)-1L) __ftl_clone(0, 0, 0, 0, 0, 0);
  char* tcb = (char*)(((long)map + tls + 2 * align) & -align);
  *(char**)tcb = tcb;
  ((char**)tcb)[1] = map;
  if (init) __builtin_memcpy(tcb - init, (char*)__ftl_tls_info[0] + tls - init, (unsigned long)init);
  __darwin_pthread_setspecific(__ftl_tls_key, tcb);
}
static int __ftl_visitor_key_new(void* gone) { return __darwin_pthread_key_create(&__ftl_visitor_key, gone); }
static void __ftl_visitor_key_set(void* v) { (void)v, __darwin_pthread_setspecific(__ftl_visitor_key, __darwin_pthread_getspecific(__ftl_tls_key)); }
static void __ftl_visitor_back(void* tcb) { __darwin_pthread_setspecific(__ftl_tls_key, tcb); }
static void __ftl_visitor_free(void) {
  char* tcb = (char*)__darwin_pthread_getspecific(__ftl_tls_key);
  __darwin_pthread_setspecific(__ftl_tls_key, 0);
  __darwin_munmap(((char**)tcb)[1], (unsigned long)__ftl_visitor_block(__ftl_tls_info[3]));
}
#else
unsigned __k32_FlsAlloc(void*); int __k32_FlsSetValue(unsigned, void*); void* __k32_TlsGetValue(unsigned); int __k32_VirtualFree(void*, unsigned long, unsigned);
int __k32_TlsSetValue(unsigned, void*); unsigned long __k32_VirtualQuery(const void*, void*, unsigned long);
static void __ftl_visitor_attach(void) {}
static void __ftl_visitor_back(void* v) { (void)v; }
static int __ftl_visitor_key_new(void* gone) { return (__ftl_visitor_key = __k32_FlsAlloc(gone)) == 0xffffffffUL; }
static void __ftl_visitor_key_set(void* v) { __k32_FlsSetValue((unsigned)__ftl_visitor_key, v); }
static void __ftl_visitor_free(void) {
  char* tcb = (char*)__builtin_ftl_asm(19);
  void* m[6];
  if (!__k32_VirtualQuery(tcb, m, sizeof m)) return;
  __k32_TlsSetValue(47, 0);
  __k32_VirtualFree(m[1], 0, 0x8000);
}
#endif
static void __ftl_visitor_end(void* v) {
  if (!v) return;
  __ftl_visitor_back(v);
  __ftl_visitor_gone();
  __ftl_visitor_free();
}
__attribute__((noinline)) void __ftl_callback_enter(void) {
  __ftl_visitor_attach();
  if (__ftl_visitor_known) return;
  __ftl_visitor_known = 1;
  long tid = __builtin_syscall(__FTL_NR_gettid);
#if defined(__APPLE__)
  if (__ftl_self_thread || __darwin_pthread_main_np()) return;
#else
  if (__ftl_self_thread || tid == __builtin_syscall(__FTL_NR_getpid)) return;
#endif
  __ftl_visitor.tid = __ftl_tid = (int)tid;
  __ftl_self_thread = &__ftl_visitor;
  __ftl_spin_lock(&__ftl_visitor_key_lock);
  if (!__ftl_visitor_key_made) __FTL_STORE4(&__ftl_visitor_key_made, __ftl_visitor_key_new((void*)__builtin_ftl_callback(__ftl_visitor_end)) ? -1 : 1);
  __ftl_spin_unlock(&__ftl_visitor_key_lock);
  if (__ftl_visitor_key_made > 0) __ftl_visitor_key_set(&__ftl_visitor);
  __ftl_tls_init();
}
#else
void __ftl_callback_enter(void) {
  if (__builtin_ftl_glibc_bridge()) __ftl_glibc_bridge_enter();
}
#endif
#if defined(__APPLE__)
void* __darwin_dlopen(const char*, int); void* __darwin_dlsym(void*, const char*); int __darwin_dlclose(void*);
char* __darwin_dlerror(void); int __darwin_dladdr(const void*, void*);
void* dlopen(const char* file, int mode) {
  if (__builtin_ftl_native_object()) return __ftl_libc_dlopen(file, mode);
//@cuda
  void* r = __ftl_dl_own ? __ftl_dl_own(file, 0) : 0;
  if (!r && __builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_open(file, mode);
  return __ftl_dl_failed = !r, r;
//@else
  if (__builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_open(file, mode);
  return __ftl_dl_failed = 1, (void*)0;
//@end-cuda
}
void* dlsym(void* handle, const char* name) {
  if (__builtin_ftl_native_object()) return __ftl_libc_dlsym(handle, name);
//@cuda
  void* r = __ftl_dl_own && handle ? __ftl_dl_own(0, name) : 0;
  if (!r && __builtin_ftl_glibc_bridge() && !__ftl_dl_is_own(handle)) return __ftl_glibc_bridge_sym(handle, name);
  return __ftl_dl_failed = !r, r;
//@else
  if (__builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_sym(handle, name);
  return __ftl_dl_failed = 1, (void*)0;
//@end-cuda
}
int dlclose(void* handle) {
  if (__builtin_ftl_native_object()) return __ftl_libc_dlclose(handle);
//@cuda
  if (__ftl_dl_is_own(handle)) return 0;
//@end-cuda
  if (__builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_close(handle);
//@cuda
  return __ftl_dl_own ? 0 : (__ftl_dl_failed = 1, -1);
//@else
  return __ftl_dl_failed = 1, -1;
//@end-cuda
}
char* dlerror(void) {
  if (__builtin_ftl_native_object()) return __ftl_libc_dlerror();
//@cuda
//@else
  if (__builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_error();
//@end-cuda
  int failed = __ftl_dl_failed;
  __ftl_dl_failed = 0;
//@cuda
  if (__builtin_ftl_glibc_bridge()) return failed ? "undefined symbol in libcuda.so.1" : __ftl_glibc_bridge_error();
//@end-cuda
#if defined(__linux__)
  return failed ? "FTLC loads shared libraries only in a program built with -fdlopen" : 0;
#else
  return failed ? "FTLC does not support dynamic loading" : 0;
#endif
}
int dladdr(const void* addr, Dl_info* info) {
  if (__builtin_ftl_glibc_bridge()) return __ftl_glibc_bridge_addr(addr, info);
  return 0;
}
#endif
