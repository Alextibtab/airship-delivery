// airship.assets: reads the game's files (images and models) into plain data in
// memory. It knows nothing about the GPU: airship.gfx turns that data into
// textures and meshes. This is the only module that includes stb_image and
// fastgltf.
export module airship.assets;

export import :image;
export import :model;
