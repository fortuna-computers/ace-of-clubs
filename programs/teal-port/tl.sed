# Applied to upstream's `tl` (programs/teal/tl) to make /sys/sh/tl.
# 1. Lua 5.5 makes a `for` variable read-only; upstream assigns to `entry` in
#    filename_to_module_name: loop on a copy.
# 2. The interpreter is the Ace's lua, not /usr/bin/env.
1s|.*|#!/sys/sh/lua|
s|^   for entry in path:gmatch("\[^;\]+") do$|   for entry_ in path:gmatch("[^;]+") do local entry = entry_|
# 3. Use the Ace's Lua 5.5 declarations (task 5.4b2: /sys/lualib/lua55.d.tl) as the
#    global environment when the file exists and --global-env-def was not given.
#    A no-op until that file exists, and on the PC.
s|^   if args\["global_env_def"\] then$|   if #args["global_env_def"] == 0 and io.open("/sys/lualib/lua55.d.tl") then tlconfig["global_env_def"] = "lua55" end\n&|
# 4. The Ace has no io.popen; the working directory comes from posix.getcwd when
#    sh did not export PWD.
s|^   local wd = os.getenv("PWD")$|   local wd = os.getenv("PWD") or require("posix").getcwd()|
