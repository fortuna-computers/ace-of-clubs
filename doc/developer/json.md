# JSON (cJSON)

The JSON parser and printer cJSON (`<cJSON.h>`), version 1.7.19, is in the SDK as
`sdk/cjson/` (upstream's `cJSON.c` and `cJSON.h`, unchanged; `cJSON_Utils` is left out).
Upstream's documentation: <https://github.com/DaveGamble/cJSON#readme>. This page says
only what is particular to the system.

## Using it

Add `ACE_CJSON` (the one source file) to the program's sources: `SOURCES` in CMake,
a prerequisite in make, as for [zlib](zlib.md). The header is on the SDK's include path
and the file builds without warnings under the SDK's flags, so no `-w` is needed.

    # CMake
    ace_program(myjson SOURCES myjson.c ${ACE_CJSON})

## The calls a program needs

    cJSON *root = cJSON_ParseWithLength(buf, len);    // NULL on a syntax error
    cJSON *pages = cJSON_GetObjectItemCaseSensitive(root, "pages");
    cJSON_ArrayForEach(page, pages) { ... }           // also cJSON_GetArrayItem, cJSON_GetArraySize
    cJSON_IsString(x) ? x->valuestring : NULL         // also cJSON_IsNumber (x->valuedouble), cJSON_IsTrue
    cJSON_Delete(root);                               // frees the whole tree

- Prefer `cJSON_ParseWithLength` to `cJSON_Parse` for a buffer that is not NUL-terminated.
- On `NULL`, `cJSON_GetErrorPtr()` points into the input at the error. It is a global
  (not per thread): read it right away.
- Strings are decoded to UTF-8, including `\u` escapes and surrogate pairs.
- Always check the type (`cJSON_IsString`, ...) before reading `valuestring`: a missing
  key gives `NULL`, a key of another type gives an item whose `valuestring` is `NULL`.

## Memory

cJSON allocates with the program's `malloc` (PSRAM, freed with the process). A string
value is decoded into one block of its own length, so a 1 MB string costs about 1 MB on
top of the input buffer: a big document is in memory twice until you free the input.
Each node is a small struct (about 64 bytes) plus its key and string.
