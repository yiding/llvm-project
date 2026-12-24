// RUN: %clang_cc1 -triple riscv32 -std=c++17 -fsyntax-only -ftt-no-dyninit -verify %s
// RUN: %clang_cc1 -triple riscv32 -std=c++17 -fsyntax-only -verify=none %s
// none-no-diagnostics

int run();
struct Ctor { Ctor(); int a; };
struct Dtor { ~Dtor(); int a; };
struct Constexpr { constexpr Constexpr() : a(1) {} int a; };

int a = run();              // expected-error {{dynamic initialization of 'a' is not allowed with '-ftt-no-dyninit'}}
static int b = run();       // expected-error {{dynamic initialization of 'b'}}
inline int c = run();       // expected-error {{dynamic initialization of 'c'}}
thread_local int d = run(); // expected-error {{dynamic initialization of 'd'}}
int e[2] = {1, run()};      // expected-error {{dynamic initialization of 'e'}}
int &f = *(int *)run();     // expected-error {{dynamic initialization of 'f'}}
Ctor g;                     // expected-error {{dynamic initialization of 'g'}}
extern int other;
int h = other;              // expected-error {{dynamic initialization of 'h'}}
struct Member {
  static inline int i = run(); // expected-error {{dynamic initialization of 'i'}}
};
Dtor destroyed{1};          // expected-error {{dynamic destruction of 'destroyed'}}

void function() {
  static int x = run(); // expected-error {{dynamic initialization of 'x'}}
  static Ctor y;        // expected-error {{dynamic initialization of 'y'}}
  static Dtor z{2};     // expected-error {{dynamic destruction of 'z'}}
  static int fine = 3;
  Ctor local;
  Dtor alsoLocal{3};
  int automatic = run();
}

template <class T> struct Template {
  static int v;
};
template <class T> int Template<T>::v = T::value(); // expected-error {{dynamic initialization of 'v'}}
struct Value { static int value(); };
struct ConstValue { static constexpr int value() { return 2; } };
int use() { return Template<Value>::v + Template<ConstValue>::v; } // expected-note {{in instantiation of static data member 'Template<Value>::v' requested here}}

// The type doesn't depend on the template parameter, but the variable does.
template <class T> struct Unused {
  static Ctor id;
  static Dtor destroyed;
};
template <class T> Ctor Unused<T>::id;
template <class T> Dtor Unused<T>::destroyed{1};

int zero;
Constexpr constant;
constexpr int number = 1;
int sum = number + 1;
int *address = (int *)0x100;
int addressAsNumber = (int)&zero;
