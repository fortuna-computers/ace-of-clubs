-- Teal declarations for socket.url (LuaSocket's URL parser).

local record url
   -- The parts of a URL; absent parts are nil.
   record Parsed
      scheme: string
      authority: string
      path: string
      params: string
      query: string
      fragment: string
      userinfo: string
      user: string
      password: string
      host: string
      port: string
   end

   escape: function(s: string): string
   unescape: function(s: string): string
   parse: function(url: string, default?: Parsed): Parsed
   build: function(parsed: Parsed): string
   absolute: function(base: string | Parsed, relative: string | Parsed): string
   parse_path: function(path: string): {string}
   build_path: function(parsed: {string}, unsafe?: boolean): string
end

return url
