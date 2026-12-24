// RUN: %clang_cc1 -std=c++17 -fconstexpr-unknown-references -verify=on %s
// RUN: %clang_cc1 -std=c++17 -verify=off %s
// RUN: %clang -### -c -std=c++17 -fconstexpr-unknown-references %s 2>&1 | FileCheck %s
// CHECK: "-cc1"{{.*}} "-fconstexpr-unknown-references"

template <class... Args> constexpr int count(const Args &...) {
  return sizeof...(Args);
}
template <int N> constexpr int size(const int (&)[N]) { return N; }
template <class T> constexpr T value(const T &t) { return t; } // on-note {{read of variable 'i' whose value is not known}}

template <class... Args>
void print(Args &&...args) { // off-note 2 {{declared here}}
  constexpr int number = count(args...); // off-error {{constexpr variable 'number' must be initialized by a constant expression}} \
                                         // off-note {{function parameter 'args' with unknown value cannot be used in a constant expression}}
  static_assert(count(args...) == 2);    // off-error {{static assertion expression is not an integral constant expression}} \
                                         // off-note {{function parameter 'args' with unknown value cannot be used in a constant expression}}
}
void call(int a, long b) { print(a, b); } // off-note {{in instantiation of function template specialization}}

void parameter(const int (&array)[3], const int &i) { // on-note {{declared here}} off-note 2 {{declared here}}
  static_assert(size(array) == 3); // off-error {{static assertion expression is not an integral constant expression}} \
                                   // off-note {{function parameter 'array' with unknown value}}
  // Values are still unknown.
  static_assert(value(i) == 3); // on-error {{static assertion expression is not an integral constant expression}} \
                                // on-note {{in call to 'value<int>(i)'}} off-error {{static assertion expression is not an integral constant expression}} \
                                // off-note {{function parameter 'i' with unknown value}}
}
