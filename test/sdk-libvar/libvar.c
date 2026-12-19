// A library with a variable: programs must not use it (16.58b).
int libvar_counter;

int libvar_get(void)
{
    return libvar_counter;
}
