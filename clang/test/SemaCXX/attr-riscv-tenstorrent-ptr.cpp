// RUN: %clang_cc1 -triple riscv32-unknown-elf -fsyntax-only -std=c++17 -verify -Wgcc-compat %s
// RUN: %clang_cc1 -triple riscv32-unknown-elf -std=c++17 -emit-pch -DHEADER -o %t %s
// RUN: %clang_cc1 -triple riscv32-unknown-elf -fsyntax-only -std=c++17 -verify -include-pch %t %s
// RUN: %clang_cc1 -triple x86_64-linux-gnu -fsyntax-only -std=c++17 -DOTHER -verify=other %s

#ifdef OTHER
int [[gnu::rvtt_l1_ptr]] *p; // other-warning {{unknown attribute 'gnu::rvtt_l1_ptr' ignored}}
#else

#ifndef HEADER_SEEN
#define HEADER_SEEN
#define L1 __attribute__((rvtt_l1_ptr))
#define REG __attribute__((rvtt_reg_ptr))
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
typedef unsigned u32;
extern u32 *plain;
extern u32 L1 *l1;
extern u32 REG *reg;
#endif

#ifdef HEADER
#undef HEADER
#else
// The attribute has the same meaning in all these places.
u32 *L1 l1b;
L1 u32 *l1c;
u32 *l1d L1;
u32 *[[gnu::rvtt_l1_ptr]] l1e;
using L1Ptr = u32 L1 *;
static_assert(same<decltype(l1), decltype(l1b)>);
static_assert(same<decltype(l1), decltype(l1c)>);
static_assert(same<decltype(l1), decltype(l1d)>);
static_assert(same<decltype(l1), decltype(l1e)>);
static_assert(same<decltype(l1), L1Ptr>);

// It makes another type of pointer.
static_assert(!same<decltype(l1), decltype(plain)>);
static_assert(!same<decltype(l1), decltype(reg)>);
static_assert(same<u32 L1 *REG, u32 REG *L1>);
static_assert(sizeof(l1) == sizeof(plain));
static_assert(alignof(decltype(l1)) == 4);

// Among the specifiers it is about the whole declared type.
extern u32 L1 **outer;
extern u32 *L1 *inner;
static_assert(same<decltype(outer), u32 **L1>);
static_assert(!same<decltype(outer), decltype(inner)>);
static_assert(same<decltype(*inner), u32 *L1 &>);
static_assert(same<decltype(*outer), u32 *&>);

// Pointers convert to each other in both directions.
void conversions() {
  plain = l1;
  l1 = plain;
  reg = l1;
  const u32 *c = l1;
  const volatile u32 L1 *cv = plain;
  void *v = l1;
  L1Ptr fromNull = nullptr;
  bool b = l1 == plain && l1 == reg && l1;
  auto n = l1 - plain;
  l1 = static_cast<u32 L1 *>(v);
  int *bad = l1; // expected-error {{cannot initialize a variable of type 'int *' with an lvalue of type 'u32 * __attribute__((rvtt_l1_ptr))' (aka 'unsigned int * __attribute__((rvtt_l1_ptr))')}}
}

// Expressions keep it.
static_assert(same<decltype(l1 + 1), u32 L1 *>);
static_assert(same<decltype(1 + l1), u32 L1 *>);
static_assert(same<decltype(&l1[1]), u32 L1 *>);
static_assert(same<decltype(&*l1), u32 L1 *>);
static_assert(same<decltype(true ? l1 : plain), u32 L1 *>);
static_assert(same<decltype(true ? plain : l1), u32 L1 *>);
static_assert(same<decltype(true ? reg : l1), u32 L1 *REG>);
static_assert(same<decltype(true ? l1 : nullptr), u32 L1 *>);
struct S { u32 a; };
extern S L1 *s;
static_assert(same<decltype(&s->a), u32 *>);
void deduction() {
  auto a = l1;
  auto *b = l1;
  static_assert(same<decltype(a), u32 L1 *>);
  static_assert(same<decltype(b), u32 *>);
}

// Functions can be overloaded for it, and an exact match wins.
char f(u32 *);
short f(u32 L1 *);
static_assert(sizeof(f(plain)) == 1);
static_assert(sizeof(f(l1)) == 2);
char g(u32 *);
char g(u32 L1 *);
void ambiguous() { g(plain); g(l1); }

// Templates have different instances.
template <class T> struct Inst { static constexpr int Kind = 0; };
template <> struct Inst<u32 L1 *> { static constexpr int Kind = 1; };
template <> struct Inst<u32 *> { static constexpr int Kind = 2; };
static_assert(Inst<decltype(l1)>::Kind == 1);
static_assert(Inst<decltype(plain)>::Kind == 2);
static_assert(Inst<decltype(reg)>::Kind == 0);
template <class T> struct Add { using type = T L1 *; };
static_assert(same<Add<u32>::type, u32 L1 *>);
static_assert(same<Add<u32 L1 *>::type, u32 L1 *L1 *>);
template <class T> int pointee(T *);
template <class T> char pointee(T L1 *);
static_assert(sizeof(pointee(plain)) == 4);
static_assert(sizeof(pointee(l1)) == 1);

// On something that isn't a pointer it has no effect.
int L1 i;
static_assert(same<decltype(i), int>);
int [[gnu::rvtt_l1_ptr(1)]] *args; // expected-error {{'gnu::rvtt_l1_ptr' attribute takes no arguments}}
#endif
#endif
