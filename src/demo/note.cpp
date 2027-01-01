module airship.demo;

import std;
import glm;
import airship.core;
import airship.gfx;
import airship.sim;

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
static_assert(floats_in<gfx::SkyStyle> == 9);
static_assert(floats_in<gfx::Moon> == 15);
static_assert(floats_in<gfx::Stars> == 9);
static_assert(floats_in<gfx::Cloud> == 10);
static_assert(floats_in<gfx::CloudLayer> == 12);
static_assert(floats_in<gfx::PointLight> == 8);
static_assert(floats_in<gfx::DayCycle> == 9);
static_assert(floats_in<gfx::Smoothing> == 3);
static_assert(floats_in<gfx::Surroundings> == 9);
static_assert(floats_in<gfx::Sea> == 10);
// Two whole numbers and five floats, each the size of a float.
static_assert(floats_in<sim::WaveSettings> == 7);

// The sun and the display are not all floats, so they cannot be counted that
// way. Each is checked to be exactly as big as the members the list below
// names, added up; a member more makes it bigger and stops the build here.
// (The sum is exact because every member is made of 4-byte pieces, so no
// compiler leaves a gap between two of them.)
static_assert(sizeof(gfx::Sun) == sizeof(gfx::Sun::towards) + sizeof(gfx::Sun::colour) +
                                      sizeof(gfx::Sun::surroundings) + sizeof(gfx::Sun::air) +
                                      sizeof(gfx::Sun::style) + sizeof(gfx::Sun::moon) +
                                      sizeof(gfx::Sun::stars) + sizeof(gfx::Sun::cloud) +
                                      sizeof(gfx::Sun::clouds) + sizeof(gfx::Sun::sea));
static_assert(sizeof(gfx::Display) ==
              sizeof(gfx::Display::exposure_stops) + sizeof(gfx::Display::tone_map) +
                  sizeof(gfx::Display::smoothing) + sizeof(gfx::Display::cloud_detail));

// Settings a note may name that are no longer there: the light from the
// surroundings set by hand for each time of day, and what it was multiplied
// by, which a sky's own light replaced (docs/notes/night.md).
constexpr std::array<std::string_view, 4> settings_gone{
    "cycle.day_surroundings", "cycle.twilight_surroundings", "cycle.night_surroundings",
    "sun.surroundings_tint"};

// The tone-mapping curves by name, in the order of gfx::ToneMap's numbers.
constexpr std::array<std::string_view, 4> tone_map_names{"clamp", "reinhard", "aces", "neutral"};
// How big the clouds are drawn by name, in the order of gfx::CloudDetail's
// numbers.
constexpr std::array<std::string_view, 2> cloud_detail_names{"full", "half"};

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
    io("cycle.day_exposure", note.cycle->day_exposure);
    io("cycle.twilight_exposure", note.cycle->twilight_exposure);
    io("cycle.night_exposure", note.cycle->night_exposure);
  }

  io.direction("sun.towards", note.sun.towards);
  io("sun.colour", note.sun.colour);
  io("sun.surroundings.overhead", note.sun.surroundings.overhead, not_below_nothing);
  io("sun.surroundings.horizon", note.sun.surroundings.horizon, not_below_nothing);
  io("sun.surroundings.below", note.sun.surroundings.below, not_below_nothing);
  io("sky.air_on_sunlight", note.sun.style.air_on_sunlight);
  io("sky.lowest_light", note.sun.style.lowest_light);
  io("sky.disc_size", note.sun.style.disc_size);
  io("sky.disc_brightness", note.sun.style.disc_brightness);
  io("sky.sky_brightness", note.sun.style.sky_brightness);
  io("sky.sky_tint", note.sun.style.sky_tint);
  io("sky.air_distance", note.sun.style.air_distance, not_below_nothing);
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
  if (note.sun.cloud) {
    io("cloud.centre", note.sun.cloud->centre);
    io("cloud.size", note.sun.cloud->size, not_below_nothing);
    io("cloud.seed", note.sun.cloud->seed, not_below_nothing);
    io("cloud.thickness", note.sun.cloud->thickness, not_below_nothing);
    io("cloud.wisps", note.sun.cloud->wisps, Limits{.least = 0.0F, .most = 1.0F});
    io("cloud.glow", note.sun.cloud->glow, not_below_nothing);
  }
  if (note.sun.clouds) {
    io("clouds.base", note.sun.clouds->base);
    io("clouds.height", note.sun.clouds->height, not_below_nothing);
    io("clouds.cover", note.sun.clouds->cover, Limits{.least = 0.0F, .most = 1.0F});
    io("clouds.size", note.sun.clouds->size, not_below_nothing);
    io("clouds.towards", note.sun.clouds->towards);
    io("clouds.speed", note.sun.clouds->speed, not_below_nothing);
    io("clouds.seed", note.sun.clouds->seed, not_below_nothing);
    io("clouds.thickness", note.sun.clouds->thickness, not_below_nothing);
    io("clouds.wisps", note.sun.clouds->wisps, Limits{.least = 0.0F, .most = 1.0F});
    io("clouds.glow", note.sun.clouds->glow, not_below_nothing);
    io("clouds.step_rate", note.sun.clouds->step_rate,
       Limits{.least = 1.0F, .most = gfx::CloudLayer::most_step_rate});
    io("clouds.reach", note.sun.clouds->reach,
       Limits{.least = gfx::CloudLayer::least_reach, .most = gfx::CloudLayer::most_reach});
  }
  if (note.sun.sea) {
    io("sea.level", note.sun.sea->level, Limits{.least = gfx::Sea::lowest_level});
    io("sea.colour", note.sun.sea->colour, not_below_nothing);
    io("sea.roughness", note.sun.sea->roughness, Limits{.least = 0.0F, .most = 1.0F});
    io("sea.ripples", note.sun.sea->ripples,
       Limits{.least = 0.0F, .most = gfx::SeaSurface::most_ripples});
    io("sea.ripple_size", note.sun.sea->ripple_size,
       Limits{.least = gfx::SeaSurface::least_ripple_size, .most = 1e6F});
    io("sea.ripple_towards", note.sun.sea->ripple_towards);
    io("sea.ripple_speed", note.sun.sea->ripple_speed, not_below_nothing);
    io("sea.moved_by_waves", note.sun.sea->moved_by_waves);
  }
  if (note.waves) {
    // Each within what sim::make_waves will make a sea from, and no more
    // trains than a frame can be told of, so that what is drawn is all of
    // what the game has.
    sim::WaveSettings &waves = *note.waves;
    io("waves.seed", waves.seed, Limits{.least = 0.0F});
    // The count goes through a whole number that cannot be below nothing,
    // which is what a note holds. It is put back only if the note changed
    // it: a setting a note does not name stays as it was, a count the scene
    // has out of range too.
    const auto count_before = static_cast<std::uint32_t>(std::max(waves.count, 1));
    std::uint32_t count = count_before;
    io("waves.count", count,
       Limits{.least = 1.0F, .most = static_cast<float>(gfx::most_sea_waves)});
    if (count != count_before) {
      waves.count = static_cast<int>(count);
    }
    io("waves.towards", waves.towards);
    io("waves.spread", waves.spread);
    io("waves.longest", waves.longest, Limits{.least = 0.1F, .most = 1e4F});
    io("waves.shorter", waves.shorter, Limits{.least = 0.05F, .most = 0.95F});
    io("waves.steepness", waves.steepness, Limits{.least = 0.0F, .most = sim::steepest});
  }

  for (std::size_t i = 0; i < note.lights.size(); ++i) {
    io(std::format("light.{}.place", i), note.lights[i].place);
    io(std::format("light.{}.colour", i), note.lights[i].colour);
    io(std::format("light.{}.reach", i), note.lights[i].reach);
    io(std::format("light.{}.size", i), note.lights[i].size);
  }

  io("display.exposure_stops", note.display.exposure_stops);
  io("display.tone_map", note.display.tone_map);
  io("display.cloud_detail", note.display.cloud_detail);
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
  io("shadows.by_rays", note.shadows_by_rays);
  io("shadows.sun_width", note.shadow_sun_width,
     Limits{.least = 0.0F, .most = gfx::widest_shadow_sun});
  io("shadows.edge_rays", note.shadow_edge_rays,
     Limits{.least = 1.0F, .most = static_cast<float>(gfx::most_edge_rays)});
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
  void operator()(std::string_view name, gfx::CloudDetail detail) const {
    values->set_text(name, cloud_detail_names.at(std::to_underlying(detail)));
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
  void operator()(std::string_view name, gfx::CloudDetail &detail) const {
    std::string text;
    if (!values->text(name, text)) {
      return;
    }
    const auto found = std::ranges::find(cloud_detail_names, text);
    if (found == cloud_detail_names.end()) {
      problems->push_back(
          std::format("'{}' is '{}', which is not a size the clouds are drawn at", name, text));
      return;
    }
    detail = static_cast<gfx::CloudDetail>(found - cloud_detail_names.begin());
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
  // Settings there once were, which notes and recordings saved before they
  // went still name. They are passed over without a word: a recording would
  // otherwise complain of each in every frame. (Asked for as text, which
  // anything is, so that they count as read.)
  for (const std::string_view gone : settings_gone) {
    std::string ignored;
    values.text(gone, ignored);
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
