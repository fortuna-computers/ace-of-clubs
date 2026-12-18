# 5 – The Auxiliary Library

The *auxiliary library* provides several convenient functions to interface C with Lua. While the basic API provides the primitive functions for all interactions between C and Lua, the auxiliary library provides higher-level functions for some common tasks.

All functions and types from the auxiliary library are defined in the header file `lauxlib.h` and have a prefix `luaL_`.

All functions in the auxiliary library are built on top of the basic API, and so they provide nothing that cannot be done with that API. Nevertheless, the use of the auxiliary library ensures more consistency to your code.

Several functions in the auxiliary library use internally some extra stack slots. When a function in the auxiliary library uses less than five slots, it does not check the stack size; it simply assumes that there are enough slots.

Several functions in the auxiliary library are used to check C function arguments. Because the error message is formatted for arguments (e.g., "`bad argument #1`"), you should not use these functions for other stack values.

Functions called `luaL_check*` always raise an error if the check is not satisfied.

## 5.1 – Functions and Types

Here we list all functions and types from the auxiliary library in alphabetical order.

### luaL\_addchar

`[-?, +?, m]`

```
void luaL_addchar (luaL_Buffer *B, char c);
```

Adds the byte `c` to the buffer `B` (see [`luaL_Buffer`](#lual_buffer)).

### luaL\_addgsub

`[-?, +?, m]`

```
const void luaL_addgsub (luaL_Buffer *B, const char *s,
                         const char *p, const char *r);
```

Adds a copy of the string `s` to the buffer `B` (see [`luaL_Buffer`](#lual_buffer)), replacing any occurrence of the string `p` with the string `r`.

### luaL\_addlstring

`[-?, +?, m]`

```
void luaL_addlstring (luaL_Buffer *B, const char *s, size_t l);
```

Adds the string pointed to by `s` with length `l` to the buffer `B` (see [`luaL_Buffer`](#lual_buffer)). The string can contain embedded zeros.

### luaL\_addsize

`[-?, +?, –]`

```
void luaL_addsize (luaL_Buffer *B, size_t n);
```

Adds to the buffer `B` a string of length `n` previously copied to the buffer area (see [`luaL_prepbuffer`](#lual_prepbuffer)).

### luaL\_addstring

`[-?, +?, m]`

```
void luaL_addstring (luaL_Buffer *B, const char *s);
```

Adds the zero-terminated string pointed to by `s` to the buffer `B` (see [`luaL_Buffer`](#lual_buffer)).

### luaL\_addvalue

`[-?, +?, m]`

```
void luaL_addvalue (luaL_Buffer *B);
```

Adds the value on the top of the stack to the buffer `B` (see [`luaL_Buffer`](#lual_buffer)). Pops the value.

This is the only function on string buffers that can (and must) be called with an extra element on the stack, which is the value to be added to the buffer.

### luaL\_argcheck

`[-0, +0, v]`

```
void luaL_argcheck (lua_State *L,
                    int cond,
                    int arg,
                    const char *extramsg);
```

Checks whether `cond` is true. If it is not, raises an error with a standard message (see [`luaL_argerror`](#lual_argerror)).

### luaL\_argerror

`[-0, +0, v]`

```
int luaL_argerror (lua_State *L, int arg, const char *extramsg);
```

Raises an error reporting a problem with argument `arg` of the C function that called it, using a standard message that includes `extramsg` as a comment:

```
     bad argument #arg to 'funcname' (extramsg)
```

This function never returns.

### luaL\_argexpected

`[-0, +0, v]`

```
void luaL_argexpected (lua_State *L,
                       int cond,
                       int arg,
                       const char *tname);
```

Checks whether `cond` is true. If it is not, raises an error about the type of the argument `arg` with a standard message (see [`luaL_typeerror`](#lual_typeerror)).

### luaL\_Buffer

```
typedef struct luaL_Buffer luaL_Buffer;
```

Type for a *string buffer*.

A string buffer allows C code to build Lua strings piecemeal. Its pattern of use is as follows:

- First declare a variable `b` of type [`luaL_Buffer`](#lual_buffer).
- Then initialize it with a call `luaL_buffinit(L,&b)`.
- Then add string pieces to the buffer calling any of the `luaL_add*` functions.
- Finish by calling `luaL_pushresult(&b)`. This call leaves the final string on the top of the stack.

If you know beforehand the maximum size of the resulting string, you can use the buffer like this:

- First declare a variable `b` of type [`luaL_Buffer`](#lual_buffer).
- Then initialize it and preallocate a space of size `sz` with a call `luaL_buffinitsize(L,&b,sz)`.
- Then produce the string into that space.
- Finish by calling `luaL_pushresultsize(&b,sz)`, where `sz` is the total size of the resulting string copied into that space (which may be less than or equal to the preallocated size).

During its normal operation, a string buffer uses a variable number of stack slots. So, while using a buffer, you cannot assume that you know where the top of the stack is. You can use the stack between successive calls to buffer operations as long as that use is balanced; that is, when you call a buffer operation, the stack is at the same level it was immediately after the previous buffer operation. (The only exception to this rule is [`luaL_addvalue`](#lual_addvalue).) After calling [`luaL_pushresult`](#lual_pushresult), the stack is back to its level when the buffer was initialized, plus the final string on its top.

### luaL\_buffaddr

`[-0, +0, –]`

```
char *luaL_buffaddr (luaL_Buffer *B);
```

Returns the address of the current content of buffer `B` (see [`luaL_Buffer`](#lual_buffer)). Note that any addition to the buffer may invalidate this address.

### luaL\_buffinit

`[-0, +?, –]`

```
void luaL_buffinit (lua_State *L, luaL_Buffer *B);
```

Initializes a buffer `B` (see [`luaL_Buffer`](#lual_buffer)). This function does not allocate any space; the buffer must be declared as a variable.

### luaL\_bufflen

`[-0, +0, –]`

```
size_t luaL_bufflen (luaL_Buffer *B);
```

Returns the length of the current content of buffer `B` (see [`luaL_Buffer`](#lual_buffer)).

### luaL\_buffinitsize

`[-?, +?, m]`

```
char *luaL_buffinitsize (lua_State *L, luaL_Buffer *B, size_t sz);
```

Equivalent to the sequence [`luaL_buffinit`](#lual_buffinit), [`luaL_prepbuffsize`](#lual_prepbuffsize).

### luaL\_buffsub

`[-?, +?, –]`

```
void luaL_buffsub (luaL_Buffer *B, int n);
```

Removes `n` bytes from the buffer `B` (see [`luaL_Buffer`](#lual_buffer)). The buffer must have at least that many bytes.

### luaL\_callmeta

`[-0, +(0|1), e]`

```
int luaL_callmeta (lua_State *L, int obj, const char *e);
```

Calls a metamethod.

If the object at index `obj` has a metatable and this metatable has a field `e`, this function calls this field passing the object as its only argument. In this case this function returns true and pushes onto the stack the value returned by the call. If there is no metatable or no metamethod, this function returns false without pushing any value on the stack.

### luaL\_checkany

`[-0, +0, v]`

```
void luaL_checkany (lua_State *L, int arg);
```

Checks whether the function has an argument of any type (including **nil**) at position `arg`.

### luaL\_checkinteger

`[-0, +0, v]`

```
lua_Integer luaL_checkinteger (lua_State *L, int arg);
```

Checks whether the function argument `arg` is an integer (or can be converted to an integer) and returns this integer.

### luaL\_checklstring

`[-0, +0, v]`

```
const char *luaL_checklstring (lua_State *L, int arg, size_t *l);
```

Checks whether the function argument `arg` is a string and returns this string; if `l` is not `NULL` fills its referent with the string's length.

This function uses [`lua_tolstring`](4.6-api-functions.md#lua_tolstring) to get its result, so all conversions and caveats of that function apply here.

### luaL\_checknumber

`[-0, +0, v]`

```
lua_Number luaL_checknumber (lua_State *L, int arg);
```

Checks whether the function argument `arg` is a number and returns this number converted to a `lua_Number`.

### luaL\_checkoption

`[-0, +0, v]`

```
int luaL_checkoption (lua_State *L,
                      int arg,
                      const char *def,
                      const char *const lst[]);
```

Checks whether the function argument `arg` is a string and searches for this string in the array `lst` (which must be NULL-terminated). Returns the index in the array where the string was found. Raises an error if the argument is not a string or if the string cannot be found.

If `def` is not `NULL`, the function uses `def` as a default value when there is no argument `arg` or when this argument is **nil**.

This is a useful function for mapping strings to C enums. (The usual convention in Lua libraries is to use strings instead of numbers to select options.)

### luaL\_checkstack

`[-0, +0, v]`

```
void luaL_checkstack (lua_State *L, int sz, const char *msg);
```

Grows the stack size to `top + sz` elements, raising an error if the stack cannot grow to that size. `msg` is an additional text to go into the error message (or `NULL` for no additional text).

### luaL\_checkstring

`[-0, +0, v]`

```
const char *luaL_checkstring (lua_State *L, int arg);
```

Checks whether the function argument `arg` is a string and returns this string.

This function uses [`lua_tolstring`](4.6-api-functions.md#lua_tolstring) to get its result, so all conversions and caveats of that function apply here.

### luaL\_checktype

`[-0, +0, v]`

```
void luaL_checktype (lua_State *L, int arg, int t);
```

Checks whether the function argument `arg` has type `t`. See [`lua_type`](4.6-api-functions.md#lua_type) for the encoding of types for `t`.

### luaL\_checkudata

`[-0, +0, v]`

```
void *luaL_checkudata (lua_State *L, int arg, const char *tname);
```

Checks whether the function argument `arg` is a userdata of the type `tname` (see [`luaL_newmetatable`](#lual_newmetatable)) and returns the userdata's memory-block address (see [`lua_touserdata`](4.6-api-functions.md#lua_touserdata)).

### luaL\_checkversion

`[-0, +0, v]`

```
void luaL_checkversion (lua_State *L);
```

Checks whether the code making the call and the Lua library being called are using the same version of Lua and the same numeric types.

### luaL\_dofile

`[-0, +?, m]`

```
int luaL_dofile (lua_State *L, const char *filename);
```

Loads and runs the given file. It is defined as the following macro:

```
     (luaL_loadfile(L, filename) || lua_pcall(L, 0, LUA_MULTRET, 0))
```

It returns 0 ([`LUA_OK`](4-api.md#441-–-status-codes)) if there are no errors, or 1 in case of errors. (Except for out-of-memory errors, which are raised.)

### luaL\_dostring

`[-0, +?, –]`

```
int luaL_dostring (lua_State *L, const char *str);
```

Loads and runs the given string. It is defined as the following macro:

```
     (luaL_loadstring(L, str) || lua_pcall(L, 0, LUA_MULTRET, 0))
```

It returns 0 ([`LUA_OK`](4-api.md#441-–-status-codes)) if there are no errors, or 1 in case of errors.

### luaL\_error

`[-0, +0, v]`

```
int luaL_error (lua_State *L, const char *fmt, ...);
```

Raises an error. The error message format is given by `fmt` plus any extra arguments, following the same rules of [`lua_pushfstring`](4.6-api-functions.md#lua_pushfstring). It also adds at the beginning of the message the file name and the line number where the error occurred, if this information is available.

This function never returns, but it is an idiom to use it in C functions as `return luaL_error(args)`.

### luaL\_execresult

`[-0, +3, m]`

```
int luaL_execresult (lua_State *L, int stat);
```

This function produces the return values for process-related functions in the standard library ([`os.execute`](6.10-os.md#osexecute-command) and [`io.close`](6.9-io.md#ioclose-file)).

### luaL\_fileresult

`[-0, +(1|3), m]`

```
int luaL_fileresult (lua_State *L, int stat, const char *fname);
```

This function produces the return values for file-related functions in the standard library ([`io.open`](6.9-io.md#ioopen-filename--mode), [`os.rename`](6.10-os.md#osrename-oldname-newname), [`file:seek`](6.9-io.md#fileseek-whence--offset), etc.).

### luaL\_getmetafield

`[-0, +(0|1), m]`

```
int luaL_getmetafield (lua_State *L, int obj, const char *e);
```

Pushes onto the stack the field `e` from the metatable of the object at index `obj` and returns the type of the pushed value. If the object does not have a metatable, or if the metatable does not have this field, pushes nothing and returns `LUA_TNIL`.

### luaL\_getmetatable

`[-0, +1, m]`

```
int luaL_getmetatable (lua_State *L, const char *tname);
```

Pushes onto the stack the metatable associated with the name `tname` in the registry (see [`luaL_newmetatable`](#lual_newmetatable)), or **nil** if there is no metatable associated with that name. Returns the type of the pushed value.

### luaL\_getsubtable

`[-0, +1, e]`

```
int luaL_getsubtable (lua_State *L, int idx, const char *fname);
```

Ensures that the value `t[fname]`, where `t` is the value at index `idx`, is a table, and pushes that table onto the stack. Returns true if it finds a previous table there and false if it creates a new table.

### luaL\_gsub

`[-0, +1, m]`

```
const char *luaL_gsub (lua_State *L,
                       const char *s,
                       const char *p,
                       const char *r);
```

Creates a copy of string `s`, replacing any occurrence of the string `p` with the string `r`. Pushes the resulting string on the stack and returns it.

### luaL\_len

`[-0, +0, e]`

```
lua_Integer luaL_len (lua_State *L, int index);
```

Returns the "length" of the value at the given index as a number; it is equivalent to the '`#`' operator in Lua (see [§3.4.7](3-language.md#347-–-the-length-operator)). Raises an error if the result of the operation is not an integer. (This case can only happen through metamethods.)

### luaL\_loadbuffer

`[-0, +1, –]`

```
int luaL_loadbuffer (lua_State *L,
                     const char *buff,
                     size_t sz,
                     const char *name);
```

Equivalent to [`luaL_loadbufferx`](#lual_loadbufferx) with `mode` equal to `NULL`.

### luaL\_loadbufferx

`[-0, +1, –]`

```
int luaL_loadbufferx (lua_State *L,
                      const char *buff,
                      size_t sz,
                      const char *name,
                      const char *mode);
```

Loads a buffer as a Lua chunk. This function uses [`lua_load`](4.6-api-functions.md#lua_load) to load the chunk in the buffer pointed to by `buff` with size `sz`.

This function returns the same results as [`lua_load`](4.6-api-functions.md#lua_load). `name` is the chunk name, used for debug information and error messages. The string `mode` works as in the function [`lua_load`](4.6-api-functions.md#lua_load). In particular, this function supports mode '`B`' for fixed buffers.

### luaL\_loadfile

`[-0, +1, m]`

```
int luaL_loadfile (lua_State *L, const char *filename);
```

Equivalent to [`luaL_loadfilex`](#lual_loadfilex) with `mode` equal to `NULL`.

### luaL\_loadfilex

`[-0, +1, m]`

```
int luaL_loadfilex (lua_State *L, const char *filename,
                                            const char *mode);
```

Loads a file as a Lua chunk. This function uses [`lua_load`](4.6-api-functions.md#lua_load) to load the chunk in the file named `filename`. If `filename` is `NULL`, then it loads from the standard input. The first line in the file is ignored if it starts with a `#`.

The string `mode` works as in the function [`lua_load`](4.6-api-functions.md#lua_load).

This function returns the same results as [`lua_load`](4.6-api-functions.md#lua_load), or [`LUA_ERRFILE`](4-api.md#441-–-status-codes) for file-related errors.

As [`lua_load`](4.6-api-functions.md#lua_load), this function only loads the chunk; it does not run it.

### luaL\_loadstring

`[-0, +1, –]`

```
int luaL_loadstring (lua_State *L, const char *s);
```

Loads a string as a Lua chunk. This function uses [`lua_load`](4.6-api-functions.md#lua_load) to load the chunk in the zero-terminated string `s`.

This function returns the same results as [`lua_load`](4.6-api-functions.md#lua_load).

Also as [`lua_load`](4.6-api-functions.md#lua_load), this function only loads the chunk; it does not run it.

### luaL\_makeseed

`[-0, +0, –]`

```
unsigned int luaL_makeseed (lua_State *L);
```

Returns a value with a weak attempt for randomness. The parameter `L` can be `NULL` if there is no Lua state available.

### luaL\_newlib

`[-0, +1, m]`

```
void luaL_newlib (lua_State *L, const luaL_Reg l[]);
```

Creates a new table and registers there the functions in the list `l`.

It is implemented as the following macro:

```
     (luaL_newlibtable(L,l), luaL_setfuncs(L,l,0))
```

The array `l` must be the actual array, not a pointer to it.

### luaL\_newlibtable

`[-0, +1, m]`

```
void luaL_newlibtable (lua_State *L, const luaL_Reg l[]);
```

Creates a new table with a size optimized to store all entries in the array `l` (but does not actually store them). It is intended to be used in conjunction with [`luaL_setfuncs`](#lual_setfuncs) (see [`luaL_newlib`](#lual_newlib)).

It is implemented as a macro. The array `l` must be the actual array, not a pointer to it.

### luaL\_newmetatable

`[-0, +1, m]`

```
int luaL_newmetatable (lua_State *L, const char *tname);
```

If the registry already has the key `tname`, returns 0. Otherwise, creates a new table to be used as a metatable for userdata, adds to this new table the pair `__name = tname`, adds to the registry the pair `[tname] = new table`, and returns 1.

In both cases, the function pushes onto the stack the final value associated with `tname` in the registry.

Usage note: Beware the use of the return value of this function to conditionally initializes the new metatable (e.g., by adding metamethods to it). If the initialization raises an error, the metatable will not be properly initialized, but a subsequent execution of that code will detect that the metatable already exists and then skip the initialization.

### luaL\_newstate

`[-0, +0, –]`

```
lua_State *luaL_newstate (void);
```

Creates a new Lua state. It calls [`lua_newstate`](4.6-api-functions.md#lua_newstate) with [`luaL_alloc`](#lual_alloc) as the allocator function and the result of `luaL_makeseed(NULL)` as the seed, and then sets a warning function and a panic function (see [§4.4](4-api.md#44-–-error-handling-in-c)) that print messages to the standard error output.

Returns the new state, or `NULL` if there is a memory allocation error.

### luaL\_opt

`[-0, +0, –]`

```
T luaL_opt (L, func, arg, dflt);
```

This macro is defined as follows:

```
     (lua_isnoneornil(L,(arg)) ? (dflt) : func(L,(arg)))
```

In words, if the argument `arg` is nil or absent, the macro results in the default `dflt`. Otherwise, it results in the result of calling `func` with the state `L` and the argument index `arg` as arguments. Note that it evaluates the expression `dflt` only if needed.

### luaL\_optinteger

`[-0, +0, v]`

```
lua_Integer luaL_optinteger (lua_State *L,
                             int arg,
                             lua_Integer d);
```

If the function argument `arg` is an integer (or it is convertible to an integer), returns this integer. If this argument is absent or is **nil**, returns `d`. Otherwise, raises an error.

### luaL\_optlstring

`[-0, +0, v]`

```
const char *luaL_optlstring (lua_State *L,
                             int arg,
                             const char *d,
                             size_t *l);
```

If the function argument `arg` is a string, returns this string. If this argument is absent or is **nil**, returns `d`. Otherwise, raises an error.

If `l` is not `NULL`, fills its referent with the result's length. If the result is `NULL` (only possible when returning `d` and `d == NULL`), its length is considered zero.

This function uses [`lua_tolstring`](4.6-api-functions.md#lua_tolstring) to get its result, so all conversions and caveats of that function apply here.

### luaL\_optnumber

`[-0, +0, v]`

```
lua_Number luaL_optnumber (lua_State *L, int arg, lua_Number d);
```

If the function argument `arg` is a number, returns this number as a `lua_Number`. If this argument is absent or is **nil**, returns `d`. Otherwise, raises an error.

### luaL\_optstring

`[-0, +0, v]`

```
const char *luaL_optstring (lua_State *L,
                            int arg,
                            const char *d);
```

If the function argument `arg` is a string, returns this string. If this argument is absent or is **nil**, returns `d`. Otherwise, raises an error.

### luaL\_prepbuffer

`[-?, +?, m]`

```
char *luaL_prepbuffer (luaL_Buffer *B);
```

Equivalent to [`luaL_prepbuffsize`](#lual_prepbuffsize) with the predefined size `LUAL_BUFFERSIZE`.

### luaL\_prepbuffsize

`[-?, +?, m]`

```
char *luaL_prepbuffsize (luaL_Buffer *B, size_t sz);
```

Returns an address to a space of size `sz` where you can copy a string to be added to buffer `B` (see [`luaL_Buffer`](#lual_buffer)). After copying the string into this space you must call [`luaL_addsize`](#lual_addsize) with the size of the string to actually add it to the buffer.

### luaL\_pushfail

`[-0, +1, –]`

```
void luaL_pushfail (lua_State *L);
```

Pushes the **fail** value onto the stack (see [§6](6-standard-libraries.md#6-–-the-standard-libraries)).

### luaL\_pushresult

`[-?, +1, m]`

```
void luaL_pushresult (luaL_Buffer *B);
```

Finishes the use of buffer `B` leaving the final string on the top of the stack.

### luaL\_pushresultsize

`[-?, +1, m]`

```
void luaL_pushresultsize (luaL_Buffer *B, size_t sz);
```

Equivalent to the sequence [`luaL_addsize`](#lual_addsize), [`luaL_pushresult`](#lual_pushresult).

### luaL\_ref

`[-1, +0, m]`

```
int luaL_ref (lua_State *L, int t);
```

Creates and returns a *reference*, in the table at index `t`, for the object on the top of the stack (and pops the object).

The reference system uses the integer keys of the table. A reference is a unique integer key; [`luaL_ref`](#lual_ref) ensures the uniqueness of the keys it returns. The entry 1 is reserved for internal use. Before the first use of [`luaL_ref`](#lual_ref), the integer keys of the table should form a proper sequence (no holes), and the value at entry 1 should be false: **nil** if the sequence is empty, **false** otherwise. You should not manually set integer keys in the table after the first use of [`luaL_ref`](#lual_ref).

You can retrieve an object referred by the reference `r` by calling `lua_rawgeti(L,t,r)` or `lua_geti(L,t,r)`. The function [`luaL_unref`](#lual_unref) frees a reference.

If the object on the top of the stack is **nil**, [`luaL_ref`](#lual_ref) returns the constant `LUA_REFNIL`. The constant `LUA_NOREF` is guaranteed to be different from any reference returned by [`luaL_ref`](#lual_ref).

### luaL\_Reg

```
typedef struct luaL_Reg {
  const char *name;
  lua_CFunction func;
} luaL_Reg;
```

Type for arrays of functions to be registered by [`luaL_setfuncs`](#lual_setfuncs). `name` is the function name and `func` is a pointer to the function. Any array of [`luaL_Reg`](#lual_reg) must end with a sentinel entry in which both `name` and `func` are `NULL`.

### luaL\_requiref

`[-0, +1, e]`

```
void luaL_requiref (lua_State *L, const char *modname,
                    lua_CFunction openf, int glb);
```

If `package.loaded[modname]` is not true, calls the function `openf` with the string `modname` as an argument and sets the call result to `package.loaded[modname]`, as if that function has been called through [`require`](6.4-modules.md#require-modname).

If `glb` is true, also stores the module into the global variable `modname`.

Leaves a copy of the module on the stack.

### luaL\_setfuncs

`[-nup, +0, m]`

```
void luaL_setfuncs (lua_State *L, const luaL_Reg *l, int nup);
```

Registers all functions in the array `l` (see [`luaL_Reg`](#lual_reg)) into the table on the top of the stack (below optional upvalues, see next).

When `nup` is not zero, all functions are created with `nup` upvalues, initialized with copies of the `nup` values previously pushed on the stack on top of the library table. These values are popped from the stack after the registration.

A function with a `NULL` value represents a placeholder, which is filled with **false**.

### luaL\_setmetatable

`[-0, +0, –]`

```
void luaL_setmetatable (lua_State *L, const char *tname);
```

Sets the metatable of the object on the top of the stack as the metatable associated with name `tname` in the registry (see [`luaL_newmetatable`](#lual_newmetatable)).

### luaL\_alloc

```
void *luaL_alloc (void *ud, void *ptr, size_t osize, size_t nsize);
```

A standard allocator function for Lua (see [`lua_Alloc`](4.6-api-functions.md#lua_alloc)), built on top of the C functions `realloc` and `free`.

### luaL\_Stream

```
typedef struct luaL_Stream {
  FILE *f;
  lua_CFunction closef;
} luaL_Stream;
```

The standard representation for file handles used by the standard I/O library.

A file handle is implemented as a full userdata, with a metatable called `LUA_FILEHANDLE` (where `LUA_FILEHANDLE` is a macro with the actual metatable's name). The metatable is created by the I/O library (see [`luaL_newmetatable`](#lual_newmetatable)).

This userdata must start with the structure `luaL_Stream`; it can contain other data after this initial structure. The field `f` points to the corresponding C stream, or it is `NULL` to indicate an incompletely created handle. The field `closef` points to a Lua function that will be called to close the stream when the handle is closed or collected; this function receives the file handle as its sole argument and must return either a true value, in case of success, or a false value plus an error message, in case of error. Once Lua calls this field, it changes the field value to `NULL` to signal that the handle is closed.

### luaL\_testudata

`[-0, +0, m]`

```
void *luaL_testudata (lua_State *L, int arg, const char *tname);
```

This function works like [`luaL_checkudata`](#lual_checkudata), except that, when the test fails, it returns `NULL` instead of raising an error.

### luaL\_tolstring

`[-0, +1, e]`

```
const char *luaL_tolstring (lua_State *L, int idx, size_t *len);
```

Converts any Lua value at the given index to a C string in a reasonable format. The resulting string is pushed onto the stack and also returned by the function (see [§4.1.3](4-api.md#413-–-pointers-to-strings)). If `len` is not `NULL`, the function also sets `*len` with the string length.

If the value has a metatable with a `__tostring` field, then `luaL_tolstring` calls the corresponding metamethod with the value as argument, and uses the result of the call as its result.

### luaL\_traceback

`[-0, +1, m]`

```
void luaL_traceback (lua_State *L, lua_State *L1, const char *msg,
                     int level);
```

Creates and pushes a traceback of the stack `L1`. If `msg` is not `NULL`, it is appended at the beginning of the traceback. The `level` parameter tells at which level to start the traceback.

### luaL\_typeerror

`[-0, +0, v]`

```
int luaL_typeerror (lua_State *L, int arg, const char *tname);
```

Raises a type error for the argument `arg` of the C function that called it, using a standard message; `tname` is a "name" for the expected type. This function never returns.

### luaL\_typename

`[-0, +0, –]`

```
const char *luaL_typename (lua_State *L, int index);
```

Returns the name of the type of the value at the given index.

### luaL\_unref

`[-0, +0, –]`

```
void luaL_unref (lua_State *L, int t, int ref);
```

Releases a reference (see [`luaL_ref`](#lual_ref)). The integer `ref` must be either [`LUA_NOREF`](#lual_ref), [`LUA_REFNIL`](#lual_ref), or a reference previously returned by [`luaL_ref`](#lual_ref) and not already released. If `ref` is either [`LUA_NOREF`](#lual_ref) or [`LUA_REFNIL`](#lual_ref) this function does nothing. Otherwise, the entry is removed from the table, so that the referred object can be collected and the reference `ref` can be used again by [`luaL_ref`](#lual_ref).

### luaL\_where

`[-0, +1, m]`

```
void luaL_where (lua_State *L, int lvl);
```

Pushes onto the stack a string identifying the current position of the control at level `lvl` in the call stack. Typically this string has the following format:

```
     chunkname:currentline:
```

Level 0 is the running function, level 1 is the function that called the running function, etc.

This function is used to build a prefix for error messages.

---

*From the Lua 5.5 Reference Manual, © 2020–2025 Lua.org, PUC-Rio, freely available under the [Lua license](https://www.lua.org/license.html). Generated by `kernel/tools/lua-manual.py`: edit the script, not this page.*
