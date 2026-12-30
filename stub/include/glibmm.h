// Stand-in for glibmm: guitarix's LV2 DSP files include it but use nothing from it.
#pragma once
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <vector>
#define g_atomic_int_set(p, v) __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define g_atomic_int_get(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define g_atomic_int_compare_and_exchange(p, o, n) __sync_bool_compare_and_swap((p), (o), (n))
#define g_atomic_pointer_set(p, v) __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define g_atomic_pointer_get(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define g_atomic_pointer_compare_and_exchange(p, o, n) __sync_bool_compare_and_swap((p), (void*)(o), (void*)(n))
// gxtuner declares a Dispatcher, but it only fires from a GLib main loop, which
// an LV2 host does not run - so doing nothing is what the real one does too.
namespace sigc {
struct trackable {};
template <class T, class F> int mem_fun(T*, F) { return 0; }
}
namespace Glib {
typedef std::string ustring;
struct Dispatcher { void operator()() {} void emit() {} template <class S> void connect(S) {} };
}
