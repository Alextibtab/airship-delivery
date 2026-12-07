// Gives stb_image a limit on the memory it may ask for. image.cpp includes this
// just before stb_image.h, and nothing else includes either.
//
// Why a header in a project that is otherwise all modules: stb_image calls
// whatever the STBI_MALLOC, STBI_REALLOC and STBI_FREE macros name, so those
// names have to be declared before stb_image.h is read. That happens in the
// "global module fragment" at the top of image.cpp, and that part of a module
// file may only hold #include and #define lines, not declarations of its own.
//
// Why a limit at all: a PNG holds its pixels compressed, and nothing in the
// file says how much they unpack to. stb_image starts with a buffer sized for
// the width and height in the header and doubles it for as long as more data
// comes out. A file of a megabyte can claim to be one pixel and unpack to a
// gigabyte. With the limit, the doubling is refused once it passes what a
// picture of that size could need, and stb_image reports that it ran out of
// memory.
#ifndef AIRSHIP_ASSETS_STB_IMAGE_ALLOCATOR_H
#define AIRSHIP_ASSETS_STB_IMAGE_ALLOCATOR_H

#include <stddef.h>
#include <stdlib.h>

// The largest single block stb_image may have on this thread, in bytes.
// decode_image sets it for the picture in hand and puts it back to zero after.
// `thread_local` gives every thread its own copy, so two threads can decode
// different pictures at once. `static` keeps these names private to image.cpp.
static thread_local size_t airship_stb_allocation_limit = 0;

static void *airship_stb_malloc(size_t size) {
  return size <= airship_stb_allocation_limit ? malloc(size) : nullptr;
}

static void *airship_stb_realloc(void *block, size_t size) {
  return size <= airship_stb_allocation_limit ? realloc(block, size) : nullptr;
}

#define STBI_MALLOC(size) airship_stb_malloc(size)
#define STBI_REALLOC(block, size) airship_stb_realloc(block, size)
#define STBI_FREE(block) free(block)

#endif
