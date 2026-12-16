local record Util
   n: number
   label: string
end

function Util:bump(k: number): number
   return self.n + k
end

local function helper(a: number): number
   return a + 1
end

function Util.twice(a: number): number
   return helper(a) * 2
end

return Util
