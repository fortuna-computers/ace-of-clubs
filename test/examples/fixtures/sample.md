# Sample page for the examples checker

Not documentation: `check.py --self-test` expects two C blocks, two Lua blocks
and two Teal blocks (each pair: one good, one broken); the fragments, the `sh`
block and the block outside an "Example" heading are skipped.

```c
not checked: outside an Example heading
```

## Example

```c
#include <stdio.h>

int main(void)
{
    puts("hello");
    return 0;
}
```

```lua
print("hello")
```

```c fragment
puts("a fragment is skipped");
```

```teal
local n: integer = 3
print(n + 1)
```

```teal fragment
local n: integer = "a fragment is skipped"
```

```sh
echo skipped
```

### Broken

```c
int main(void) { return no_such_function(); }
```

```lua
print("unterminated
```

```teal
local n: integer = "text"
print(n)
```

## Another section

```lua
x = = skipped
```
