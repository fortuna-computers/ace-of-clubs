# Sample page for the examples checker

Not documentation: `check.py --self-test` expects two C blocks (one good, one
broken) and two Lua blocks (one good, one broken); the fragment, the `sh` block
and the block outside an "Example" heading are skipped.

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

## Another section

```lua
x = = skipped
```
