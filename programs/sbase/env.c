/* See LICENSE file for copyright and license details. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <spawn.h> /* ACE PATCH */
#include <sys/wait.h> /* ACE PATCH */

#include "util.h"

extern char **environ;

/* ACE PATCH: env -i */
static void
clearenv_ace(void)
{
	char name[256];
	size_t len;

	while (*environ) {
		len = strcspn(*environ, "=");
		if (len >= sizeof(name))
			len = sizeof(name) - 1;
		memcpy(name, *environ, len);
		name[len] = '\0';
		if (unsetenv(name) < 0)
			eprintf("unsetenv %s:", name);
	}
}

static void
usage(void)
{
	eprintf("usage: %s [-i] [-u var] ... [var=value] ... [cmd [arg ...]]\n", argv0);
}

int
main(int argc, char *argv[])
{
	int savederrno;

	ARGBEGIN {
	case 'i':
		/* ACE PATCH (doc/modules/apps/coreutils.md): the kernel owns
		 * the environment, so empty it through unsetenv. */
		clearenv_ace();
		break;
	case 'u':
		if (unsetenv(EARGF(usage())) < 0)
			eprintf("unsetenv:");
		break;
	default:
		usage();
	} ARGEND

	for (; *argv && strchr(*argv, '='); argc--, argv++)
		putenv(*argv);

	if (*argv) {
		/* ACE PATCH (doc/modules/apps/coreutils.md): no exec; spawn the
		 * command, wait, and end with its status. */
		pid_t pid;
		int status;

		fflush(stdout);
		if ((savederrno = posix_spawnp(&pid, *argv, NULL, NULL, argv, environ))) {
			errno = savederrno;
			weprintf("execvp %s:", *argv);
			return 126 + (savederrno == ENOENT);
		}
		if (waitpid(pid, &status, 0) < 0)
			eprintf("waitpid:");
		return WEXITSTATUS(status);
	}

	for (; *environ; environ++)
		puts(*environ);

	return fshut(stdout, "<stdout>");
}
