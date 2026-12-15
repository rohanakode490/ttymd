# lunasvg opens any local path an SVG points to. A previewed file must not read other files,
# so keep only embedded data: images. Runs in the lunasvg source directory.
file(READ source/svgelement.cpp source)
set(unsafe "return plutovg_surface_load_from_image_file(href.data());")
set(safe "return Bitmap();  // mdpreview: no file access")
string(FIND "${source}" "${safe}" done)
if(done EQUAL -1)
  string(FIND "${source}" "${unsafe}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "lunasvg changed: review its file loading before updating")
  endif()
  string(REPLACE "${unsafe}" "${safe}" source "${source}")
  file(WRITE source/svgelement.cpp "${source}")
endif()
