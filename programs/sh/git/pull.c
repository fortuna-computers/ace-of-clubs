/* ace: `git pull [remote [branch]]` (task 14.24d), not one of libgit2's
 * examples: fetch, then merge the fetched branch into the current one, with
 * the same libgit2 calls as merge.c. Up to date, fast-forward, or a real
 * merge: a merge commit when it is clean, conflict markers and exit 1 when it
 * is not (the user fixes them, then `git add` and `git commit`). */

#include "common.h"
#include <git2/sys/errors.h>

/* What the pull merges: the remote's name and URL, and the branch on it. */
struct pull_target {
	const char *branch;     /* short name on the remote, e.g. "master" */
	char url[512];          /* without user and password: it goes into messages */
	char merge_ref[256];    /* "refs/heads/<branch>" */
	git_oid oid;            /* the fetched commit */
	int found;
};

static int find_fetched(const char *ref_name, const char *remote_url,
			const git_oid *oid, unsigned int is_merge, void *payload)
{
	struct pull_target *t = payload;
	(void)remote_url;
	(void)is_merge;

	if (strcmp(ref_name, t->merge_ref) == 0) {
		git_oid_cpy(&t->oid, oid);
		t->found = 1;
		return 1; /* stop the walk */
	}
	return 0;
}

/* The branch HEAD names, as "master"; NULL (message printed) when HEAD is
 * detached. The reference is returned for the caller to free. */
static const char *current_branch(git_reference **head, git_repository *repo)
{
	int err = git_repository_head(head, repo);

	if (err == GIT_EUNBORNBRANCH) {
		/* An empty repository: HEAD names a branch with no commit yet. */
		git_reference *h;
		const char *name;
		if (git_reference_lookup(&h, repo, "HEAD") < 0)
			return NULL;
		name = git_reference_symbolic_target(h);
		*head = h;
		return name && !strncmp(name, "refs/heads/", 11) ? name + 11 : NULL;
	}
	if (err < 0) {
		check_lg2(err, "pull: cannot read HEAD", NULL);
		return NULL;
	}
	if (!git_reference_is_branch(*head)) {
		fprintf(stderr, "pull: HEAD is not on a branch\n");
		return NULL;
	}
	return git_reference_shorthand(*head);
}

/* The upstream of the current branch from the config (branch.<b>.remote
 * and branch.<b>.merge); "origin" and the same branch name when unset. */
static void upstream_of(git_repository *repo, const char *branch,
			char *remote, size_t remote_size,
			char *merge, size_t merge_size)
{
	git_config *cfg = NULL;
	git_buf val = GIT_BUF_INIT;
	char key[160];

	snprintf(remote, remote_size, "origin");
	snprintf(merge, merge_size, "refs/heads/%s", branch);
	if (git_repository_config_snapshot(&cfg, repo) < 0) {
		git_error_clear();
		return;
	}
	snprintf(key, sizeof(key), "branch.%s.remote", branch);
	if (git_config_get_string_buf(&val, cfg, key) == 0)
		snprintf(remote, remote_size, "%s", val.ptr);
	git_buf_dispose(&val);
	snprintf(key, sizeof(key), "branch.%s.merge", branch);
	if (git_config_get_string_buf(&val, cfg, key) == 0)
		snprintf(merge, merge_size, "%s", val.ptr);
	git_buf_dispose(&val);
	git_error_clear();
	git_config_free(cfg);
}

static int fast_forward(git_repository *repo, git_reference *head,
			const git_oid *oid, int unborn)
{
	git_checkout_options co = GIT_CHECKOUT_OPTIONS_INIT;
	git_object *target = NULL;
	git_reference *moved = NULL;
	int err;

	if ((err = git_object_lookup(&target, repo, oid, GIT_OBJECT_COMMIT)) < 0)
		return err;
	/* SAFE: refuse to overwrite local changes; libgit2 names the file. */
	co.checkout_strategy = GIT_CHECKOUT_SAFE;
	if ((err = git_checkout_tree(repo, target, &co)) < 0)
		goto out;
	if (unborn)
		err = git_reference_create(&moved, repo,
			git_reference_symbolic_target(head), oid, 0, "pull: fast-forward");
	else
		err = git_reference_set_target(&moved, head, oid, "pull: fast-forward");
out:
	git_reference_free(moved);
	git_object_free(target);
	return err;
}

static void print_conflicts(git_index *index)
{
	git_index_conflict_iterator *it;
	const git_index_entry *anc, *ours, *theirs;

	if (git_index_conflict_iterator_new(&it, index) < 0)
		return;
	while (git_index_conflict_next(&anc, &ours, &theirs, it) == 0) {
		const char *path = ours ? ours->path : theirs ? theirs->path : anc->path;
		printf("CONFLICT: %s\n", path);
	}
	git_index_conflict_iterator_free(it);
}

static int merge_commit(git_repository *repo, git_reference *head,
			const git_oid *theirs_oid, const char *msg)
{
	git_signature *author = NULL, *committer = NULL;
	git_commit *parents[2] = { NULL, NULL };
	git_index *index = NULL;
	git_tree *tree = NULL;
	git_oid tree_oid, commit_oid;
	int err;

	if ((err = git_repository_index(&index, repo)) < 0 ||
	    (err = git_index_write_tree(&tree_oid, index)) < 0 ||
	    (err = git_tree_lookup(&tree, repo, &tree_oid)) < 0 ||
	    (err = git_signature_default_from_env(&author, &committer, repo)) < 0 ||
	    (err = git_reference_peel((git_object **)&parents[0], head, GIT_OBJECT_COMMIT)) < 0 ||
	    (err = git_commit_lookup(&parents[1], repo, theirs_oid)) < 0)
		goto out;
	err = git_commit_create(&commit_oid, repo, git_reference_name(head),
		author, committer, NULL, msg, tree, 2, (const git_commit **)parents);
	if (err == 0)
		err = git_repository_state_cleanup(repo);
out:
	git_commit_free(parents[0]);
	git_commit_free(parents[1]);
	git_tree_free(tree);
	git_index_free(index);
	git_signature_free(author);
	git_signature_free(committer);
	return err;
}

int lg2_pull(git_repository *repo, int argc, char **argv)
{
	git_reference *head = NULL;
	git_remote *remote = NULL;
	git_annotated_commit *theirs = NULL;
	git_fetch_options fetch_opts = GIT_FETCH_OPTIONS_INIT;
	git_merge_analysis_t analysis;
	git_merge_preference_t preference;
	struct pull_target t = { 0 };
	char remote_name[128], merge[256], msg[512];
	const char *branch;
	int err;

	if (argc > 3 || (argc > 1 && argv[1][0] == '-')) {
		fprintf(stderr, "usage: git pull [remote [branch]]\n");
		return 1;
	}
	if (git_repository_is_bare(repo)) {
		fprintf(stderr, "pull: cannot pull into a bare repository\n");
		return 1;
	}
	if (git_repository_state(repo) != GIT_REPOSITORY_STATE_NONE) {
		fprintf(stderr, "pull: a merge is in progress: fix the conflicts, "
			"then git add and git commit\n");
		return 1;
	}
	if (!(branch = current_branch(&head, repo))) {
		git_reference_free(head);
		return 1;
	}

	upstream_of(repo, branch, remote_name, sizeof(remote_name), merge, sizeof(merge));
	if (argc > 1)
		snprintf(remote_name, sizeof(remote_name), "%s", argv[1]);
	if (argc > 2)
		snprintf(merge, sizeof(merge), "refs/heads/%s", argv[2]);
	snprintf(t.merge_ref, sizeof(t.merge_ref), "%s", merge);
	t.branch = !strncmp(merge, "refs/heads/", 11) ? merge + 11 : merge;

	/* A configured remote's name, or a URL. */
	if (git_remote_lookup(&remote, repo, remote_name) < 0 &&
	    (err = git_remote_create_anonymous(&remote, repo, remote_name)) < 0)
		goto out;
	url_without_userinfo(t.url, sizeof(t.url), git_remote_url(remote));

	fetch_opts.callbacks.credentials = cred_acquire_cb;
	if ((err = git_remote_fetch(remote, NULL, &fetch_opts, "pull")) < 0)
		goto out;
	if ((err = git_repository_fetchhead_foreach(repo, find_fetched, &t)) < 0 &&
	    err != GIT_EUSER)
		goto out;
	if (!t.found) {
		fprintf(stderr, "pull: no branch '%s' on %s\n", t.branch, t.url);
		err = 1;
		goto out;
	}
	if ((err = git_annotated_commit_from_fetchhead(&theirs, repo,
			t.branch, t.url, &t.oid)) < 0)
		goto out;

	if ((err = git_merge_analysis(&analysis, &preference, repo,
			(const git_annotated_commit **)&theirs, 1)) < 0)
		goto out;

	if (analysis & GIT_MERGE_ANALYSIS_UP_TO_DATE) {
		printf("Already up to date.\n");
	} else if (analysis & (GIT_MERGE_ANALYSIS_UNBORN | GIT_MERGE_ANALYSIS_FASTFORWARD)) {
		if ((err = fast_forward(repo, head, &t.oid,
				!!(analysis & GIT_MERGE_ANALYSIS_UNBORN))) < 0)
			goto out;
		printf("Fast-forward to %.10s\n", git_oid_tostr_s(&t.oid));
	} else {
		git_merge_options merge_opts = GIT_MERGE_OPTIONS_INIT;
		git_checkout_options co = GIT_CHECKOUT_OPTIONS_INIT;
		git_index *index;
		int conflicts;

		/* SAFE: a local change the merge would touch stops it, untouched. */
		co.checkout_strategy = GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS;
		if ((err = git_merge(repo, (const git_annotated_commit **)&theirs, 1,
				&merge_opts, &co)) < 0)
			goto out;
		if ((err = git_repository_index(&index, repo)) < 0)
			goto out;
		conflicts = git_index_has_conflicts(index);
		if (conflicts)
			print_conflicts(index);
		git_index_free(index);
		if (conflicts) {
			fprintf(stderr, "pull: merge conflicts: fix them, then git add and git commit\n");
			err = 1;
			goto out;
		}
		snprintf(msg, sizeof(msg), "Merge branch '%s' of %s\n", t.branch, t.url);
		if ((err = merge_commit(repo, head, &t.oid, msg)) < 0)
			goto out;
		printf("Merge made\n");
	}
	err = 0;

out:
	if (err < 0) {
		const git_error *e = git_error_last();
		fprintf(stderr, "pull: %s\n", e && e->message ? e->message : "failed");
		git_error_clear(); /* already printed: lg2.c must not print it again */
		err = 1;
	}
	git_annotated_commit_free(theirs);
	git_remote_free(remote);
	git_reference_free(head);
	return err;
}
