// Newer fontconfig (2.17, as on Homebrew) declares FcFreeTypeQuery in fcfreetype.h only, and
// MicroTeX does not include that header. Forced into graphic_cairo.cpp by CMakeLists.txt.
#include <fontconfig/fontconfig.h>
#include <fontconfig/fcfreetype.h>
