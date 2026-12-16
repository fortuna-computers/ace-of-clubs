-- Lua 5.5 / 5.4 standard-library functions that Teal 0.24.8's built-in
-- definitions lack. Loaded as the global environment by /sys/sh/tl (tl.sed)
-- and by `make teal-check` (--global-env-def lua55).
--
-- Only new globals can be declared here: Teal will not merge a second
-- `global record table` into its built-in one, so `table.create` and
-- `collectgarbage("param", ...)` are still unknown to the checker (see
-- OPEN_QUESTIONS "Teal declarations").

-- warn(msg1, ...): emit a warning; "@on" and "@off" are control messages.
global warn: function(msg: string, ...: string)
