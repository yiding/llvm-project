// RUN: %clang_cc1 -triple riscv32 -target-cpu tt-bh-tensix -target-feature +xtttensixbh \
// RUN:   -std=c++17 -fsyntax-only -Wall -Wextra -verify %s

// What SFPI, Tenstorrent's library for the SFPU, relies on. It is written for
// the vendor's GCC.

// The types are there without a declaration, as in the vendor GCC.
static_assert(sizeof(__xtt_vector) == 128);
static_assert(sizeof(__xtt_vector2) == 256);
static_assert(sizeof(__xtt_vector4) == 512);
static_assert(sizeof(__xtt_vector8) == 1024);

extern "C" {
void __builtin_rvtt_ttincrwc(int, int, int, int) __attribute__((nothrow));
void __builtin_rvtt_sfpnop() __attribute__((nothrow));
__xtt_vector __builtin_rvtt_sfpreadlreg(unsigned) __attribute__((nothrow));
void __builtin_rvtt_sfpwritelreg(__xtt_vector, unsigned) __attribute__((nothrow));
}

namespace constant {
struct Counter {
  // A function that can never be constant is an error only if it is used as
  // one.
  constexpr void operator++() const { __builtin_rvtt_sfpnop(); }
  // expected-note@-1 {{subexpression not valid in a constant expression}}
  constexpr int next() const { __builtin_rvtt_sfpnop(); return 1; }
  // expected-note@-1 {{subexpression not valid in a constant expression}}
};
constexpr Counter counter;
void f() { ++counter; }
constexpr int g() { ++counter; return 1; } // expected-note {{in call to 'counter.operator++()'}}
constexpr int A = g(); // expected-error {{must be initialized by a constant expression}} expected-note {{in call to 'g()'}}
constexpr int B = counter.next(); // expected-error {{must be initialized by a constant expression}} expected-note {{in call to 'counter.next()'}}

void other();
constexpr void never() { other(); }
// expected-error@-1 {{constexpr function never produces a constant expression}}
// expected-note@-2 {{non-constexpr function 'other' cannot be used in a constant expression}}
// expected-note@-4 {{declared here}}
} // namespace constant

namespace incomplete {
// A copy must not instantiate the classes that other constructors take. When
// Int is copied here, the base class of Narrow<UInt> is still incomplete.
struct UInt;
template <typename T> struct Narrow : T {
  explicit Narrow(__xtt_vector V) : T(V) {}
};
struct Int {
  explicit Int(__xtt_vector V) : V(V) {}
  Int(Narrow<UInt> const &);
  __xtt_vector V;
};
void take(Int);
Int copy(Int V) {
  take(V);
  Int W(V);
  return W;
}
struct UInt {
  explicit UInt(__xtt_vector V) : V(V) {}
  __xtt_vector V;
};
Int convert(Narrow<UInt> const &V) { return V; }
} // namespace incomplete

namespace conversion {
// SMag can be converted to UInt only by its constructor, but a class derived
// from it inherits the deleted conversion function.
struct UInt;
struct SMag {
  operator UInt() const = delete; // expected-note {{explicitly marked deleted here}}
};
struct SMag16 : SMag {};
struct UInt {
  UInt(SMag16 const &) {}
};
void take(UInt);
UInt f(SMag16 const &V) {
  take(V);
  UInt R = V;
  return V;
}
void g(SMag const &V) {
  UInt R = V; // expected-error {{conversion function from 'const SMag' to 'UInt' invokes a deleted function}}
  (void)R;
}
} // namespace conversion

// Attributes without a parameter list.
int lambda() {
  auto F = [] __attribute__((always_inline)) (int A) { return A; };
  auto G = [&] __attribute__((noinline)) { return F(1); }; // expected-warning {{lambda without a parameter clause is a C++23 extension}}
  return G();
}
