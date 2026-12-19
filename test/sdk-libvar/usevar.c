// Uses libvar_counter, a library's variable: the SDK's check refuses it.
extern int libvar_counter;

int main(void)
{
    return libvar_counter;
}
