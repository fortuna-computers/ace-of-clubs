// libdltest2.so.1: a library that needs another library (libdltest.so.1),
// for dltest (16.58a).
int libdltest_count(int step);

// The process's libdltest counter, through libdltest.
int libdltest2_count(void)
{
    return libdltest_count(0);
}
