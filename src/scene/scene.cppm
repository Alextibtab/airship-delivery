// airship.scene: what is in the world and where, independent of how it is
// drawn. It does not import airship.gfx, so it can be tested without a GPU.
export module airship.scene;

export import :camera;
export import :chase_camera;
export import :fly_camera;
