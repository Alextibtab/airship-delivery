# The assets go next to the game's executable, in a folder called "assets", both
# here in the build tree and in a package. That is where the game looks for them.
set(AIRSHIP_ASSET_DIRECTORY "${CMAKE_BINARY_DIR}/app/assets" CACHE INTERNAL "")

airship_copy_assets(
  airship_assets_files
  OUTPUT_DIRECTORY "${AIRSHIP_ASSET_DIRECTORY}"
  FILES
    CREDITS.md
    fonts/B612-Bold.ttf
    fonts/B612-Regular.ttf
    fonts/OFL.txt
    models/airship.glb
    models/airship-mk2.glb
    textures/uv-checker.png
)
