export module airship.core:extent;

export namespace airship::core {

// A width and height in pixels. Shared by the window and the renderer so that
// neither module has to know about the other.
struct Extent {
  int width{};
  int height{};

  bool operator==(const Extent &) const = default;
};

} // namespace airship::core
