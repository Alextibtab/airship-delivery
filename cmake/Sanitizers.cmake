# Sanitizer flags are applied to the whole build rather than per target: the
# compiled `std` module has to be built with the same flags as its importers.
if(AIRSHIP_SANITIZE)
  if(MSVC)
    add_compile_options(/fsanitize=address)
  else()
    add_compile_options(
      -fsanitize=address,undefined
      -fno-omit-frame-pointer
      -fno-sanitize-recover=undefined
    )
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()
