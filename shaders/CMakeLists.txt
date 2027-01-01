# The compiled shaders go next to the game's executable, in a folder called
# "shaders", both here in the build tree and in a package. That is where the
# game looks for them.
set(AIRSHIP_SHADER_DIRECTORY "${CMAKE_BINARY_DIR}/app/shaders" CACHE INTERNAL "")

airship_compile_shaders(
  airship_shaders
  OUTPUT_DIRECTORY "${AIRSHIP_SHADER_DIRECTORY}"
  SOURCES
    air-in-front.slang
    blur-cube.slang
    cloud-noise.slang
    cloud-shade.slang
    cloud-upsample.slang
    clouds.slang
    display.slang
    effects.slang
    gather-light.slang
    ground.slang
    history.slang
    mesh.slang
    moved.slang
    multiple-scattering.slang
    sea.slang
    shadow.slang
    sky-cube.slang
    sky-view.slang
    sky.slang
    sum-light.slang
    transmittance.slang
  # The ones that ask how much of the sun reaches a place.
  TRACED_SOURCES ground.slang mesh.slang sea.slang
)
