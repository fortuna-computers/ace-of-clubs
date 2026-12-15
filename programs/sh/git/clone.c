#include "common.h"

typedef struct progress_data {
	git_indexer_progress fetch_progress;
	size_t completed_steps;
	size_t total_steps;
	const char *path;
} progress_data;

static void print_progress(const progress_data *pd)
{
	int network_percent = pd->fetch_progress.total_objects > 0 ?
		(100*pd->fetch_progress.received_objects) / pd->fetch_progress.total_objects :
		0;
	int index_percent = pd->fetch_progress.total_objects > 0 ?
		(100*pd->fetch_progress.indexed_objects) / pd->fetch_progress.total_objects :
		0;

	int checkout_percent = pd->total_steps > 0
		? (int)((100 * pd->completed_steps) / pd->total_steps)
		: 0;
	size_t kbytes = pd->fetch_progress.received_bytes / 1024;

	if (pd->fetch_progress.total_objects &&
		pd->fetch_progress.received_objects == pd->fetch_progress.total_objects) {
		printf("Resolving deltas %u/%u\r",
		       pd->fetch_progress.indexed_deltas,
		       pd->fetch_progress.total_deltas);
	} else {
		/* ace: one short line redrawn with \r, under 80 columns (was one
		 * wide line per update, with the path). */
		printf("net %3d%% (%4" PRIuZ " KB, %u/%u), idx %3d%%, chk %3d%%   \r",
		   network_percent, kbytes,
		   pd->fetch_progress.received_objects, pd->fetch_progress.total_objects,
		   index_percent, checkout_percent);
	}
	fflush(stdout);
}

static int sideband_progress(const char *str, int len, void *payload)
{
	(void)payload; /* unused */

	printf("remote: %.*s", len, str);
	fflush(stdout);
	return 0;
}

static int fetch_progress(const git_indexer_progress *stats, void *payload)
{
	progress_data *pd = (progress_data*)payload;
	pd->fetch_progress = *stats;
	print_progress(pd);
	return 0;
}
static void checkout_progress(const char *path, size_t cur, size_t tot, void *payload)
{
	progress_data *pd = (progress_data*)payload;
	pd->completed_steps = cur;
	pd->total_steps = tot;
	pd->path = path;
	print_progress(pd);
}


int lg2_clone(git_repository *repo, int argc, char **argv)
{
	progress_data pd = {{0}};
	git_repository *cloned_repo = NULL;
	git_clone_options clone_opts = GIT_CLONE_OPTIONS_INIT;
	git_checkout_options checkout_opts = GIT_CHECKOUT_OPTIONS_INIT;
	struct args_info args = ARGS_INFO_INIT;
	const char *url = NULL, *path = NULL, *depth = NULL;
	/* ace: progress only on a terminal, so scripts and tests see clean output. */
	int show_progress = isatty(STDOUT_FILENO);
	int error;

	(void)repo; /* unused */

	/* ace: options --bare and --depth N (lg2 took only <url> <path>). */
	args.argc = argc;
	args.argv = argv;
	for (args.pos = 1; args.pos < argc; ++args.pos) {
		const char *a = argv[args.pos];

		if (!strcmp(a, "--bare")) {
			clone_opts.bare = 1;
		} else if (optional_str_arg(&depth, &args, "--depth", NULL)) {
			clone_opts.fetch_opts.depth = depth ? atoi(depth) : 0;
			if (clone_opts.fetch_opts.depth <= 0) {
				fprintf(stderr, "clone: --depth needs a number above 0\n");
				return -1;
			}
		} else if (a[0] == '-') {
			fprintf(stderr, "clone: unknown option '%s'\n", a);
			return -1;
		} else if (!url) {
			url = a;
		} else if (!path) {
			path = a;
		} else {
			url = NULL;
			break;
		}
	}

	/* Validate args */
	if (!url || !path) {
		printf ("USAGE: %s [--bare] [--depth N] <url> <path>\n", argv[0]);
		return -1;
	}

	/* Set up options */
	checkout_opts.checkout_strategy = GIT_CHECKOUT_SAFE;
	if (show_progress) {
		checkout_opts.progress_cb = checkout_progress;
		checkout_opts.progress_payload = &pd;
		clone_opts.fetch_opts.callbacks.sideband_progress = sideband_progress;
		clone_opts.fetch_opts.callbacks.transfer_progress = &fetch_progress;
	}
	clone_opts.checkout_opts = checkout_opts;
	clone_opts.fetch_opts.callbacks.credentials = cred_acquire_cb;
	clone_opts.fetch_opts.callbacks.payload = &pd;

	/* Do the clone */
	error = git_clone(&cloned_repo, url, path, &clone_opts);
	if (show_progress)
		printf("\n");
	if (error != 0) {
		const git_error *err = git_error_last();
		if (err) printf("ERROR %d: %s\n", err->klass, err->message);
		else printf("ERROR %d: no detailed info\n", error);
	}
	else if (cloned_repo) git_repository_free(cloned_repo);
	return error;
}
