module airship.core;

import std;

namespace airship::core {

namespace {

constexpr std::string_view blanks = " \t\r";

std::string_view trimmed(std::string_view words) {
  const std::size_t first = words.find_first_not_of(blanks);
  if (first == std::string_view::npos) {
    return {};
  }
  return words.substr(first, words.find_last_not_of(blanks) - first + 1);
}

bool is_name(std::string_view name) {
  return !name.empty() && name.front() != '#' && name.find_first_of(" \t\r\n=") == name.npos;
}

// A text on one line: a new line becomes the two characters `\n`, and a
// backslash is doubled so that it is not taken for the start of one.
std::string on_one_line(std::string_view text) {
  std::string line;
  for (const char character : text) {
    if (character == '\n') {
      line += "\\n";
    } else if (character == '\\') {
      line += "\\\\";
    } else if (character != '\r') {
      line += character;
    }
  }
  return line;
}

std::string from_one_line(std::string_view line) {
  std::string text;
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '\\' && i + 1 < line.size()) {
      ++i;
      text += line[i] == 'n' ? '\n' : line[i];
    } else {
      text += line[i];
    }
  }
  return text;
}

// The whole of `text` as a number, or nothing. std::from_chars reads a number
// from the start of some characters and says where it stopped: it uses no
// locale, so a full stop is the decimal point on every machine, and it reads
// back exactly what std::format wrote.
template <typename Number>
std::optional<Number> number_from(std::string_view text) {
  Number number{};
  const char *const end = text.data() + text.size();
  const auto [stopped, error] = std::from_chars(text.data(), end, number);
  if (error != std::errc{} || stopped != end) {
    return std::nullopt;
  }
  return number;
}

} // namespace

void Values::comment(std::string_view words) {
  m_lines.push_back({.name = {}, .value = on_one_line(trimmed(words))});
}

void Values::set(std::string_view name, std::string value) {
  if (!is_name(name)) {
    throw std::invalid_argument{std::format("'{}' cannot be the name of a value", name)};
  }
  const auto found = std::ranges::find(m_lines, name, &Line::name);
  if (found != m_lines.end()) {
    found->value = std::move(value);
  } else {
    m_lines.push_back({.name = std::string{name}, .value = std::move(value)});
  }
}

void Values::set_text(std::string_view name, std::string_view text) {
  set(name, on_one_line(trimmed(text)));
}

void Values::set_flag(std::string_view name, bool on) {
  set(name, on ? "yes" : "no");
}

void Values::set_count(std::string_view name, std::uint32_t count) {
  set(name, std::format("{}", count));
}

void Values::set_numbers(std::string_view name, std::span<const float> numbers) {
  std::string value;
  for (const float number : numbers) {
    // With no precision asked for, std::format writes the shortest digits
    // that read back as the same float.
    value += std::format("{}{}", value.empty() ? "" : " ", number);
  }
  set(name, std::move(value));
}

std::string Values::to_text() const {
  std::string text;
  for (const Line &line : m_lines) {
    text += line.name.empty() ? std::format("# {}\n", line.value)
                              : std::format("{} = {}\n", line.name, line.value);
  }
  return text;
}

Values Values::from_text(std::string_view text) {
  Values values;
  std::size_t number = 0;
  for (const auto part : std::views::split(text, '\n')) {
    ++number;
    const std::string_view line = trimmed(std::string_view{part});
    if (line.empty()) {
      continue;
    }
    if (line.front() == '#') {
      values.m_lines.push_back({.name = {}, .value = std::string{trimmed(line.substr(1))}});
      continue;
    }
    const std::size_t equals = line.find('=');
    const std::string_view name = trimmed(line.substr(0, equals));
    if (equals == std::string_view::npos || !is_name(name)) {
      values.m_problems.push_back(std::format("line {} is not 'name = value': {}", number, line));
    } else if (std::ranges::contains(values.m_lines, name, &Line::name)) {
      values.m_problems.push_back(
          std::format("line {} gives '{}' a second time; the first is kept", number, name));
    } else {
      values.m_lines.push_back(
          {.name = std::string{name}, .value = std::string{trimmed(line.substr(equals + 1))}});
    }
  }
  return values;
}

const Values::Line *Values::find(std::string_view name) {
  const auto found = std::ranges::find(m_lines, name, &Line::name);
  if (name.empty() || found == m_lines.end()) {
    return nullptr;
  }
  found->read = true;
  return &*found;
}

bool Values::text(std::string_view name, std::string &into) {
  const Line *const line = find(name);
  if (line == nullptr) {
    return false;
  }
  into = from_one_line(line->value);
  return true;
}

bool Values::flag(std::string_view name, bool &into) {
  const Line *const line = find(name);
  if (line == nullptr) {
    return false;
  }
  if (line->value != "yes" && line->value != "no") {
    m_problems.push_back(std::format("'{}' is '{}', not yes or no", name, line->value));
    return false;
  }
  into = line->value == "yes";
  return true;
}

bool Values::count(std::string_view name, std::uint32_t &into) {
  const Line *const line = find(name);
  if (line == nullptr) {
    return false;
  }
  const auto number = number_from<std::uint32_t>(line->value);
  if (!number) {
    m_problems.push_back(std::format("'{}' is '{}', not a whole number", name, line->value));
    return false;
  }
  into = *number;
  return true;
}

bool Values::numbers(std::string_view name, std::span<float> into) {
  const Line *const line = find(name);
  if (line == nullptr) {
    return false;
  }
  // Read into a list of their own first, so that `into` is not left half
  // changed by a value that turns out wrong part of the way along.
  std::vector<float> read;
  // Word by word, with any run of spaces or tabs between.
  std::string_view rest = trimmed(line->value);
  while (!rest.empty()) {
    const std::string_view word = rest.substr(0, rest.find_first_of(blanks));
    rest = trimmed(rest.substr(word.size()));
    const auto number = number_from<float>(word);
    if (!number) {
      m_problems.push_back(std::format("'{}' has '{}' in it, which is not a number", name, word));
      return false;
    }
    read.push_back(*number);
  }
  if (read.size() != into.size()) {
    m_problems.push_back(std::format("'{}' has {} number(s) where {} belong: {}", name, read.size(),
                                     into.size(), line->value));
    return false;
  }
  std::ranges::copy(read, into.begin());
  return true;
}

std::vector<std::string> Values::unread() const {
  std::vector<std::string> names;
  for (const Line &line : m_lines) {
    if (!line.name.empty() && !line.read) {
      names.push_back(line.name);
    }
  }
  return names;
}

} // namespace airship::core
