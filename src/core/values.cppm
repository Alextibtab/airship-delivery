export module airship.core:values;

import std;

export namespace airship::core {

// Named values as text, one to a line, for settings that are saved to a file
// a person can read and change:
//
//   # A line that starts with # is a comment.
//   title = The shadow under the gondola
//   camera.position = 1.5 2 -3
//   display.smooth_edges = yes
//
// A name is any run of characters with no space and no `=` in it; the dots
// are only a habit for grouping. A value is one of four kinds, and whoever
// reads it says which: text, yes or no, a whole number, or a list of decimal
// numbers with spaces between.
//
// Reading is forgiving on purpose. A file written by another version of the
// game may name things this one does not have, or lack things it does, and
// most of it is still good. So nothing here throws on what a file holds:
// each read says whether the name was there, what could not be made sense of
// is gathered in `problems`, and `unread` lists the names nothing asked for.
class Values {
public:
  // Writing. A name that is set again keeps its place and takes the new
  // value. Throws std::invalid_argument for a name that could not be read
  // back: an empty one, or one with a space, an `=` or a leading `#` in it.

  // A comment line. It says something to a reader and is never a value.
  void comment(std::string_view words);
  // Spaces at either end of a text are not kept. A text may have several
  // lines; they are written as one, with `\n` between.
  void set_text(std::string_view name, std::string_view text);
  void set_flag(std::string_view name, bool on);
  void set_count(std::string_view name, std::uint32_t count);
  // Each number is written with as few digits as bring the same float back.
  void set_numbers(std::string_view name, std::span<const float> numbers);

  // Every line, in the order they were set, each ended with a new line.
  [[nodiscard]] std::string to_text() const;

  // Reading. A line that is not a comment or `name = value`, and a name
  // given twice (the first is kept), go into `problems`.
  [[nodiscard]] static Values from_text(std::string_view text);

  // Each puts the named value into `into` and returns true. If the name is
  // not there, or its value is not of the kind asked for (which is added to
  // `problems`), `into` is left as it was and false is returned.
  bool text(std::string_view name, std::string &into);
  bool flag(std::string_view name, bool &into);
  bool count(std::string_view name, std::uint32_t &into);
  // As many numbers as `into` has room for, no more and no fewer.
  bool numbers(std::string_view name, std::span<float> into);

  // What could not be made sense of so far, each as a sentence.
  [[nodiscard]] std::span<const std::string> problems() const { return m_problems; }
  // The names no read has asked for yet, in the file's order.
  [[nodiscard]] std::vector<std::string> unread() const;

private:
  struct Line {
    // Empty for a comment, whose words are then in `value`.
    std::string name;
    std::string value;
    bool read = false;
  };

  void set(std::string_view name, std::string value);
  // The line with this name, marked as read, or null.
  const Line *find(std::string_view name);

  std::vector<Line> m_lines;
  std::vector<std::string> m_problems;
};

} // namespace airship::core
