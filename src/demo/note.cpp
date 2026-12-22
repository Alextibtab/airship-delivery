module airship.demo;

import std;
import glm;
import airship.core;
import airship.gfx;

namespace airship::demo {

namespace {

// A tripwire. The list of settings in each_setting below is written out by
// hand, so a dial added to one of these types would be missing from every
// note until someone remembered to add it. Each type here is nothing but
// floats (a bool takes the room of one), so its size counts its settings, and
// adding one stops the build at this line. When it does: add the setting to
// each_setting, then put the count right here.
template <typename Settings>
constexpr std::size_t floats_in = sizeof(Settings) / sizeof(float);
static_assert(floats_in<gfx::Atmosphere> == 16);
static_assert(floats_in<gfx::SkyStyle> == 8);
static_assert(floats_in<gfx::Moon> == 15);
static_assert(floats_in<gfx::Stars> == 9);
static_assert(floats_in<gfx::PointLight> == 8);
static_assert(floats_in<gfx::DayCycle> == 18);
static_assert(floats_in<gfx::Smoothing> == 3);
static_assert(floats_in<gfx::Surroundings> == 9);

// The tone-mapping curves by name, in the order of gfx::ToneMap's numbers.
constexpr std::array<std::string_view, 4> tone_map_names{"clamp", "reinhard", "aces", "neutral"};

// Every setting of a note, each with its name in the file. It is one list for
// both directions: `io` is called with a name and the setting it belongs to,
// and is a Writer, which puts the setting into the values, or a Reader, which
// fills the setting from them. Writing the list once is what keeps the two
// from drifting apart.
template <typename Io>
void each_setting(Io &io, Note &note) {
  io("title", note.title);
  io("description", note.description);
  io("scene", note.scene);

  io("camera.position", note.camera_position);
  io("camera.orientation", note.camera_orientation);
  io("camera.vertical_fov", note.camera_vertical_fov);
  io("time.seconds", note.seconds);

  if (note.cycle) {
    io("cycle.hours", note.cycle->hours);
    io("cycle.hours_per_second", note.cycle->hours_per_second);
    io("cycle.running", note.cycle->running);
    io("cycle.latitude", note.cycle->latitude);
    io("cycle.season", note.cycle->season);
    io("cycle.moon_age", note.cycle->moon_age);
    io("cycle.day_surroundings", note.cycle->day_surroundings);
    io("cycle.twilight_surroundings", note.cycle->twilight_surroundings);
    io("cycle.night_surroundings", note.cycle->night_surroundings);
    io("cycle.day_exposure", note.cycle->day_exposure);
    io("cycle.twilight_exposure", note.cycle->twilight_exposure);
    io("cycle.night_exposure", note.cycle->night_exposure);
  }

  io("sun.towards", note.sun.towards);
  io("sun.colour", note.sun.colour);
  io("sun.surroundings.overhead", note.sun.surroundings.overhead);
  io("sun.surroundings.horizon", note.sun.surroundings.horizon);
  io("sun.surroundings.below", note.sun.surroundings.below);
  io("sun.surroundings_tint", note.sun.surroundings_tint);
  io("sky.air_on_sunlight", note.sun.style.air_on_sunlight);
  io("sky.lowest_light", note.sun.style.lowest_light);
  io("sky.disc_size", note.sun.style.disc_size);
  io("sky.disc_brightness", note.sun.style.disc_brightness);
  io("sky.sky_brightness", note.sun.style.sky_brightness);
  io("sky.sky_tint", note.sun.style.sky_tint);
  if (note.sun.air) {
    io("air.ground_radius", note.sun.air->ground_radius);
    io("air.top_radius", note.sun.air->top_radius);
    io("air.rayleigh_scattering", note.sun.air->rayleigh_scattering);
    io("air.rayleigh_height", note.sun.air->rayleigh_height);
    io("air.mie_scattering", note.sun.air->mie_scattering);
    io("air.mie_absorption", note.sun.air->mie_absorption);
    io("air.mie_height", note.sun.air->mie_height);
    io("air.mie_asymmetry", note.sun.air->mie_asymmetry);
    io("air.ozone_absorption", note.sun.air->ozone_absorption);
    io("air.ozone_centre", note.sun.air->ozone_centre);
    io("air.ozone_half_width", note.sun.air->ozone_half_width);
    io("air.ground_albedo", note.sun.air->ground_albedo);
  }
  if (note.sun.moon) {
    io("moon.towards", note.sun.moon->towards);
    io("moon.colour", note.sun.moon->colour);
    io("moon.air_on_moonlight", note.sun.moon->air_on_moonlight);
    io("moon.air_colour", note.sun.moon->air_colour);
    io("moon.sky_glow", note.sun.moon->sky_glow);
    io("moon.disc_size", note.sun.moon->disc_size);
    io("moon.disc_brightness", note.sun.moon->disc_brightness);
    io("moon.disc_tint", note.sun.moon->disc_tint);
    io("moon.phase", note.sun.moon->phase);
  }
  if (note.sun.stars) {
    io("stars.brightness", note.sun.stars->brightness);
    io("stars.density", note.sun.stars->density);
    io("stars.twinkle", note.sun.stars->twinkle);
    io("stars.twinkle_speed", note.sun.stars->twinkle_speed);
    io("stars.tint", note.sun.stars->tint);
    io("stars.gone_above", note.sun.stars->gone_above);
    io("stars.full_below", note.sun.stars->full_below);
  }

  for (std::size_t i = 0; i < note.lights.size(); ++i) {
    io(std::format("light.{}.place", i), note.lights[i].place);
    io(std::format("light.{}.colour", i), note.lights[i].colour);
    io(std::format("light.{}.reach", i), note.lights[i].reach);
    io(std::format("light.{}.size", i), note.lights[i].size);
  }

  io("display.exposure_stops", note.display.exposure_stops);
  io("display.tone_map", note.display.tone_map);
  // Smooth edges are the one thing the panel switches on and off, so the
  // note says which, and reading it switches them to match.
  io.whether("display.smooth_edges", note.display.smoothing);
  if (note.display.smoothing) {
    io("smoothing.cycle", note.display.smoothing->cycle);
    io("smoothing.fresh_share", note.display.smoothing->fresh_share);
    io("smoothing.spread", note.display.smoothing->spread);
  }

  io("surfaces.bump_strength", note.bump_strength);
  io("shadows.colour_stretches", note.colour_stretches);
}

// Puts each setting into the values. The settings are taken by reference to
// something that can change only because each_setting serves the Reader too;
// nothing here changes one.
struct Writer {
  core::Values *values;

  void operator()(std::string_view name, const std::string &text) const {
    values->set_text(name, text);
  }
  void operator()(std::string_view name, bool on) const { values->set_flag(name, on); }
  void operator()(std::string_view name, std::uint32_t count) const {
    values->set_count(name, count);
  }
  void operator()(std::string_view name, float number) const {
    values->set_numbers(name, std::array{number});
  }
  void operator()(std::string_view name, glm::vec3 vector) const {
    values->set_numbers(name, std::array{vector.x, vector.y, vector.z});
  }
  void operator()(std::string_view name, glm::quat turn) const {
    values->set_numbers(name, std::array{turn.w, turn.x, turn.y, turn.z});
  }
  void operator()(std::string_view name, gfx::ToneMap curve) const {
    values->set_text(name, tone_map_names.at(std::to_underlying(curve)));
  }
  // Whether something a note can switch on and off is on.
  void whether(std::string_view name, const std::optional<gfx::Smoothing> &smoothing) const {
    values->set_flag(name, smoothing.has_value());
  }
};

// Fills each setting from the values, where they name it.
struct Reader {
  core::Values *values;
  // What the values could not say themselves: a name that is not one of a
  // list's.
  std::vector<std::string> *problems;

  void operator()(std::string_view name, std::string &text) const {
    static_cast<void>(values->text(name, text));
  }
  void operator()(std::string_view name, bool &on) const {
    static_cast<void>(values->flag(name, on));
  }
  void operator()(std::string_view name, std::uint32_t &count) const {
    static_cast<void>(values->count(name, count));
  }
  void operator()(std::string_view name, float &number) const {
    static_cast<void>(values->numbers(name, std::span{&number, 1}));
  }
  void operator()(std::string_view name, glm::vec3 &vector) const {
    std::array<float, 3> numbers{};
    if (values->numbers(name, numbers)) {
      vector = {numbers[0], numbers[1], numbers[2]};
    }
  }
  void operator()(std::string_view name, glm::quat &turn) const {
    std::array<float, 4> numbers{};
    if (values->numbers(name, numbers)) {
      // glm's quaternion is made from w first, then x, y and z.
      turn = glm::quat{numbers[0], numbers[1], numbers[2], numbers[3]};
    }
  }
  void operator()(std::string_view name, gfx::ToneMap &curve) const {
    std::string text;
    if (!values->text(name, text)) {
      return;
    }
    const auto found = std::ranges::find(tone_map_names, text);
    if (found == tone_map_names.end()) {
      problems->push_back(
          std::format("'{}' is '{}', which is not a tone-mapping curve", name, text));
      return;
    }
    curve = static_cast<gfx::ToneMap>(found - tone_map_names.begin());
  }
  // Switches the thing on, as it is made, or off, if the values say which.
  void whether(std::string_view name, std::optional<gfx::Smoothing> &smoothing) const {
    bool on = smoothing.has_value();
    if (values->flag(name, on) && on != smoothing.has_value()) {
      smoothing = on ? std::optional{gfx::Smoothing{}} : std::nullopt;
    }
  }
};

// What the line that begins each later frame of a recording begins with. It
// is neither a setting nor a comment, so a file that is only a note cannot
// have one by accident.
constexpr std::string_view frame_mark = "--- frame ";

// Where the first frame's part of a recording's text ends: at the first line
// that begins a later frame, or at the end if it is only a note.
std::size_t end_of_first_frame(std::string_view text) {
  if (text.starts_with(frame_mark)) {
    return 0;
  }
  const std::string marked_line = std::format("\n{}", frame_mark);
  const std::size_t found = text.find(marked_line);
  return found == std::string_view::npos ? text.size() : found + 1;
}

// The lines of `now` that `before` does not have. Both are the settings of a
// frame, one to a line and each named once, so these are the settings that
// changed and the ones that are new.
std::string lines_changed(std::string_view before, std::string_view now) {
  std::unordered_set<std::string_view> had;
  for (const auto line : std::views::split(before, '\n')) {
    had.emplace(line);
  }
  std::string changed;
  for (const auto line : std::views::split(now, '\n')) {
    const std::string_view words{line};
    if (!words.empty() && !had.contains(words)) {
      changed += words;
      changed += '\n';
    }
  }
  return changed;
}

// Writes `text` as a new file in `folder` under `name`, or under that name
// with a number if it is taken.
std::expected<std::filesystem::path, std::string>
write_new_file(std::string_view text, const std::string &name,
               const std::filesystem::path &folder) {
  // The forms of these that take an error_code report through it and do not
  // throw: a full disk or a folder that may not be written is no reason to
  // end the game.
  std::error_code error;
  std::filesystem::create_directories(folder, error);
  if (error) {
    return std::unexpected(
        std::format("the folder {} could not be made: {}", folder.string(), error.message()));
  }
  const std::string_view before_ending = std::string_view{name}.substr(0, name.rfind('.'));
  std::filesystem::path file = folder / name;
  for (int copy = 2; std::filesystem::exists(file, error); ++copy) {
    file = folder / std::format("{}-{}.note", before_ending, copy);
  }
  std::ofstream out{file, std::ios::binary};
  out << text;
  out.close();
  if (!out) {
    return std::unexpected(std::format("{} could not be written", file.string()));
  }
  return file;
}

} // namespace

std::string to_text(const Note &note, std::span<const std::string> remarks) {
  core::Values values;
  for (const std::string &remark : remarks) {
    values.comment(remark);
  }
  // each_setting takes a note that can be changed, for the Reader's sake.
  // The Writer changes nothing; the copy is what lets it be handed one.
  Note copy = note;
  Writer writer{.values = &values};
  each_setting(writer, copy);
  return values.to_text();
}

std::string file_name(const Note &note, std::chrono::system_clock::time_point saved) {
  // Letters and digits are kept, in lower case, and each run of anything
  // else becomes one dash.
  std::string words;
  for (const char character : note.title) {
    const bool capital = character >= 'A' && character <= 'Z';
    const bool small = character >= 'a' && character <= 'z';
    const bool digit = character >= '0' && character <= '9';
    if (capital || small || digit) {
      // A capital's small letter is the same distance after it for all 26.
      words += capital ? static_cast<char>(character - 'A' + 'a') : character;
    } else if (!words.empty() && words.back() != '-') {
      words += '-';
    }
  }
  words.resize(std::min<std::size_t>(words.size(), 48));
  while (!words.empty() && words.back() == '-') {
    words.pop_back();
  }
  // Without the floor the seconds would be written with their fraction.
  return std::format("{:%Y-%m-%d-%H%M%S}-{}.note", std::chrono::floor<std::chrono::seconds>(saved),
                     words.empty() ? "untitled" : words);
}

std::expected<std::filesystem::path, std::string>
save(const Note &note, std::span<const std::string> remarks, const std::filesystem::path &folder,
     std::chrono::system_clock::time_point saved) {
  return write_new_file(to_text(note, remarks), file_name(note, saved), folder);
}

std::optional<std::string> scene_named_in(std::string_view text) {
  core::Values values = core::Values::from_text(text.substr(0, end_of_first_frame(text)));
  std::string scene;
  if (!values.text("scene", scene) || scene.empty()) {
    return std::nullopt;
  }
  return scene;
}

std::vector<std::string> read_over(std::string_view text, Note &note) {
  core::Values values = core::Values::from_text(text.substr(0, end_of_first_frame(text)));
  std::vector<std::string> problems;
  Reader reader{.values = &values, .problems = &problems};
  each_setting(reader, note);
  if (note.display.smoothing) {
    // The renderer refuses a cycle outside these, and a file may say anything.
    std::uint32_t &cycle = note.display.smoothing->cycle;
    cycle = std::clamp(cycle, 1U, gfx::longest_jitter_cycle);
  }
  problems.insert(problems.begin(), values.problems().begin(), values.problems().end());
  for (const std::string &name : values.unread()) {
    problems.push_back(std::format("there is no setting called '{}' here", name));
  }
  return problems;
}

bool Recording::add(const Note &note) {
  if (full()) {
    return false;
  }
  // Without its words, so that the same frame is the same text whatever is
  // in the panel's boxes at the time.
  Note frame = note;
  frame.title.clear();
  frame.description.clear();
  std::string now = demo::to_text(frame);
  if (m_first) {
    // Frames are numbered from one, and this is the one after those held.
    m_later += std::format("{}{}\n", frame_mark, m_frames + 1);
    m_later += lines_changed(m_last, now);
  } else {
    m_first = std::move(frame);
  }
  m_last = std::move(now);
  ++m_frames;
  return true;
}

void Recording::clear() {
  *this = {};
}

std::string Recording::to_text(std::string_view title, std::string_view description,
                               std::span<const std::string> remarks) const {
  if (!m_first) {
    throw std::logic_error{"A recording with no frames has no text."};
  }
  Note first = *m_first;
  first.title = title;
  first.description = description;
  std::string text = demo::to_text(first, remarks);
  if (m_frames > 1) {
    text += std::format("\n# The {} frames after the first. Under each line of dashes are the "
                        "settings that differ from the frame before.\n",
                        m_frames - 1);
    text += m_later;
  }
  return text;
}

std::expected<std::filesystem::path, std::string>
save(const Recording &recording, std::string_view title, std::string_view description,
     std::span<const std::string> remarks, const std::filesystem::path &folder,
     std::chrono::system_clock::time_point saved) {
  if (recording.frames() == 0) {
    return std::unexpected(std::string{"the recording has no frames"});
  }
  // Only the title is looked at for the file's name.
  Note named;
  named.title = title;
  return write_new_file(recording.to_text(title, description, remarks), file_name(named, saved),
                        folder);
}

Frames read_frames(std::string_view text, const Note &start) {
  Frames read;
  Note note = start;
  read.problems = read_over(text, note);
  read.frames.push_back(note);

  // Each later frame is read over the one before it, which is how it was
  // written: it names only what changed.
  std::string_view rest = text.substr(end_of_first_frame(text));
  while (!rest.empty() && read.frames.size() < Recording::most_frames) {
    // The line that begins the frame, which says nothing that is needed
    // (frames are counted here), then the frame's settings up to the next.
    const std::size_t line_end = rest.find('\n');
    rest.remove_prefix(line_end == std::string_view::npos ? rest.size() : line_end + 1);
    const std::size_t frame_end = end_of_first_frame(rest);
    for (std::string &problem : read_over(rest.substr(0, frame_end), note)) {
      read.problems.push_back(std::format("frame {}: {}", read.frames.size() + 1, problem));
    }
    read.frames.push_back(note);
    rest.remove_prefix(frame_end);
  }
  if (!rest.empty()) {
    read.problems.push_back(
        std::format("only the first {} frames were read; there are more", Recording::most_frames));
  }
  return read;
}

} // namespace airship::demo
