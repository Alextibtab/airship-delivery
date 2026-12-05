// Guards the build configuration rather than any code: every compiler must be in
// a language mode newer than C++23. The build once passed on MSVC while silently
// compiling as plain C++23, and only a check like this makes that visible.
//
// MSVC reports its language mode in _MSVC_LANG; __cplusplus stays at an old value
// there unless an extra flag is given.
#if defined(_MSVC_LANG)
static_assert(_MSVC_LANG > 202302L, "MSVC is not in its newest language mode");
#else
static_assert(__cplusplus > 202302L, "the compiler is not in C++26 mode");
#endif
