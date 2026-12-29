#pragma once
// For tests/signatures.cpp: the tables of functions, compiled so that a row tells the types of its function instead of leading to it.
#include <string>
#include <type_traits>

#include "../port/pe/vicehook.h"

namespace sig {
template <class T, class = void> struct SizeOf { static constexpr size_t n = 0; };
template <class T> struct SizeOf<T, std::void_t<decltype(sizeof(T))>> { static constexpr size_t n = std::is_function_v<T> ? 0 : sizeof(T); };
// v nothing, f a float (or d), i4 an integer of 4 bytes, s16 a structure of 16 by value, p a pointer with what it leads to: pi4, pf4, ps16; p alone where that is open
template <class T> std::string of() {
    using U = std::remove_cv_t<T>;
    if constexpr (std::is_void_v<U>) return "v";
    else if constexpr (std::is_same_v<U, float>) return "f4";
    else if constexpr (std::is_floating_point_v<U>) return "f8";
    else if constexpr (std::is_pointer_v<U> || std::is_reference_v<U>) {
        using To = std::remove_cv_t<std::remove_pointer_t<std::remove_reference_t<U>>>;
        if constexpr (std::is_void_v<To> || std::is_pointer_v<To> || !SizeOf<To>::n) return "p";
        else return "p" + of<To>();
    } else if constexpr (std::is_class_v<U> || std::is_union_v<U>) return "s" + std::to_string(sizeof(U));
    else return "i" + std::to_string(sizeof(U));
}
template <class F> struct Fn;
template <class R, class... A> struct Fn<R (*)(A...)> { static std::string text() { std::string s = of<R>(); return ((s += " " + of<A>()), ..., s); } };
template <class R, class... A> struct Fn<R(VP_MS*)(A...)> { static std::string text() { std::string s = of<R>(); return ((s += " " + of<A>()), ..., s); } };
using Text = std::string (*)();
template <class F> void* note(F) { return reinterpret_cast<void*>(&Fn<F>::text); }
}
#undef VP_ROW
#undef VP_ROW_AS
#undef VP_ROW_MS
#define VP_ROW(f) {#f, ::sig::note(&f)}
#define VP_ROW_AS(name, f) {name, ::sig::note(&f)}
#define VP_ROW_MS(name, f) {name, ::sig::note(&f)}
