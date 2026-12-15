// Host test of the `#!` line parser.
#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "proc_shebang.h"

static int parse(const char *s, char *interp, char *arg)
{
    return proc_shebang_parse(s, strlen(s), interp, arg);
}

int main(void)
{
    char i[PROC_SHEBANG_MAX], a[PROC_SHEBANG_MAX];
    assert(parse("", i, a) == 0 && i[0] == '\0');
    assert(parse("#", i, a) == 0);
    assert(parse("\177ELF....", i, a) == 0);
    assert(parse("print(1)\n", i, a) == 0);

    assert(parse("#!/sys/sh/lua\nprint(1)\n", i, a) == 1);
    assert(strcmp(i, "/sys/sh/lua") == 0 && a[0] == '\0');

    assert(parse("#!  /sys/sh/lua  -e  x \n", i, a) == 1);
    assert(strcmp(i, "/sys/sh/lua") == 0 && strcmp(a, "-e  x") == 0);

    assert(parse("#!/sys/sh/lua -x\r\nrest", i, a) == 1);
    assert(strcmp(i, "/sys/sh/lua") == 0 && strcmp(a, "-x") == 0);

    assert(parse("#!/a", i, a) == 1 && strcmp(i, "/a") == 0);   // short file, no newline
    assert(parse("#!\n", i, a) == -ENOEXEC);
    assert(parse("#!   \n", i, a) == -ENOEXEC);
    assert(parse("#!", i, a) == -ENOEXEC);

    char buf[300];
    memset(buf, 'x', sizeof buf);
    memcpy(buf, "#!/", 3);
    buf[2 + 127] = '\n';                       // exactly 127 bytes after "#!"
    assert(proc_shebang_parse(buf, PROC_SHEBANG_HEAD, i, a) == 1);
    assert(strlen(i) == 127);
    buf[2 + 127] = 'x';
    buf[2 + 128] = '\n';                       // 128: too long
    assert(proc_shebang_parse(buf, PROC_SHEBANG_HEAD, i, a) == -ENOEXEC);
    puts("test_proc_shebang: ok");
    return 0;
}
