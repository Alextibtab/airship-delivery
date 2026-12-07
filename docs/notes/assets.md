# Asset notes

An asset is any file the game loads while running that is not code: pictures now, models and sounds later. `airship.assets` reads them into plain data in memory. It never touches the GPU; `airship.gfx` is handed the result.

## Where assets live

| Place | Path |
| --- | --- |
| In the repository | `assets/` |
| Next to a game you built | `build/<preset>/app/assets/` |
| In a package | `assets/`, beside the executable |

The game always looks in the folder called `assets` next to its own executable, so a build and a package behave the same. The build copies the files there (`cmake/CopyAssets.cmake`), and copies one again whenever it changes.

Assets are listed one by one in `assets/CMakeLists.txt`, like source files. A file that is not listed is not copied and not shipped. To add one:

1. Put it under `assets/`.
2. Add it to the list in `assets/CMakeLists.txt`.
3. Add a row to `assets/CREDITS.md`: where it came from, who made it, and its licence. The repository is public, so only files that may be redistributed can go in.

## Images

`assets::load_image` reads a PNG file into an `assets::Image`: a size and a block of bytes, four per pixel (red, green, blue, alpha), row after row from the top. Whatever the file holds (grey, no alpha, 16 bits per channel) comes out in that one layout, so nothing later has to care.

Decoding is done by [stb_image](https://github.com/nothings/stb) (public domain). It is a "single-header library": one `.h` file holds the declarations and the code, and the code is only compiled in the one file that defines `STB_IMAGE_IMPLEMENTATION` before including it. For us that is `src/assets/image.cpp`, and nothing else includes the header. It is built for PNG only; the other formats it knows are switched off.

Two things are checked before any pixels are decoded: that the bytes are a PNG at all, and that the size in the header is no more than 8192 pixels each way. A damaged file should produce an error message that names it, not a crash or a request for gigabytes of memory.

A third limit applies while decoding. A PNG's pixels are stored compressed, and nothing in the file says how much they unpack to, so a file of a megabyte can claim to be one pixel and unpack to a gigabyte. The decoder is therefore given a memory limit worked out from the size in the header and the length of the file (`allocation_limit` in `image.cpp`), and a file that goes past it is refused. stb_image takes its memory through three macros; `src/assets/stb_image_allocator.h` points them at functions that enforce the limit, and explains why that one file has to be a header and not a module.

None of this makes the loader fit for pictures from strangers. The limit is on each block of memory, not on the total, and decoding the largest picture accepted can take about 1.75 GiB for a moment. The checks are there so that a damaged file among the game's own assets gives an error message that names it.

### The numbers in a PNG are not brightness

A PNG stores colours in **sRGB**: the numbers are spaced the way eyes see, with more of them given to dark shades. 128 is not half as bright as 255; it is about a fifth. Lighting maths needs real brightness ("linear" values).

`load_image` does not convert. It returns the bytes as they are in the file, and the GPU does the conversion when a texture is created with an sRGB format, exactly and for free each time the texture is read. That is the next step (`docs/notes/vulkan.md` will cover it).

## The test texture

`assets/textures/uv-checker.png` is a grey checkerboard whose corner cells are red (top left), green (top right), blue (bottom left) and yellow (bottom right). If a texture ever appears mirrored or upside down, the corners show it at once. It is made by `tools/make-test-texture.py`; change the script and run it again instead of editing the picture.
