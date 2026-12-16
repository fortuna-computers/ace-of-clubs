-- Teal declarations for /sys/lualib/posix.so (doc/developer/lua/lua-posix.md).
-- A call that fails returns nil, message, errno: every result is declared as
-- "T, string, integer" (Teal accepts nil for any T), except lists: ipairs(ace.ps())
-- must type-check, so a list function is declared with its list alone.

local record posix
   -- A file descriptor object (a pipe end, a file, a queue, a pty side).
   record Fd
      read: function(self: Fd, n?: integer): string, string, integer
      write: function(self: Fd, s: string): integer, string, integer
      seek: function(self: Fd, whence?: string, offset?: integer): integer, string, integer
      truncate: function(self: Fd, length: integer): boolean, string, integer
      stat: function(self: Fd): posix.Stat, string, integer
      isatty: function(self: Fd): boolean
      fileno: function(self: Fd): integer
      nonblock: function(self: Fd, on?: boolean): boolean, string, integer
      dup: function(self: Fd): Fd, string, integer
      sync: function(self: Fd): boolean, string, integer
      close: function(self: Fd): boolean, string, integer
   end

   record Stat
      type: string -- "file", "dir", "char", "fifo", "link" or "other"
      size: integer
      mode: integer
      mtime: integer
   end

   record SpawnOptions
      stdin: Fd | integer
      stdout: Fd | integer
      stderr: Fd | integer
      pgroup: integer
   end

   -- The terminal's settings (tcgetattr gives all fields; tcsetattr takes any).
   record TermAttr
      icanon: boolean
      echo: boolean
      isig: boolean
      icrnl: boolean
      vmin: integer
      vtime: integer
      vintr: integer
      verase: integer
      veof: integer
   end

   record PollEvents
      IN: boolean
      PRI: boolean
      OUT: boolean
      ERR: boolean
      HUP: boolean
      NVAL: boolean
   end

   record PollEntry
      events: PollEvents
      revents: PollEvents
   end

   record MqAttr
      maxmsg: integer
      msgsize: integer
      curmsgs: integer
      nonblock: boolean
   end

   -- File descriptors
   open: function(path: string, mode?: string): Fd, string, integer
   read: function(fd: Fd | integer, n?: integer): string, string, integer
   write: function(fd: Fd | integer, s: string): integer, string, integer
   seek: function(fd: Fd | integer, whence?: string, offset?: integer): integer, string, integer
   truncate: function(fd: Fd | integer, length: integer): boolean, string, integer
   fstat: function(fd: Fd | integer): Stat, string, integer
   isatty: function(fd: Fd | integer): boolean
   pipe: function(): Fd, Fd
   nonblock: function(fd: Fd | integer, on?: boolean): boolean, string, integer
   dup: function(fd: Fd | integer): Fd, string, integer
   dup2: function(fd: Fd | integer, n: integer): boolean, string, integer
   fsync: function(fd: Fd | integer): boolean, string, integer
   close: function(fd: Fd | integer): boolean, string, integer

   -- Files and directories
   stat: function(path: string): Stat, string, integer
   dir: function(path?: string): {string}
   mkdir: function(path: string): boolean, string, integer
   rmdir: function(path: string): boolean, string, integer
   chdir: function(path: string): boolean, string, integer
   getcwd: function(): string, string, integer
   access: function(path: string, mode?: string): boolean, string, integer
   utime: function(path: string, mtime?: integer): boolean, string, integer

   -- Processes
   spawn: function(argv: {string}, opts?: SpawnOptions): integer, string, integer
   spawnp: function(argv: {string}, opts?: SpawnOptions): integer, string, integer
   wait: function(pid?: integer, nohang?: boolean): integer, integer
   kill: function(pid: integer, sig?: integer): boolean, string, integer
   getpid: function(): integer
   setenv: function(name: string, value: string): boolean, string, integer
   unsetenv: function(name: string): boolean, string, integer

   -- Terminal
   tcgetattr: function(fd: Fd | integer): TermAttr, string, integer
   tcsetattr: function(fd: Fd | integer, t: TermAttr, when?: string): boolean, string, integer
   tcgetpgrp: function(fd: Fd | integer): integer, string, integer
   tcsetpgrp: function(fd: Fd | integer, pgid: integer): boolean, string, integer
   winsize: function(fd: Fd | integer): integer, integer
   openpty: function(rows?: integer, cols?: integer): Fd, Fd

   getentropy: function(n: integer): string, string, integer

   -- Time
   sleep: function(seconds: number)
   clock_gettime: function(): integer, integer
   clock_settime: function(seconds: integer, nanoseconds?: integer): boolean, string, integer

   -- Waiting. The keys are Fd objects or integers: Teal has no union key type.
   poll: function(fds: {any:PollEntry}, timeout?: number): integer, string, integer

   -- Message queues (a queue is an Fd)
   mq_open: function(name: string, flags: string, maxmsg?: integer, msgsize?: integer): Fd, string, integer
   mq_send: function(fd: Fd | integer, s: string, timeout?: number): boolean, string, integer
   mq_receive: function(fd: Fd | integer, timeout?: number): string, string, integer
   mq_getattr: function(fd: Fd | integer): MqAttr, string, integer
   mq_unlink: function(name: string): boolean, string, integer
   mq_close: function(fd: Fd | integer): boolean, string, integer
end

return posix
