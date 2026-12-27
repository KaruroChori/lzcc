// MIT License, see LICENSE
// Copyright (c) 2026 karurochari.
// Copyright (c) 2026 lazy-eggplant.

//@section meta
namespace std {
namespace meta {
using info = unsigned long;

struct access_context {
  info scope{};
  info designating_class{};
  consteval access_context() {}
  consteval access_context(info s, info d) : scope(s), designating_class(d) {}
  static consteval access_context unchecked() { return {}; }
  static consteval access_context current() { return {}; }
  static consteval access_context unprivileged() { return {}; }
};

consteval info __ftl_meta_type_of(info r) { return 0; }
consteval info __ftl_meta_remove_const(info r) { return 0; }
consteval info __ftl_meta_remove_cvref(info r) { return 0; }
consteval bool __ftl_meta_is_same_type(info a, info b) { return false; }
consteval bool __ftl_meta_is_structural_type(info r) { return false; }
consteval bool __ftl_meta_is_class_type(info r) { return false; }
consteval bool __ftl_meta_is_lvalue_reference_type(info r) { return false; }
consteval unsigned long __ftl_meta_member_count(info r, access_context c) { return 0; }
consteval info __ftl_meta_member_at(info r, unsigned long i, access_context c) { return 0; }
consteval unsigned long __ftl_meta_annotation_count(info r) { return 0; }
consteval info __ftl_meta_annotation_at(info r, unsigned long i) { return 0; }
consteval const char* __ftl_meta_identifier(info r) { return ""; }
consteval unsigned long __ftl_meta_identifier_len(info r) { return 0; }

consteval info type_of(info r) { return __ftl_meta_type_of(r); }
consteval info remove_const(info r) { return __ftl_meta_remove_const(r); }
consteval info remove_cvref(info r) { return __ftl_meta_remove_cvref(r); }
consteval bool is_same_type(info a, info b) { return __ftl_meta_is_same_type(a, b); }
consteval bool is_structural_type(info r) { return __ftl_meta_is_structural_type(r); }
consteval bool is_class_type(info r) { return __ftl_meta_is_class_type(r); }
consteval bool is_lvalue_reference_type(info r) { return __ftl_meta_is_lvalue_reference_type(r); }

consteval vector<info> nonstatic_data_members_of(info r, access_context c) {
  vector<info> v;
  auto n = __ftl_meta_member_count(r, c);
  for (unsigned long i = 0; i < n; ++i) v.push_back(__ftl_meta_member_at(r, i, c));
  return v;
}
consteval vector<info> annotations_of(info r) {
  vector<info> v;
  auto n = __ftl_meta_annotation_count(r);
  for (unsigned long i = 0; i < n; ++i) v.push_back(__ftl_meta_annotation_at(r, i));
  return v;
}
consteval string_view identifier_of(info r) {
  return string_view(__ftl_meta_identifier(r), __ftl_meta_identifier_len(r));
}
template <class T> consteval T __ftl_meta_extract(info r) { return T{}; }
template <class T> consteval T extract(info r) { return __ftl_meta_extract<T>(r); }

template <class T, class R> consteval info substitute(T, R) { return 0; }
template <class T> consteval info reflect_constant(T) { return 0; }
template <class T> consteval info reflect_object(T&) { return 0; }
template <class T> consteval info reflect_constant_string(T) { return 0; }
template <class T> consteval info reflect_constant_array(T) { return 0; }
consteval info object_of(info r) { return 0; }
} // namespace meta

template <class R> consteval meta::info define_static_array(R&& r) { return 0; }
template <class R> consteval const char* define_static_string(R&& r) { return ""; }
template <class T> consteval const T* define_static_object(T&& v) { return &v; }
} // namespace std
consteval bool is_same_type(unsigned long a, unsigned long b) { return std::meta::is_same_type(a, b); }
consteval unsigned long type_of(unsigned long r) { return std::meta::type_of(r); }
consteval unsigned long remove_const(unsigned long r) { return std::meta::remove_const(r); }
consteval unsigned long remove_cvref(unsigned long r) { return std::meta::remove_cvref(r); }
consteval bool is_structural_type(unsigned long r) { return std::meta::is_structural_type(r); }
consteval bool is_class_type(unsigned long r) { return std::meta::is_class_type(r); }
consteval bool is_lvalue_reference_type(unsigned long r) { return std::meta::is_lvalue_reference_type(r); }
consteval unsigned long object_of(unsigned long r) { return std::meta::object_of(r); }
template <class T> consteval T extract(unsigned long r) { return std::meta::extract<T>(r); }
template <class T, class R> consteval unsigned long substitute(T t, R r) { return std::meta::substitute(t, r); }
template <class T> consteval unsigned long reflect_constant(T r) { return std::meta::reflect_constant(r); }
template <class T> consteval unsigned long reflect_object(T r) { return std::meta::reflect_object(r); }
template <class T> consteval unsigned long reflect_constant_string(T r) { return std::meta::reflect_constant_string(r); }
template <class T> consteval unsigned long reflect_constant_array(T r) { return std::meta::reflect_constant_array(r); }
