# Lua modules

The modules available to Lua programs. Lua itself is described in
[lua](../../user/apps/posix/lua.md): how to run it, and where `require` looks
for modules. All modules are in `/sys/lualib/`.

- [A tour of Lua](tutorial.md): from a first script to a window and a game.
- [`posix`](lua-posix.md): file descriptors, directories, processes, pipes,
  the terminal, the clock and message queues.
- [`ace`](lua-ace.md): the system's own calls: processes, volumes, the
  settings, Wi-Fi and NTP.
- [`socket`](lua-socket.md): LuaSocket, for networking.
- [`ssl`](lua-ssl.md): TLS and HTTPS.
- [`ui`](lua-ui.md): windows and widgets (the widget library).
- [Teal cheatsheet](teal.md): Lua with types, and the `tl` compiler.
- [Lua 5.5 Reference Manual](manual/README.md): the language and the C API, upstream's text.
- [`game`](../../game/game-lua.md): games, in LÖVE's shapes (the game library).

Your own C modules are built with `$(ACE_LINK_LUA_MODULE)` (make) or
`ace_lua_module()` (CMake): see [Getting started with the SDK](../getting-started-sdk.md).
Copy the `.so` file to `/sd/lib/lua/` and `require` it.
