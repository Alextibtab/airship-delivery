export module airship.gfx:frame;

import std;
import glm;
import vulkan;
import :atmosphere;
import :device;
import :environment;
import :memory;
import :sea_bed;
import :sky_light;

export namespace airship::gfx {

// The light there is: a sun, far enough away that its rays are parallel, plus
// the light that arrives from everywhere else, the surroundings. How a surface
// answers to both is in docs/notes/materials.md. All the colours are linear
// red, green and blue.
//
// The light may be as bright as the scene calls for. What comes out brighter
// than a screen's white is dealt with as the picture goes to the window
// (gfx::Display): cut off at white unless a tone-mapping curve is chosen.
// Dials for how the sky and the sun look and light the scene, beside what the
// air works out for itself (docs/notes/sky.md, "Dials"). Each is neutral at
// its default, which gives the physical result; turned, it trades some of
// that for a look. They matter only for a sun with air.
struct SkyStyle {
  // How much the air colours and dims the sun's light on the scene: 1 as
  // the air has it, reddened and dimmed as the sun sets and gone once it is
  // down; 0 the sun's light as given, whatever its height; between, a mix.
  float air_on_sunlight = 1.0F;
  // The lowest the sun's light and shadows come from, in radians above the
  // horizon. The sky still shows the sun where it is; only the light stops
  // sinking, so that shadows do not run out to the horizon and the ground is
  // not lit edge-on as the sun sets. Its colour is still the setting sun's.
  // 0 leaves the light where the sun is.
  float lowest_light = 0.0F;
  // How big the sun's disc looks, as a multiple of the real sun's, which is
  // a little over half a degree across. Bigger, it is as bright as before,
  // only bigger: it does not light the scene any more. Held to at most 100
  // times, a disc some 54 degrees across.
  float disc_size = 1.0F;
  // How bright the disc is, as a multiple of what the sun's light makes it.
  float disc_brightness = 1.0F;
  // The sky's own light, beside the sun's disc, multiplied: a brightness and
  // a colour. Neither changes the light on the scene.
  float sky_brightness = 1.0F;
  glm::vec3 sky_tint{1.0F};
  // How many times further away than it is each thing is taken to be, for
  // the air in front of it (docs/notes/sky.md, "The air in front of the
  // scene"). 0 draws everything with no air in front; more than 1 gives a
  // small world the haze of a large one. It changes no light on the scene.
  float air_distance = 1.0F;
};

// The moon: a second light in the sky, and a disc lit by the sun
// (docs/notes/night.md). It needs air, as the sky does.
struct Moon {
  // Points from the scene towards the moon. Any length but zero.
  glm::vec3 towards{-0.3F, 0.6F, -0.7F};
  // Its light above the air, on a white surface facing it. The real full
  // moon gives about a 400 000th of the sun's light; a night that can be
  // seen by is far brighter, as films' nights are. This is about a
  // sixtieth of the default sun's, and a little blue.
  glm::vec3 colour{0.009F, 0.011F, 0.016F};
  // How much the air colours and dims its light on the scene, as
  // SkyStyle::air_on_sunlight does the sun's.
  float air_on_moonlight = 1.0F;
  // How much of the air's colouring shows in the moon's light, in the sky
  // and on the scene: 1 as a camera's long exposure has it, a second, dim
  // sunset round a setting moon and blue overhead; 0 as the eye has it, which
  // sees next to no colour by moonlight, so that the air only brightens and
  // dims the moon's own colour. The moon's disc is bright enough to keep its
  // colour either way, and reddens as it sets.
  float air_colour = 0.15F;
  // How bright the moon's light in the air is, beside its disc, as a
  // multiple of what its light makes it. It does not change the light on the
  // scene. A third, not 1: the moon here is thousands of times as bright as
  // the real one, so that the night can be seen by, and all of its glow would
  // wash the stars out of the sky.
  float sky_glow = 0.32F;
  // How big its disc looks, as a multiple of the real moon's, about half a
  // degree across. Bigger, it is as bright, only bigger. Held to at most 100
  // times, as the sun's is.
  float disc_size = 1.0F;
  // How bright its disc is, as a multiple of what its light makes it, and
  // its colour.
  float disc_brightness = 1.0F;
  glm::vec3 disc_tint{1.0F};
  // How much the disc shows its phase: 1 lit only where the sun lights it,
  // a crescent or a half as the sun and the moon stand; 0 always full.
  float phase = 1.0F;
};

// A cloud, drawn over the scene (docs/notes/clouds.md): a heap of soft blobs
// on a flat base, with its edges eaten away by noise. One cloud is where the
// clouds begin, and this is a description for trying it with, not the one a
// sky full of clouds will have.
struct Cloud {
  // The middle of the box it sits in, and the box's size, in metres. The
  // base is the box's bottom.
  glm::vec3 centre{0.0F, 1700.0F, 0.0F};
  glm::vec3 size{3200.0F, 1200.0F, 3200.0F};
  // Which cloud: each whole number from 0 to 1000 is another heap. A fraction
  // is dropped, and a number outside that is taken as the nearer end.
  float seed = 1.0F;
  // The share of light lost in each metre of the thickest cloud. Real
  // clouds are about 0.03 to 0.1; less makes a softer, hazier cloud.
  float thickness = 0.03F;
  // How much the edges are eaten away, from 0 (smooth blobs) to 1.
  float wisps = 0.6F;
  // What the light that has been turned many times inside the cloud is
  // multiplied by: the soft brightness of its body. 1 is the sum as it is;
  // 0 leaves only the light turned once.
  float glow = 1.0F;

  friend bool operator==(const Cloud &, const Cloud &) = default;
};

// A layer of clouds over the whole sky (docs/notes/clouds.md, "A sky of
// clouds"): cumulus on one flat base, as many of them as `cover` says, drawn
// out to 60 km from the camera. Where they are comes from a map that is the
// same every time (gfx::CloudCover), so the same numbers give the same sky.
struct CloudLayer {
  // How high the clouds' flat bases are, and how tall the tallest cloud
  // stands above them, in metres.
  float base = 900.0F;
  float height = 1500.0F;
  // The share of the sky that is cloud, from 0 (clear) to 1 (overcast). The
  // more there is, the taller the clouds grow.
  float cover = 0.4F;
  // How far across a small cloud is, in metres. The large ones are two or
  // three times that, and the pattern repeats after 64 of them.
  float size = 2500.0F;
  // The way the clouds drift, as a bearing in radians (0 north, a quarter
  // turn east), and how fast, in metres a second.
  float towards = 1.2F;
  float speed = 8.0F;
  // Which sky: each whole number from 0 to 1000 starts from another part of
  // the map. A fraction is dropped, and a number outside that is taken as the
  // nearer end.
  float seed = 1.0F;
  // As a single cloud's (Cloud): the share of light lost in each metre of
  // the thickest cloud, how much the edges are eaten away, and what the
  // light turned many times is multiplied by.
  float thickness = 0.03F;
  float wisps = 0.6F;
  float glow = 1.0F;

  // The most `step_rate` may be, and the nearest and furthest `reach`.
  static constexpr float most_step_rate = 8.0F;
  static constexpr float least_reach = 10'000.0F;
  static constexpr float most_reach = 60'000.0F;

  // How finely the walk through the layer steps (docs/notes/clouds.md, "The
  // walk"): it may take this many times the usual number of steps, and far
  // from the camera each step is this many times shorter. At 1 the steps at
  // the horizon are hundreds of metres long and far clouds are striped. At 4
  // they are not, seen from below the layer or inside it, which is why it is
  // 4; seen from above, the stripes are halved and some remain
  // (docs/reports/2026-12-24-cloud-stripes.pdf). It costs about two thirds
  // more of the card's time for an ordinary sky, and nearly twice the time
  // for a thin, wispy one. From 1 to `most_step_rate`.
  float step_rate = 4.0F;
  // How far from the camera the layer is drawn, over the ground, in metres.
  // The clouds shrink away over the last quarter of it. From `least_reach`
  // to `most_reach`.
  float reach = most_reach;

  friend bool operator==(const CloudLayer &, const CloudLayer &) = default;
};
// How fast a layer's clouds drift, east and south in metres a second: its
// bearing and speed as the two numbers the shaders move the clouds by. A
// layer whose numbers are not ordinary ones does not drift.
[[nodiscard]] glm::vec2 drift_of(const CloudLayer &layer);

// The sea (docs/notes/sea.md): a surface at one height that reaches the
// horizon. It is flat where no waves move it, and moved by the waves a frame
// is sent unless `moved_by_waves` says not. Like the cloud's, this is a
// description for trying it with.
struct Sea {
  // The lowest a sea may be set to lie, in metres: by the debug panel's
  // slider or by a note. Ground that is always under water need not be
  // drawn, and a scene decides what to leave out by this (the world scene's
  // ground, src/demo/demo.cpp), so a sea let down further would uncover the
  // gap.
  static constexpr float lowest_level = -10.0F;

  // How high it lies, in metres.
  float level = 0.0F;
  // The colour of the water itself: the share of the light going into it
  // that comes back out, linear red, green and blue. Deep sea water gives
  // back a few hundredths, most of that blue.
  glm::vec3 colour{0.006F, 0.03F, 0.06F};
  // How rough the water is between its ripples, from 0 (a mirror) to 1: the
  // rougher, the broader each glint of the sun and the more blurred the sky
  // seen in it.
  float roughness = 0.1F;
  // Ripples: small waves that tilt the way the surface faces and do not
  // move it. `ripples` is how steep they are, as a slope: 0 is a sea as flat
  // as glass, 0.1 a light breeze's, 0.2 a fresh one's. Far off, where a
  // ripple is smaller than a pixel, they are drawn as roughness instead.
  float ripples = 0.12F;
  // How long the largest ripple is, in metres. There are five sizes, each
  // half the one before.
  float ripple_size = 14.0F;
  // The way the ripples drift, as a bearing in radians clockwise from north,
  // and how fast the largest does, in metres a second. Smaller ones are
  // slower and go a little to either side.
  float ripple_towards = 1.2F;
  float ripple_speed = 1.6F;
  // Whether the waves a frame is sent (View::sea_waves) move the surface as
  // well as tilt the way it faces. Moved, a crest hides the trough behind it
  // and the water is where the game says it is; not moved, the sea is a
  // flat sheet lit as if it had waves, which is cheaper and is there to
  // compare with.
  bool moved_by_waves = true;
  // How much foam there is where the sea meets ground it has been told of
  // (SceneSource::sea_bed): at the water's edge and in lines coming in over
  // the shallows. 0 is none, 1 all of it.
  float foam = 1.0F;
};

// The stars, drawn in the sky behind everything (docs/notes/night.md). They
// need air, as the sky does.
struct Stars {
  // How bright they are. 1 makes the brightest about as bright as the sky
  // round the full moon.
  float brightness = 1.0F;
  // How many there are, as a multiple of about two thousand over the whole
  // sky; at most about eight times as many.
  float density = 1.0F;
  // How much they twinkle, from 0 (steady) to 1 (each fading to nothing and
  // back), and about how many times a second.
  float twinkle = 0.4F;
  float twinkle_speed = 1.5F;
  // A colour they are all multiplied by. Each also has a colour of its own,
  // from orange to bluish white.
  glm::vec3 tint{1.0F};
  // They fade in as the sun sets: none while it is higher than `gone_above`
  // radians, all once it is lower than `full_below`. Real stars are always
  // there, hidden by the sky's light; this is a dial for how soon they show.
  float gone_above = -0.035F;
  float full_below = -0.2F;
};

struct Sun {
  // Points from the scene towards the sun. Any length but zero.
  glm::vec3 towards{0.35F, 0.80F, 0.50F};
  // The sun's own light, on a surface that faces it squarely.
  glm::vec3 colour{0.75F, 0.72F, 0.65F};
  // Light from the sky and everything else round the scene. Without it,
  // anything turned away from the sun would be black. One colour from every
  // direction unless a scene says otherwise. The renderer works out what the
  // shader needs from these each time they change, which is quick while they
  // are one colour and takes a moment when they are not (gfx::SkyLight).
  // A sun with air has a sky, which lights the scene itself: these are then
  // not used (docs/notes/sky.md, "The sky lights the scene").
  Surroundings surroundings = Surroundings::even({0.25F, 0.28F, 0.35F});
  // The air the sun shines through. When there is one, the sky is drawn from
  // it behind the scene, in place of the clear colour, and `colour` is the
  // sun's light above the air (docs/notes/sky.md). The sunlight on the scene
  // is not yet coloured by the air, nor are the surroundings: those are
  // pieces to come.
  std::optional<Atmosphere> air{};
  SkyStyle style{};
  // The moon and the stars, for a sun with air.
  std::optional<Moon> moon{};
  std::optional<Stars> stars{};
  // A cloud, with or without air.
  std::optional<Cloud> cloud{};
  // A layer of clouds over the whole sky, with or without air. Drawn before
  // the single cloud when a scene has both.
  std::optional<CloudLayer> clouds{};
  // The sea, with or without air.
  std::optional<Sea> sea{};
};

// A direction in the sky as two angles, in radians, which are easier to set by
// hand than the three numbers of a vector.
struct SkyAngles {
  // The compass bearing: 0 is north (-Z) and a quarter turn is east (+X), so
  // it grows clockwise as seen from above.
  float bearing{};
  // The height above the horizon: 0 is on it and a quarter turn is straight
  // overhead.
  float elevation{};
};

// The direction those angles point in, one unit long: a Sun's `towards`.
[[nodiscard]] glm::vec3 direction_towards(SkyAngles angles);
// The angles of a direction of any length but zero, with the bearing from 0
// up to a whole turn. Straight up and straight down have no bearing; 0 is
// given. Throws Error if the direction has no length.
[[nodiscard]] SkyAngles sky_angles(glm::vec3 direction);

// A direction made one unit long, or none if it has no length to make one
// of (all zeros) or is not made of real numbers. The length is worked out
// with doubles: squaring a very long or a very short float gives infinity or
// zero, and a direction that is merely long or short would be lost.
[[nodiscard]] std::optional<glm::vec3> one_unit_long(glm::vec3 direction);

// The sun as it lights a scene seen from `eye` (in metres, its height being
// y): with air, its light is what gets through the air from above it to
// there (transmittance_to_top), by as much as the style's air_on_sunlight
// says, and it comes from no lower than the style's lowest_light, on the
// same bearing. The sky is drawn with the sun as given, whose light is the sun's
// above the air. Without air, the sun as given.
[[nodiscard]] Sun sun_on_scene(const Sun &sun, glm::vec3 eye);

// The moon's light on a scene seen from `eye`, through the air as the sun's
// is (by Moon::air_on_moonlight), and which way it comes from. None without
// air or a moon.
struct Moonlight {
  glm::vec3 towards{0.0F, 1.0F, 0.0F};
  glm::vec3 colour{0.0F};
};
[[nodiscard]] Moonlight moon_on_scene(const Sun &sun, glm::vec3 eye);

// How much of the stars shows for a sun at `elevation` radians: 0 above
// Stars::gone_above, 1 below Stars::full_below, and smoothly between.
[[nodiscard]] float stars_shown(const Stars &stars, float elevation);

// A light at a place in the scene, shining alike in every direction: a lamp,
// a glowing orb (docs/notes/lights.md). Its light falls off with the square
// of the distance, as real light does, and is brought smoothly to nothing at
// its reach, so that lights far from a surface cost nothing there and do not
// end in a hard edge. It casts no shadows.
struct PointLight {
  // Where it is, in metres.
  glm::vec3 place{0.0F};
  // Its light on a white surface facing it squarely from a metre away, in
  // the same units as Sun::colour.
  glm::vec3 colour{1.0F};
  // The distance, in metres, at which it has faded to nothing. Past it the
  // light is not added at all.
  float reach = 10.0F;
  // How big the light is, in metres: nearer than this, the light is as at
  // this distance, rather than growing without end as the square law would
  // have it. A small value makes a hard bright point; a larger, a softer
  // lamp.
  float size = 0.1F;
};

// The most point lights a frame can have. Beyond it, the rest are left out.
inline constexpr std::size_t most_point_lights = 16;

// Where a frame is seen from.
// The most maps the sun's shadows may be divided among (Shadows::maps).
inline constexpr std::uint32_t most_cascades = 4;

// The part of a view that the sun's shadows are worked out for
// (docs/notes/shadows.md). A shadow map has only so many pixels, so they are
// spent on what the camera sees, out to a chosen distance.
struct Shadows {
  // Both are distances from the eye, measured straight ahead, with
  // 0 < nearest < farthest. `nearest` is the camera's near plane, since
  // nothing nearer is drawn. `farthest` is how far away shadows stop: the
  // nearer, the sharper the ones that are left.
  float nearest = 0.1F;
  float farthest = 150.0F;
  // How far out of that part, towards the sun, a thing may stand and still
  // have its shadow drawn. Not below nothing.
  float casters = 100.0F;
  // One map stretched from `nearest` to `farthest` is either sharp or far
  // reaching. So the stretch may be divided among several maps of the same
  // size ("cascades"): a small sharp one by the eye, and each one after it
  // covering more ground with the same pixels. From 1 to most_cascades.
  std::uint32_t maps = 4;
  // Where the first, sharpest map stops, when there is more than one:
  // between `nearest` and `farthest`. The others stop at distances that
  // grow by the same multiple each time, the last at `farthest`
  // (gfx::cascade_ends).
  float first_ends = 8.0F;
  // How much of each map's stretch the one after it covers as well, so that
  // one can be blended into the next and no line shows where they meet: the
  // last fifth, as Bevy has it. From 0 up to, and not, 1.
  float overlap = 0.2F;
  // Where the GPU follows rays (Device::traces_rays), find the shadows by
  // following a ray from each place towards the sun, and leave the maps
  // undrawn (docs/notes/shadows.md, "Following a ray to the sun"). Then
  // nothing above is read, nor checked to make sense, since all of it is
  // about the maps: such shadows are as sharp far away as near, and reach as
  // far as the scene does. Where the GPU does not follow rays this changes
  // nothing, and the maps are used.
  bool by_rays = true;
};

// The most trains of waves a sea is drawn with: as many places as the
// frame's values have for them (FrameConstants::sea_waves).
inline constexpr std::size_t most_sea_waves = 16;

// One train of the sea's waves as it stands at one moment: the same wave
// over and over, travelling one way across the whole sea
// (docs/notes/waves.md). The game keeps the trains (airship.sim's Wave);
// this is one of them as a frame is told of it.
struct SeaWave {
  // The way it travels, east (+X) and south (+Z). Only the direction is
  // used.
  glm::vec2 towards{1.0F, 0.0F};
  // From one crest to the next, in metres.
  float length = 40.0F;
  // How far a crest rises above the middle of the wave, in metres.
  float rise = 0.5F;
  // Where in its cycle it is, in radians, at the place the view names
  // (View::sea_waves_around) at the moment the frame shows: at 0 a crest is
  // there. Worked out by whoever keeps the trains, in 64-bit numbers
  // (sim::place_in_cycle): a place far out times a few radians a metre, less
  // a late hour times a few radians a second, is more than the shader's
  // 32-bit numbers can hold. The shader adds only the little the angle
  // changes between that place and each pixel.
  float angle = 0.0F;
};

// Whether a train is a wave at all: it has a way to go, a length that can be
// divided by and a rise, and every number of it is a number. One that is not
// is never sent to a shader, which would work through it at every pixel of
// the sea for nothing; and a frame is sent some waves exactly when this is
// true of any train of its view, however many trains there are.
[[nodiscard]] bool is_a_wave(const SeaWave &wave);

// The most splashes a sea is drawn with at once: as many places as the
// frame's values have for them (FrameConstants::sea_splashes).
inline constexpr std::size_t most_sea_splashes = 8;

// How long a splash is drawn for, in seconds, from froth to nothing. The
// sea's shader has the same number (SPLASH_LASTS in shaders/sea.slang).
inline constexpr float sea_splash_lasts = 6.0F;

// Where something has just fallen into the sea, as a frame is told of it.
// The sea's shader draws froth there, a ring of foam going outwards from
// it, and ripples following the ring (docs/notes/sea.md, "Splashes").
// Whoever drops things keeps the splashes; the shader is only told how old
// each is.
struct SeaSplash {
  // The place on the sea, east (+X) and south (+Z), in metres.
  glm::vec2 at{0.0F};
  // How long ago it was, in seconds.
  float age = 0.0F;
  // How big it is: about how many metres across the froth is to begin with.
  float size = 1.0F;
};

// Whether a splash is one to draw: its numbers are numbers, it has a size,
// and it is not yet sea_splash_lasts old nor still to come.
[[nodiscard]] bool is_a_splash(const SeaSplash &splash);

struct View {
  // Takes a position in the world to clip space: a camera's projection matrix
  // multiplied by its view matrix (see airship.scene).
  glm::mat4 view_projection{1.0F};
  // Where the camera is, in the world. The matrix alone would do to put
  // things on screen, but how a shiny surface looks depends on where it is
  // seen from, and the shader needs the place itself for that.
  glm::vec3 eye{0.0F};
  // The seconds since whatever is being shown began, for shaders that move.
  float time = 0.0F;
  // What every material's picture of bumps is applied by, on top of the
  // material's own strength (ModelSource::Mesh::normal_scale): 1 leaves each
  // as it was made, 0 draws every surface flat, and more than 1 exaggerates.
  // Not something a scene has: it is for looking at what the pictures do,
  // from the debug panel. Not below nothing.
  float bump_strength = 1.0F;
  // The part of the view that shadows are worked out for, or nothing for a
  // view without them. Only a camera's view can have them: one whose matrix
  // has perspective and belongs to `eye`.
  std::optional<Shadows> shadows = std::nullopt;
  // Colour what is lit by which of the sun's maps it was read from: red,
  // green, blue and yellow from the nearest, mixed where one hands over to
  // the next (docs/notes/shadows.md, "Seeing the maps"). For the debug panel.
  bool colour_stretches = false;
  // The lights at places in the scene, beside the sun. At most
  // most_point_lights are drawn; the rest are left out.
  std::span<const PointLight> lights{};
  // The sea's waves as they stand at this frame's moment, for a scene whose
  // sea has waves. At most most_sea_waves are drawn; the rest are left out,
  // and so is a train that is no wave (no length, no rise, no direction, or
  // a number that is not one). A scene with no sea draws none of them.
  std::span<const SeaWave> sea_waves{};
  // The place on the sea, east and south in metres, that each of those
  // trains' `angle` was worked out for. Near the camera, so that the shader
  // has only small distances to multiply.
  glm::vec2 sea_waves_around{0.0F};
  // The splashes on the sea at this frame's moment. At most
  // most_sea_splashes are drawn, and none that is no splash (is_a_splash).
  std::span<const SeaSplash> sea_splashes{};
};

// The way back from the screen for a camera's matrix and the place the camera
// stands at: takes a place on the screen, across and down from -1 to 1 with
// a depth, to a place in the world measured from the camera, not from the
// world's middle. A full-screen pass uses it in two ways. A depth of 0 is
// infinitely far off (docs/notes/maths.md, "Depth is reversed"), so what it
// gives for one is the way the pixel looks, to be made one long. Any other
// depth gives where that place is from the camera, and the camera's place is
// added only if the place in the world is wanted.
//
// It leaves the camera's place out because a 32-bit number holds about seven
// digits. A camera 5 km up has spent four of them on the 5 km, and a place
// 20 cm in front of it differs from it only in digits that are no longer
// there: the plain inverse of the matrix gave lines of sight several pixels
// wrong from that height, differently in every frame (docs/notes/maths.md,
// "Far from the middle of the world"). So the camera's place is taken out of
// the matrix before it is turned round, in 64-bit numbers, and nothing large
// is left in what the shaders are handed.
[[nodiscard]] glm::mat4 from_screen_about(const glm::mat4 &view_projection, glm::vec3 eye);

// How many metres of ground the picture of the clouds' shade is across
// (CloudShade, in the clouds' part of this module), and how many pixels. It
// covers that much ground around the camera, but it does not move with the
// camera. It is laid over the world like a tile, repeating, and the tiles
// go with the clouds as the wind carries them: a pixel is a fixed piece of
// the sky's pattern of clouds, and of the ground below it at that moment
// (shade_place in shaders/frame-inputs.slang).
inline constexpr float cloud_shade_across = 40'000.0F;
inline constexpr std::uint32_t cloud_shade_size = 512;
// A second picture of the same size is laid over less ground around the
// camera, so that its pixels are a quarter as wide: 20 m and not 78. Near
// the camera that one is read, and a shadow there has the shape of its
// cloud; further off the wide one takes over. No finer than this is worth
// drawing: the sun's own width blurs the shadow of a cloud 2 km up over
// about 20 m. The wide picture's width is a whole number of this one's, so
// the one drift serves both.
inline constexpr float cloud_shade_fine_across = 10'000.0F;

// How much of what lies `distance` metres away gets through the air between,
// seen from `from_height` metres above the ground at something `to_height`
// above it: from 1, all of it, to 0, for red, green and blue. The air takes
// more of the blue.
//
// The air's three parts each thin with height in a simple way (molecules and
// haze by the same share for every kilometre climbed, ozone as a layer with
// straight sides), and the height of a straight line above a round planet is
// a simple thing too: a square of how far along it one is. So the sum of
// what is taken along the line has an exact answer, with no stepping through
// the air: what each part takes in a kilometre at its thickest, times how
// many kilometres of it at its thickest the line passes through. The shaders
// work the same thing out for every pixel (through_air in
// shaders/frame-inputs.slang, which explains the sums), from the numbers
// FrameConstants carries.
//
// The heights are the world's: the world is flat, with y = 0 at the ground
// under the camera, and both heights are measured from there. The air is a
// round planet's, as the sky's tables have it, whose ground curves away
// beneath that flat world. So a level line of sight climbs out of the air in
// the end, and the far sea is seen through no more air than the sky at the
// horizon is. Heights below the ground count as the ground, and a distance
// below nothing as nothing.
[[nodiscard]] glm::vec3 air_lets_through(const Atmosphere &air, float from_height, float to_height,
                                         float distance);

// The values that every draw in a frame shares. They are written once per
// frame into a small buffer that the shaders read (a "uniform buffer"), where
// push constants are sent again with every draw. The shader declares the same
// struct (FrameConstants in shaders/mesh.slang), and the two must be changed
// together.
struct FrameConstants {
  // Takes a position in the world to clip space: a camera's projection matrix
  // multiplied by its view matrix.
  glm::mat4 view_projection{1.0F};
  // The Sun, as the shader wants it. Each is three numbers and one of padding:
  // in a uniform buffer a group of three is given the room of four, and
  // writing the fourth out here keeps this struct and the shader's the same
  // size without relying on that rule.
  //
  // One unit long, pointing towards the sun.
  glm::vec4 towards_sun{0.0F, 1.0F, 0.0F, 0.0F};
  glm::vec4 sun_colour{1.0F};
  // Where the camera is, in the world: three numbers and one of padding.
  glm::vec4 eye{0.0F};
  // The view's time in the first number. The renderer fills in the next two:
  // how many frames it has drawn, and 1 if smooth edges are on (the shadow
  // filter and the walk through a cloud change from frame to frame then). In the last, 1 if the
  // view asks for its stretches to be coloured (View::colour_stretches).
  glm::vec4 time{0.0F};
  // The light from the surroundings on a matt surface: nine colours, each
  // three numbers and one of padding (SkyNumbers::matt).
  std::array<glm::vec4, 9> matt_light{};
  // In the first number, which of the surroundings' blurred copies is the
  // roughest: one less than how many there are. Three of padding.
  glm::vec4 roughest_level{0.0F};
  // The view's bump_strength in the first number, and three of padding.
  glm::vec4 bump_strength{1.0F, 0.0F, 0.0F, 0.0F};
  // The sun's maps, as `shadowed` (in :shadow) fills them in. For each, what
  // takes a place in the world to its place on that map
  // (SunView::world_to_map). Only as many as the frame has are read.
  std::array<glm::mat4, most_cascades> world_to_map{glm::mat4{0.0F}, glm::mat4{0.0F},
                                                    glm::mat4{0.0F}, glm::mat4{0.0F}};
  // About the maps together. In order: how many there are, or 0 for a frame
  // without shadows; how many pixels each has along a side; and the two
  // distances from the eye between which shadows fade away.
  glm::vec4 shadow{0.0F};
  // How far ahead of the eye a place is, which is how those distances are
  // measured: the way the camera looks, one unit long, and a fourth number
  // such that the four times a place (with a 1 after it), added up, come to
  // its distance ahead. Filled in by `shadowed` too.
  glm::vec4 ahead{0.0F};
  // For each map in turn: how wide one of its pixels is in the world, how far
  // ahead of the eye it starts to be mixed into the map before it, and how
  // far ahead it ends (Cascade::to). The mixing starts where the map does
  // (Cascade::from), or where the map two before it ends if that is later.
  glm::vec4 map_pixel{0.0F};
  glm::vec4 map_from{0.0F};
  glm::vec4 map_to{0.0F};
  // Takes a position in the world to where it was on screen in the last
  // frame drawn: the camera's matrix as it was then. For following things
  // that move by themselves (shaders/moved.slang); nothing else reads it. `from`
  // makes it the view's own matrix, which says the camera has not moved.
  glm::mat4 view_before{1.0F};
  // The point lights: how many there are in x, and each one's place and
  // reach (xyz, w), and its colour and size (rgb, w).
  glm::vec4 light_count{0.0F};
  // A second light from far away, unshadowed: the moon, or the sun while the
  // moon is the brighter and has the shadows (Renderer). Which way it comes
  // from, and its light.
  glm::vec4 towards_second{0.0F, 1.0F, 0.0F, 0.0F};
  glm::vec4 second_colour{0.0F};
  std::array<glm::vec4, most_point_lights> light_places{};
  std::array<glm::vec4, most_point_lights> light_colours{};
  // In x, how far the table of the air in front of the scene reaches, in
  // metres (AirInFrontView::reach). Never nothing: distances are divided by
  // it, whether or not the scene has air. In y, what each thing's distance
  // is multiplied by before the table is read (SkyStyle::air_distance).
  glm::vec4 air_in_front{1.0F, 1.0F, 0.0F, 0.0F};
  // The way back from the screen, measured from the camera
  // (from_screen_about). For passes that draw the whole screen and need to
  // know where each pixel looks, or how far off what it shows is.
  glm::mat4 from_screen{1.0F};
  // The clouds' shade (CloudShade): the place on the ground, east and south,
  // that the middle of its picture is over; one over how many metres the
  // picture is across; and the share of the sun taken to get through beyond
  // its edges. As it stands, the picture's own size over the middle of the
  // world, and all of the sun.
  glm::vec4 cloud_shade{0.0F, 0.0F, 1.0F / cloud_shade_across, 1.0F};
  // How high the lowest of the clouds' bases and the highest of their tops
  // are, in metres; how many metres of ground a pixel of the wide picture
  // of the clouds' shade is across, which no shader reads now that there
  // are two pictures (each is told its own as it is drawn,
  // CloudConstants::walk); and a number of padding. Where there are no
  // clouds, higher than anything.
  glm::vec4 cloud_heights{1e8F, 2e8F, cloud_shade_across / static_cast<float>(cloud_shade_size),
                          0.0F};
  // How the air dims what is seen through it (air_lets_through, above; the
  // shaders' through_air). The air's molecules: the share of red, green and
  // blue they take out of a ray in a kilometre at the ground, and the height
  // in km over which that falls to 1/e of itself. As it stands, air that
  // takes nothing: a scene with no sky.
  glm::vec4 air_takes{0.0F, 0.0F, 0.0F, 1.0F};
  // The haze: what it takes in a kilometre at the ground, alike for every
  // colour, and its height, as the molecules'. Then how many km the ozone
  // layer reaches above and below its middle, and how far the ground is from
  // the planet's centre, km.
  glm::vec4 haze_takes{0.0F, 1.0F, 1.0F, 6360.0F};
  // The ozone: what it takes in a kilometre at the middle of its layer, and
  // how high that middle is, km.
  glm::vec4 ozone_takes{0.0F};
  // The sea's waves (View::sea_waves). In x and y, the place on the sea,
  // east and south, that the trains' angles are worked out for; in z, how
  // many trains there are; and in w, how many splashes (sea_splashes).
  glm::vec4 sea_waves_around{0.0F};
  // Two groups of four for each train. The first: the way it travels, one
  // unit long, east and south; how many radians of its cycle it goes through
  // in a metre; and how far its crests rise, in metres. The second: where in
  // its cycle it is at that place now, in radians, and three of padding.
  std::array<glm::vec4, most_sea_waves * 2> sea_waves{};
  // In the first number, 1 if the sun's shadows are found by following rays
  // in this frame (Shadows::by_rays), and 0 if not. The renderer fills it
  // in, since it knows what the GPU can do. Three of padding.
  glm::vec4 shadow_rays{0.0F};
  // How far the wind has carried the layer of clouds since the scene began,
  // east and south in metres, less whole widths of the shade's picture; and
  // then one over how many metres the fine picture of the shade is across
  // (cloud_shade_fine_across), or 0 where there is no fine picture and the
  // wide one is read everywhere; and a number of padding. The pictures go
  // with the clouds by the drift (shade_place). The renderer fills in the
  // third number, since it is what has a fine picture.
  glm::vec4 cloud_drift{0.0F};
  // The ground under the sea (SeaBed). In the first number, how many
  // patches of it there are; three of padding. The renderer fills these in
  // from the scene (show_sea_bed), since a view does not know its ground.
  glm::vec4 sea_bed{0.0F};
  // Three groups of four for each patch: SeaBedPatch's, in its order.
  std::array<glm::vec4, most_sea_bed_patches * 3> sea_bed_patches{};
  // The splashes on the sea (View::sea_splashes), one group of four each:
  // the place, east and south; how old it is, in seconds; and its size.
  std::array<glm::vec4, most_sea_splashes> sea_splashes{};

  // Tells the shaders of these patches of ground under the sea, in place of
  // any they were told of before. Throws Error for more than
  // most_sea_bed_patches.
  void show_sea_bed(std::span<const SeaBedPatch> patches);

  // The constants for a view and a sun, and for the light from the
  // surroundings as a SkyLight made from them gives it. The surroundings are
  // not worked out here from `sun`: that needs the GPU. Throws Error if the
  // sun has no direction, or the view's bump_strength is below nothing or
  // not a number.
  [[nodiscard]] static FrameConstants from(const View &view, const Sun &sun,
                                           const SkyNumbers &sky = {});
};

// Describes what FrameUniforms gives the shaders: one uniform buffer, read by
// both shaders, and two pictures read by the fragment shader, of the
// surroundings and of what the sun sees. A pipeline is built against this
// description.

// The sun's map as a shader reads it (SunMap::source): the image of depths,
// and a sampler that compares a depth with what it reads there.
struct ShadowSource {
  vk::ImageView depths;
  vk::Sampler sampler;
};

// How many frames the clouds' shade takes to be drawn afresh: each frame one
// of this many level strips of it is (ShadeWatch).
inline constexpr std::uint32_t cloud_shade_parts = 8;
// How far the camera may go over the clouds, as a share of a picture's
// width, before a strip drawn where it was is no longer to be trusted
// (ShadeWatch). The picture is laid over the ground as a tile, so ground
// that comes into reach at one edge is kept in the pixels of the ground
// that went out of reach at the other, and until their strip is drawn again
// those pixels hold the other ground's shade. The shaders let a picture
// count for less and less over the outer fifth of its reach
// (sun_through_clouds), which is a tenth of its width each side. A tenth of
// that band is this: pixels left behind by so little count for under three
// parts in a hundred.
inline constexpr float cloud_shade_moved_most = 0.01F;
// The lowest the sun is taken to stand for the clouds' shade, as the height
// of a line towards it one unit long (LOWEST_SUN in
// shaders/frame-inputs.slang, which says why).
inline constexpr float lowest_sun_for_shade = 0.1F;

// The clouds' shade as a shader reads it (CloudShade::source, or
// PlainShade::source): the picture, and a sampler that blends between its
// pixels and repeats past its edges.
//
// `fine` is the picture of less ground around the camera
// (cloud_shade_fine_across). Left out, the one picture stands for both,
// which is right for as long as the frame's values say there is no fine one
// (FrameConstants::cloud_drift).
struct ShadeSource {
  vk::ImageView picture;
  vk::Sampler sampler;
  vk::ImageView fine{};
};

// Where a sun's clouds put their shade, for a camera at `eye`, `seconds`
// after the scene began: the three groups of four numbers FrameConstants
// holds (`cloud_shade`, `cloud_heights` and `cloud_drift`).
// FrameConstants::from fills them in with this. Only the drift goes by the
// time.
struct ShadePlace {
  glm::vec4 shade;
  glm::vec4 heights;
  glm::vec4 drift;
};
[[nodiscard]] ShadePlace shade_place(const Sun &sun, glm::vec3 eye, float seconds = 0.0F);

// Says how much of the clouds' shade to draw afresh each frame. The picture
// goes with the clouds as the wind carries them, so what was drawn some
// frames ago is still right, and drawing it is dear under a low sun, when
// each pixel looks through the clouds in hundreds of places. So it is drawn
// a strip at a time, cloud_shade_parts frames to go all the way round. That
// only works while the picture as it stands is nearly right. It is drawn
// whole instead the first time, when clouds come or go or are made
// different, when the camera has jumped or the clock has been put far
// forward, and while the sun moves so fast that one strip's shadows would
// lie visibly aside from the next's (the debug panel's clock at speed, near
// sunrise).
class ShadeWatch {
public:
  // For the wide picture.
  ShadeWatch() = default;
  // For a picture `across` metres of ground wide: the fine one has a watch
  // of its own, since a pixel of it is less ground and so is its width.
  explicit ShadeWatch(float across) : m_across{across} {}

  // What to draw for this frame's sun and camera: a strip's number, from 0,
  // or nothing for the whole picture. `sun` is the light as the scene's
  // values hold it (what FrameConstants::from is given), since that is what
  // casts the shade, and `seconds` the time those values are given. To be
  // asked once for each frame that is drawn.
  [[nodiscard]] std::optional<std::uint32_t> next(const Sun &sun, glm::vec3 eye,
                                                  float seconds = 0.0F);

private:
  float m_across = cloud_shade_across;
  bool m_begun = false;
  // The clouds the picture was last drawn for.
  std::optional<CloudLayer> m_layer;
  std::optional<Cloud> m_cloud;
  glm::vec2 m_lean{0.0F};
  glm::vec2 m_middle{0.0F};
  // The time of the frame before, by which the clouds' drift since is found.
  double m_seconds = 0.0;
  // How far the camera has gone over the clouds since the picture was last
  // drawn whole, east and south in metres, and where along that it was when
  // each strip was last drawn.
  glm::dvec2 m_over{0.0};
  std::array<glm::dvec2, cloud_shade_parts> m_drawn_over{};
  std::uint32_t m_part = 0;
};

// The air in front of the scene as a shader reads it (AirInFront::source, or
// PlainAir::source where there is no air): the 3D table, and a sampler that
// blends between its places and holds to its edges.
struct AirSource {
  vk::ImageView table;
  vk::Sampler sampler;
};

[[nodiscard]] vk::raii::DescriptorSetLayout create_frame_layout(const Device &device);

// The buffer that holds a frame's FrameConstants, and the descriptor set that
// points the shaders at it. docs/notes/vulkan.md ("Values for the whole
// frame") explains the parts.
//
// The device must outlive this, and the GPU must have finished any work that
// uses it before it is destroyed.
class FrameUniforms {
public:
  // `layout` comes from create_frame_layout. `sky` is the light from the
  // surroundings that the shaders are pointed at, and must outlive this or be
  // replaced with `show` before it goes. `shadows` is the sun's map, which
  // must outlive this. `air` is the air in front of the scene, which must
  // outlive this or be replaced with `show_air` before it goes. `shade` is
  // the clouds' shade, which must outlive this.
  //
  // `bed` is the ground under the sea, which must outlive this or be
  // replaced with `show_bed` before it goes. Left out, this makes an empty
  // one of its own: no ground anywhere.
  FrameUniforms(const Device &device, vk::DescriptorSetLayout layout, const SkyLight &sky,
                ShadowSource shadows, AirSource air, ShadeSource shade,
                const SeaBed *bed = nullptr);

  // Replaces the values. The copy happens at once, so the GPU must have
  // finished every frame that read the old ones.
  void write(const FrameConstants &constants);

  // Points the shaders at another sky's picture. Like `write`, this happens
  // at once, so the GPU must have finished every frame that used this. It
  // asks one thing more than `write` does: commands already recorded with
  // this bound, and not yet sent to the GPU, are spoiled by it and must be
  // recorded again. A `write` changes what is in the buffer the set points
  // at; this changes the set itself, and a command buffer that bound a set
  // is only good while the set stays as it was. So call it before recording
  // the frame, as the renderer does. The sky's numbers are not written here:
  // they are part of the FrameConstants.
  void show(const SkyLight &sky);
  // The same for any picture of the surroundings: a cube map with its
  // blurred copies as its levels, shown whole by `surroundings`, which must
  // be in the layout for being read by a shader whenever a draw reads it.
  void show(vk::ImageView surroundings, vk::Sampler sampler);
  // Points the shaders at another table of the air in front of the scene,
  // which must be in the layout for being read by a shader whenever a draw
  // reads it. When it may be called is as for `show`.
  void show_air(AirSource air);

  // Points the shaders at another picture of the ground under the sea. The
  // same rule as `show`.
  void show_bed(const SeaBed &bed);
  // Points the shaders at the scene in the form a ray is followed through
  // (SolidScene::handle), which must have been built before a draw asks rays
  // of it. Until this is called the set points at none, and no shader that
  // asks rays may be drawn with it. Like `show`, it changes the set itself,
  // so it must come before the set is bound in any commands not yet sent to
  // the GPU. The renderer calls it at the start of a frame's commands, once
  // the solids are built and before anything binds the set.
  // Throws Error if it is given none, and on a GPU that does not follow rays,
  // whose set has no place for one.
  void show_solids(vk::AccelerationStructureKHR solids);

  // The buffer the values are in, which the GPU may copy into
  // (GatheredLight::copy_into): the matt light is `matt_light_offset` bytes
  // in. What the GPU writes there lasts until the next `write`.
  [[nodiscard]] vk::Buffer buffer() const { return m_buffer.handle(); }
  [[nodiscard]] static std::size_t matt_light_offset();

  // Makes these the frame values that the draw commands recorded after it
  // see. `pipeline_layout` is that of the pipeline they are drawn with.
  void bind(const vk::raii::CommandBuffer &commands, vk::PipelineLayout pipeline_layout) const;

private:
  const Device *m_device;
  Buffer m_buffer;
  // The empty ground under the sea, if none was given.
  std::optional<SeaBed> m_no_bed;
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

} // namespace airship::gfx
