export module airship.core:overloaded;

export namespace airship::core {

// Builds one callable out of several lambdas, for use with std::visit:
//
//   std::visit(Overloaded{
//                  [](const QuitRequested &) { ... },
//                  [](const WindowResized &resized) { ... },
//              },
//              event);
//
// The compiler picks the lambda whose parameter matches the alternative the
// variant holds, and refuses to compile if an alternative is not handled.
template <typename... Callables>
struct Overloaded : Callables... {
  using Callables::operator()...;
};

} // namespace airship::core
