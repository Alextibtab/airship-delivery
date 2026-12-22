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

// The sun and the display are not all floats, so they cannot be counted that
// way. Each is checked to be exactly as big as the members the list below
// names, added up; a member more makes it bigger and stops the build here.
// (The sum is exact because every member is made of 4-byte pieces, so no
// compiler leaves a gap between two of them.)
static_assert(sizeof(gfx::Sun) == sizeof(gfx::Sun::towards) + sizeof(gfx::Sun::colour) +
                                      sizeof(gfx::Sun::surroundings) + sizeof(gfx::Sun::air) +
                                      sizeof(gfx::Sun::style) + sizeof(gfx::Sun::moon) +
                                      sizeof(gfx::Sun::stars) +
                                      sizeof(gfx::Sun::surroundings_tint));
static_assert(sizeof(gfx::Display) == sizeof(gfx::Display::exposure_stops) +
                                          sizeof(gfx::Display::tone_map) +
                                          sizeof(gfx::Display::smoothing));

// The tone-mapping curves by name, in the order of gfx::ToneMap's numbers.
constexpr std::array<std::string_view, 4> tone_map_names{"clamp", "reinhard", "aces", "neutral"};

// The furthest from nothing that any setting may be. No dial comes near it. It
// is there because a file may say anything, and the renderer's sums run out of
// numbers for a camera or a clock put absurdly far off.
constexpr float furthest = 1e6F;

// What a setting may be, both ends included. For a setting of several numbers
// it holds for each of them.
struct Limits {
  float least = -furthest;
  float most = furthest;

  // Not a number is not within any limits: it fails every comparison.
  [[nodiscard]] bool hold(float number) const { return number >= least && number <= most; }
};
constexpr Limits not_below_nothing{.least = 0.0F};

// Every setting of a note, each with its name in the file. It is one list for
// both directions: `io` is called with a name and the setting it belongs to,
// and is a Writer, which puts the setting into the values, or a Reader, which
// fills the setting from them. Writing the list once is what keeps the two
// from drifting apart.
//
// Where the renderer refuses some numbers, which would end the game, the
// setting is given with the limits it has to be within.
template <typename Io>
void each_setting(Io &io, Note &note) {
  io("title", note.title);
  io("description", note.description);
  io("scene", note.scene);

  io("camera.position", note.camera_position);
  io("camera.orientation", note.camera_orientation);
  // In radians: from about half a degree to just short of half a turn.
  io("camera.vertical_fov", note.camera_vertical_fov, Limits{.least = 0.01F, .most = 3.1F});
  io("time.seconds", note.seconds, not_below_nothing);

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

  io.direction("sun.towards", note.sun.towards);
  io("sun.colour", note.sun.colour);
  io("sun.surroundings.overhead", note.sun.surroundings.overhead, not_below_nothing);
  io("sun.surroundings.horizon", note.sun.surroundings.horizon, not_below_nothing);
  io("sun.surroundings.below", note.sun.surroundings.below, not_below_nothing);
  io("sun.surroundings_tint", note.sun.surroundings_tint);
  io("sky.air_on_sunlight", note.sun.style.air_on_sunlight);
  io("sky.lowest_light", note.sun.style.lowest_light);
  io("sky.disc_size", note.sun.style.disc_size);
  io("sky.disc_brightness", note.sun.style.disc_brightness);
  io("sky.sky_brightness", note.sun.style.sky_brightness);
  io("sky.sky_tint", note.sun.style.sky_tint);
  if (note.sun.air) {
    // What gfx::Atmosphere may be. That its top is above its ground takes two
    // settings to say, and is looked at in read_over.
    constexpr Limits thickness{.least = 0.01F};
    io("air.ground_radius", note.sun.air->ground_radius, Limits{.least = 1.0F});
    io("air.top_radius", note.sun.air->top_radius);
    io("air.rayleigh_scattering", note.sun.air->rayleigh_scattering, not_below_nothing);
    io("air.rayleigh_height", note.sun.air->rayleigh_height, thickness);
    io("air.mie_scattering", note.sun.air->mie_scattering, not_below_nothing);
    io("air.mie_absorption", note.sun.air->mie_absorption, not_below_nothing);
    io("air.mie_height", note.sun.air->mie_height, thickness);
    io("air.mie_asymmetry", note.sun.air->mie_asymmetry, Limits{.least = -0.999F, .most = 0.999F});
    io("air.ozone_absorption", note.sun.air->ozone_absorption, not_below_nothing);
    io("air.ozone_centre", note.sun.air->ozone_centre);
    io("air.ozone_half_width", note.sun.air->ozone_half_width, thickness);
    io("air.ground_albedo", note.sun.air->ground_albedo, Limits{.least = 0.0F, .most = 1.0F});
  }
  if (note.sun.moon) {
    io.direction("moon.towards", note.sun.moon->towards);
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
    io("smoothing.cycle", note.display.smoothing->cycle,
       Limits{.least = 1.0F, .most = static_cast<float>(gfx::longest_jitter_cycle)});
    io("smoothing.fresh_share", note.display.smoothing->fresh_share,
       Limits{.least = 0.001F, .most = 1.0F});
    io("smoothing.spread", note.display.smoothing->spread, not_below_nothing);
  }

  io("surfaces.bump_strength", note.bump_strength, not_below_nothing);
  io("shadows.colour_stretches", note.colour_stretches);
}

// Puts each setting into the values. The settings are taken by reference to
// something that can change only because each_setting serves the Reader too;
// nothing here changes one. Nor does it look at the limits: what is written
// is what the game was drawing with.
struct Writer {
  core::Values *values;

  void operator()(std::string_view name, const std::string &text) const {
    values->set_text(name, text);
  }
  void operator()(std::string_view name, bool on) const { values->set_flag(name, on); }
  void operator()(std::string_view name, std::uint32_t count, Limits /*limits*/) const {
    values->set_count(name, count);
  }
  void operator()(std::string_view name, float number, Limits /*limits*/ = {}) const {
    values->set_numbers(name, std::array{number});
  }
  void operator()(std::string_view name, glm::vec3 vector, Limits /*limits*/ = {}) const {
    values->set_numbers(name, std::array{vector.x, vector.y, vector.z});
  }
  void operator()(std::string_view name, glm::quat turn) const {
    values->set_numbers(name, std::array{turn.w, turn.x, turn.y, turn.z});
  }
  void operator()(std::string_view name, gfx::ToneMap curve) const {
    values->set_text(name, tone_map_names.at(std::to_underlying(curve)));
  }
  void direction(std::string_view name, glm::vec3 towards) const { (*this)(name, towards); }
  // Whether something a note can switch on and off is on.
  void whether(std::string_view name, const std::optional<gfx::Smoothing> &smoothing) const {
    values->set_flag(name, smoothing.has_value());
  }
};

// Fills each setting from the values, where they name it with something it can
// be. Where they do not, the setting stays as it was.
struct Reader {
  core::Values *values;
  // What the values could not say themselves: a name that is not one of a
  // list's, or a number outside a setting's limits.
  std::vector<std::string> *problems;

  void operator()(std::string_view name, std::string &text) const {
    static_cast<void>(values->text(name, text));
  }
  void operator()(std::string_view name, bool &on) const {
    static_cast<void>(values->flag(name, on));
  }
  void operator()(std::string_view name, std::uint32_t &count, Limits limits) const {
    std::uint32_t read = 0;
    if (values->count(name, read) && within(name, static_cast<float>(read), limits)) {
      count = read;
    }
  }
  void operator()(std::string_view name, float &number, Limits limits = {}) const {
    float read = 0.0F;
    if (values->numbers(name, std::span{&read, 1}) && within(name, read, limits)) {
      number = read;
    }
  }
  void operator()(std::string_view name, glm::vec3 &vector, Limits limits = {}) const {
    std::array<float, 3> numbers{};
    if (values->numbers(name, numbers) && all_within(name, numbers, limits)) {
      vector = {numbers[0], numbers[1], numbers[2]};
    }
  }
  // Three numbers that say which way something is. They need not be one unit
  // long, but nothing at all is not a direction.
  void direction(std::string_view name, glm::vec3 &towards) const {
    glm::vec3 read = towards;
    (*this)(name, read);
    if (!gfx::one_unit_long(read)) {
      problems->push_back(std::format("'{}' has no length, so it is not a direction", name));
      return;
    }
    towards = read;
  }
  void operator()(std::string_view name, glm::quat &turn) const {
    std::array<float, 4> numbers{};
    if (!values->numbers(name, numbers) || !all_within(name, numbers, {})) {
      return;
    }
    // glm's quaternion is made from w first, then x, y and z.
    const glm::quat read{numbers[0], numbers[1], numbers[2], numbers[3]};
    const float length = glm::length(read);
    if (!(length > 0.0F)) {
      problems->push_back(std::format("'{}' has no length, so it is not a direction", name));
      return;
    }
    // Only a quaternion one unit long turns things without stretching them.
    // One the game wrote is, to the last digits, and is kept as it is; one
    // typed in by hand is made so.
    turn = std::abs(length - 1.0F) < 1e-5F ? read : read / length;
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

private:
  // Whether a number is one its setting can be; if not, that is a problem.
  [[nodiscard]] bool within(std::string_view name, float number, Limits limits) const {
    if (limits.hold(number)) {
      return true;
    }
    problems->push_back(std::format("'{}' cannot be {}: it must be from {} to {}", name, number,
                                    limits.least, limits.most));
    return false;
  }
  // The same for each of several. The first that is not is the one told of.
  [[nodiscard]] bool all_within(std::string_view name, std::span<const float> numbers,
                                Limits limits) const {
    return std::ranges::all_of(numbers, [&](float number) { return within(name, number, limits); });
  }
};

// Whether two settings differ by more than the last digits, in which the same
// sum may come out differently on two machines.
bool differ(glm::vec3 a, glm::vec3 b) {
  return glm::length(a - b) > (1e-3F * glm::length(b)) + 1e-6F;
}

// In a scene with a day and a night, the time of day decides some of the other
// settings, afresh every frame (gfx::day_look), and what a note says of them
// is lost. A note the game wrote says what its time of day decides, and
// nothing is amiss. One that says something else is told of here.
void report_overruled(core::Values &values, const Note &note, std::vector<std::string> &problems) {
  if (!note.cycle) {
    return;
  }
  const auto check = [&](std::string_view name, bool differs) {
    // Asked for as text, which anything is, to see whether the note names it.
    std::string ignored;
    if (differs && values.text(name, ignored)) {
      problems.push_back(
          std::format("'{}' is decided by the time of day here, not by the note", name));
    }
  };
  const gfx::DayLook look = gfx::day_look(*note.cycle);
  const auto unit = [](glm::vec3 towards) { return gfx::one_unit_long(towards).value_or(towards); };
  check("sun.towards", differ(unit(note.sun.towards), look.towards_sun));
  if (note.sun.moon) {
    check("moon.towards", differ(unit(note.sun.moon->towards), look.towards_moon));
  }
  check("sun.surroundings_tint", differ(note.sun.surroundings_tint, look.surroundings));
  check("display.exposure_stops",
        std::abs(note.display.exposure_stops - look.exposure_stops) > 1e-3F);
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
  // The forms of these that take an error_code report through it and do not
  // throw: a full disk or a folder that may not be written is no reason to
  // end the game.
  std::error_code error;
  std::filesystem::create_directories(folder, error);
  if (error) {
    return std::unexpected(
        std::format("the folder {} could not be made: {}", folder.string(), error.message()));
  }
  const std::string name = file_name(note, saved);
  const std::string_view before_ending = std::string_view{name}.substr(0, name.rfind('.'));
  std::filesystem::path file = folder / name;
  for (int copy = 2; std::filesystem::exists(file, error); ++copy) {
    file = folder / std::format("{}-{}.note", before_ending, copy);
  }
  std::ofstream out{file, std::ios::binary};
  out << to_text(note, remarks);
  out.close();
  if (!out) {
    return std::unexpected(std::format("{} could not be written", file.string()));
  }
  return file;
}

std::optional<std::string> scene_named_in(std::string_view text) {
  core::Values values = core::Values::from_text(text);
  std::string scene;
  if (!values.text("scene", scene) || scene.empty()) {
    return std::nullopt;
  }
  return scene;
}

std::vector<std::string> read_over(std::string_view text, Note &note) {
  core::Values values = core::Values::from_text(text);
  std::vector<std::string> problems;
  Reader reader{.values = &values, .problems = &problems};
  const std::optional<gfx::Atmosphere> air_before = note.sun.air;
  each_setting(reader, note);
  if (note.sun.air && air_before && !(note.sun.air->top_radius > note.sun.air->ground_radius)) {
    problems.push_back(std::format("'air.top_radius' must be more than 'air.ground_radius', and "
                                   "they came to {} and {}: both stay as they were",
                                   note.sun.air->top_radius, note.sun.air->ground_radius));
    note.sun.air->top_radius = air_before->top_radius;
    note.sun.air->ground_radius = air_before->ground_radius;
  }
  report_overruled(values, note, problems);
  problems.insert(problems.begin(), values.problems().begin(), values.problems().end());
  for (const std::string &name : values.unread()) {
    problems.push_back(std::format("there is no setting called '{}' here", name));
  }
  return problems;
}

} // namespace airship::demo
