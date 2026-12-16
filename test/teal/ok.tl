local record Point
   x: number
   y: number
end

local function add<T>(a: T, b: T, f: function(T, T): T): T
   return f(a, b)
end

local p: Point = { x = 1, y = 2 }
print(add(p.x, p.y, function(a: number, b: number): number return a + b end))
