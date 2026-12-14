/* Ace of Clubs port of neatvi: what upstream's cmd.c and lsp.c provide,
 * left out here. Running other programs (:!, filters, :r !cmd, :w !cmd,
 * the ecmd helper) needs fork and pipes; the language-server client needs
 * them too. Both may come later with posix_spawn (DECISIONS 2026-12-05). */
#include <stddef.h>

#include "vi.h"

static void no_commands(void)
{
	ex_show("shell commands are not supported here");
}

char *cmd_pipe(char *cmd, char *ibuf, int oproc)
{
	(void)cmd; (void)ibuf; (void)oproc;
	no_commands();
	return NULL;
}

char *cmd_unix(char *path, char *ibuf)
{
	(void)path; (void)ibuf;
	no_commands();
	return NULL;
}

int cmd_exec(char *cmd)
{
	(void)cmd;
	no_commands();
	return 1;
}

int lsp_init(char *cmd[])
{
	(void)cmd;
	return 1;	/* failed: ex.c reports it */
}

void lsp_done(void) {}
int lsp_on(void) { return 0; }
void lsp_modified(char *path, char *ft) { (void)path; (void)ft; }

int lsp_definition(char *path, int row, int off, char *ft, char *dst, int dstlen, int *drow, int *doff)
{
	(void)path; (void)row; (void)off; (void)ft; (void)dst; (void)dstlen; (void)drow; (void)doff;
	return 1;
}

char *lsp_find(char *path, int row, int off, char *ft)
{
	(void)path; (void)row; (void)off; (void)ft;
	return NULL;
}

char *lsp_hover(char *path, int row, int off, char *ft)
{
	(void)path; (void)row; (void)off; (void)ft;
	return NULL;
}
