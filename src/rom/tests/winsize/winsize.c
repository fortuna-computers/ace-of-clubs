// Test program: print the terminal's size as TIOCGWINSZ gives it, and
// whether Ctrl-C is a plain byte with ISIG off ("winsize isig").
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static int read_with_isig_off(void)
{
    struct termios old, raw;
    if (tcgetattr(0, &old) != 0) {
        fprintf(stderr, "winsize: tcgetattr: %s\n", strerror(errno));
        return 1;
    }
    raw = old;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
    tcsetattr(0, TCSANOW, &raw);
    printf("ISIG off: press Ctrl-C (or any key)\n");
    fflush(stdout);
    char c = 0;
    ssize_t n = read(0, &c, 1);
    tcsetattr(0, TCSANOW, &old);
    printf("read %d byte(s): 0x%02x\n", (int)n, (unsigned char)c);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "isig") == 0)
        return read_with_isig_off();
    struct winsize ws;
    if (ioctl(1, TIOCGWINSZ, &ws) != 0) {
        fprintf(stderr, "winsize: ioctl TIOCGWINSZ on stdout: %s\n", strerror(errno));
        return 1;
    }
    printf("%u rows, %u columns\n", ws.ws_row, ws.ws_col);
    return 0;
}
