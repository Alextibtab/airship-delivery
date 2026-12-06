// airship.assets: reads the game's files (images now, models later) into plain
// data in memory. It knows nothing about the GPU: airship.gfx turns that data
// into textures and meshes. This is the only module that includes stb_image.
export module airship.assets;

export import :image;
