// dlmodmissing.so: a module that needs libdlmissing.so.1, which is not in
// the ROM: dlopen fails and dlerror names the library (16.58a).
int libdlmissing_answer(void);

int dlmodmissing_answer(void)
{
    return libdlmissing_answer();
}
