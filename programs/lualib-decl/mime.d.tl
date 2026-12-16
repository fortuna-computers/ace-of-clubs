-- Teal declarations for mime (LuaSocket's MIME encoders and decoders).
-- Each encoder returns the encoded chunk and the carry-over to pass to the next call.

local record mime
   b64: function(chunk: string, nextchunk?: string): string, string
   unb64: function(chunk: string, nextchunk?: string): string, string
   qp: function(chunk: string, nextchunk?: string, marker?: string): string, string
   unqp: function(chunk: string, nextchunk?: string): string, string
   qpwrp: function(n: integer, chunk: string, length?: integer): integer, string
   wrp: function(n: integer, chunk: string, length?: integer): integer, string
   eol: function(ctx: integer, chunk: string, marker?: string): string, integer
   dot: function(ctx: integer, chunk: string): string, integer
   encode: function(name: string, ...: any): function(chunk: string): string -- options are per encoder
   decode: function(name: string, ...: any): function(chunk: string): string
   normalize: function(marker?: string): function(chunk: string): string
   stuff: function(): function(chunk: string): string
   wrap: function(name: string, ...: any): function(chunk: string): string
   encodet: {string:function}
   decodet: {string:function}
   wrapt: {string:function}
   _VERSION: string
end

return mime
