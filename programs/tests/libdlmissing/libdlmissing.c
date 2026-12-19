// libdlmissing.so.1: built and linked against, but not put in the ROM, so
// a program or module that needs it fails to load (16.58a).
int libdlmissing_answer(void)
{
    return 42;
}
