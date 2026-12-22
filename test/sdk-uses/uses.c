// A program that uses the SDK's shared libraries: ui, which needs wm (16.72).
#include <ui.h>

int main(void)
{
    if (ui_init() < 0)
        return 1;
    ui_exit();
    return 0;
}
