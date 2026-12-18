// stb_image (sdk/stb/stb_image.h, upstream unchanged) built for our programs
// (task 17.6a): PNG, JPEG, GIF and BMP, decoded from memory only. See README.ace.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS   // a _Thread_local variable makes a TLS segment, which the loader does not support
#define STBI_ASSERT(x) ((void)0)
#include "stb_image.h"
