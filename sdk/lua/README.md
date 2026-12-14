# Lua headers for C modules

`lua.h`, `luaconf.h`, `lauxlib.h` and `lualib.h` are copies of Lua 5.5.1's,
the same files as `programs/sh/lua/` (upstream, unchanged; `make test` in `kernel/`
fails if they differ). A module built with `ace_lua_module()` or
`$(ACE_LINK_LUA_MODULE)` gets this folder on its include path.
