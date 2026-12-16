-- Teal declarations for ltn12 (LuaSocket's filters, sources, sinks and pumps).

local record ltn12
   -- A source returns the next chunk, or nil (then an optional error) at the end.
   type Source = function(): string, string
   -- A sink takes a chunk (nil ends it); it returns 1 to continue, or nil and an error.
   type Sink = function(chunk: string): integer, string
   -- A filter takes a chunk (nil flushes) and returns the filtered chunk.
   type Filter = function(chunk: string): string

   record filter
      cycle: function(low: function(ctx: any, chunk: string, extra: any): string, ctx: any, extra?: any): Filter -- ctx: the filter's private state
      chain: function(...: Filter): Filter
   end

   record source
      empty: function(): Source
      error: function(err: string): Source
      file: function(handle: FILE, io_err?: string): Source
      simplify: function(src: Source): Source
      string: function(s: string): Source
      table: function(t: {string}): Source
      rewind: function(src: Source): Source
      chain: function(src: Source, f: Filter, ...: Filter): Source
      cat: function(...: Source): Source
   end

   record sink
      table: function(t?: {string}): Sink, {string}
      simplify: function(snk: Sink): Sink
      file: function(handle: FILE, io_err?: string): Sink
      null: function(): Sink
      error: function(err: string): Sink
      chain: function(f: Filter, snk: Sink, ...: Filter): Sink
   end

   record pump
      step: function(src: Source, snk: Sink): integer, string
      all: function(src: Source, snk: Sink, step?: function(src: Source, snk: Sink): integer, string): integer, string
   end
end

return ltn12
