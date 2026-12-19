// dlmod.so: a module that needs libdltest.so.1, dlopened by dltest (16.58a):
// it shares the program's copy of the library.
int libdltest_count(int step);

int dlmod_count(void)
{
    return libdltest_count(0);
}
