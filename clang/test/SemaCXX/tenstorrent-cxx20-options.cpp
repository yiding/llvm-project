// The options with which Tenstorrent's GCC enables single features of C++20.

// RUN: %clang_cc1 -triple riscv32 -std=c++17 -fsyntax-only -ftt-nttp -ftt-constinit -ftt-consteval -verify=on %s
// RUN: %clang_cc1 -triple riscv32 -std=c++17 -fsyntax-only -verify=off %s
// RUN: %clang_cc1 -triple riscv32 -std=c++20 -fsyntax-only -ftt-nttp -ftt-constinit -ftt-consteval -verify=cxx20 %s

struct A {
  int v;
  constexpr A(int x) : v(x) {}
};
template <A a> // off-error {{a non-type template parameter cannot have type 'A' before C++20}}
constexpr int classParameter() { return a.v; }
template <float F> // off-error {{a non-type template parameter cannot have type 'float' before C++20}}
constexpr float floatParameter() { return F; }
template <unsigned N> struct Str {
  char s[N];
  constexpr Str(const char (&x)[N]) : s{} {
    for (unsigned i = 0; i < N; i++)
      s[i] = x[i];
  }
};
template <Str<3> S> // off-error {{a non-type template parameter cannot have type 'Str<3>' before C++20}}
constexpr char stringParameter() { return S.s[1]; }

#ifdef __cpp_nontype_template_parameter_class
static_assert(classParameter<A{3}>() == 3);
static_assert(floatParameter<1.5f>() == 1.5f);
static_assert(stringParameter<"ab">() == 'b');
#endif

#ifdef __cpp_constinit
int run();
constinit int initialized = 3;
constinit int notConstant = run(); // on-error {{variable does not have a constant initializer}} on-note {{required by 'constinit' specifier here}} \
                                   // on-note {{non-constexpr function 'run' cannot be used in a constant expression}} \
                                   // cxx20-error {{variable does not have a constant initializer}} cxx20-note {{required by 'constinit' specifier here}} \
                                   // cxx20-note {{non-constexpr function 'run' cannot be used in a constant expression}} \
                                   // on-note@-2 {{declared here}} cxx20-note@-2 {{declared here}}
#else
int constinit = 0; // Not a keyword.
#endif

#ifdef __cpp_consteval
consteval int immediate(int x) { return x + 1; }
static_assert(immediate(2) == 3);
int notImmediate(int x) { // on-note {{declared here}} cxx20-note {{declared here}}
  return immediate(x); // on-error {{call to consteval function 'immediate' is not a constant expression}} on-note {{function parameter 'x' with unknown value cannot be used in a constant expression}} \
                       // cxx20-error {{call to consteval function 'immediate' is not a constant expression}} cxx20-note {{function parameter 'x' with unknown value cannot be used in a constant expression}}
}
#else
int consteval = 0; // Not a keyword.
#endif

// No other features.
#if __cplusplus < 202002L
int concept = 0;
#endif
