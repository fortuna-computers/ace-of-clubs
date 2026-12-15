/*
 * libgit2 "push" example - shows how to push to remote
 *
 * Written by the libgit2 contributors
 *
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 *
 * You should have received a copy of the CC0 Public Domain Dedication along
 * with this software. If not, see
 * <http://creativecommons.org/publicdomain/zero/1.0/>.
 */

#include "common.h"

/**
 * This example demonstrates the libgit2 push API to roughly
 * simulate `git push`.
 *
 * This does not have:
 *
 * - Robust error handling
 * - Any of the `git push` options
 *
 * This does have:
 *
 * - Example of push to origin/master
 * 
 */

/* ace: the server may refuse a ref after accepting the pack (a hook, a
 * protected branch): report it and fail, as git does. */
static int push_update_cb(const char *refname, const char *status, void *data)
{
	(void)data;
	if (status) {
		fprintf(stderr, "push: %s rejected: %s\n", refname, status);
		return -1;
	}
	return 0;
}

/** Entry point for this command */
/* ace: `git push [remote [branch]]`: the current branch (or the one named)
 * to the branch of the same name on the remote; remote from
 * branch.<b>.remote, else "origin" (lg2 pushed master to origin only). */
int lg2_push(git_repository *repo, int argc, char **argv) {
	git_push_options options;
	git_remote_callbacks callbacks;
	git_remote* remote = NULL;
	git_reference *head = NULL;
	git_config *cfg = NULL;
	git_buf val = GIT_BUF_INIT;
	char remote_name[128] = "origin", branch[128], key[160], spec[300];
	char *refspec = spec;
	const git_strarray refspecs = {
		&refspec,
		1
	};

    /* Validate args */
	if (argc > 3 || (argc > 1 && argv[1][0] == '-')) {
		fprintf(stderr, "usage: git push [remote [branch]]\n");
		return 1;
	}

	if (argc > 2) {
		snprintf(branch, sizeof(branch), "%s", argv[2]);
	} else {
		check_lg2(git_repository_head(&head, repo), "push: cannot read HEAD", NULL);
		if (!git_reference_is_branch(head))
			fatal("push: HEAD is not on a branch", NULL);
		snprintf(branch, sizeof(branch), "%s", git_reference_shorthand(head));
		git_reference_free(head);
	}
	if (argc > 1) {
		snprintf(remote_name, sizeof(remote_name), "%s", argv[1]);
	} else if (git_repository_config_snapshot(&cfg, repo) == 0) {
		snprintf(key, sizeof(key), "branch.%s.remote", branch);
		if (git_config_get_string_buf(&val, cfg, key) == 0)
			snprintf(remote_name, sizeof(remote_name), "%s", val.ptr);
		git_buf_dispose(&val);
		git_config_free(cfg);
	}
	snprintf(spec, sizeof(spec), "refs/heads/%s:refs/heads/%s", branch, branch);

	if (git_remote_lookup(&remote, repo, remote_name) < 0)
		check_lg2(git_remote_create_anonymous(&remote, repo, remote_name),
			"Unable to lookup remote", remote_name);
	
	check_lg2(git_remote_init_callbacks(&callbacks, GIT_REMOTE_CALLBACKS_VERSION), "Error initializing remote callbacks", NULL);
	callbacks.credentials = cred_acquire_cb;
	callbacks.push_update_reference = push_update_cb;

	check_lg2(git_push_options_init(&options, GIT_PUSH_OPTIONS_VERSION ), "Error initializing push", NULL);
	options.callbacks = callbacks;

	check_lg2(git_remote_push(remote, &refspecs, &options), "Error pushing", NULL);

	printf("pushed %s to %s\n", branch, remote_name);
	git_remote_free(remote);
	return 0;
}
