// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics

// Copying an object doesn't instantiate the parameter classes of constructors
// that could only be used with a user-defined conversion.
struct Later;
template <typename T> struct Derived : T {};
struct S {
  S(const Derived<Later> &);
  S(int);
};
void take(S);
S copy(S V) {
  take(V);
  S W(V);
  S X = V;
  return V;
}
struct Later {
  operator int();
};
S convert(Derived<Later> &V) { return V; }
