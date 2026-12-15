/*
 * libgit2 "commit" example - shows how to create a git commit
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
 * This example demonstrates the libgit2 commit APIs to roughly
 * simulate `git commit` with the commit message argument.
 *
 * This does not have:
 *
 * - Robust error handling
 * - Most of the `git commit` options
 *
 * This does have:
 *
 * - Example of performing a git commit with a comment
 *
 */
/* ace: the commit's parents: HEAD, then the merge heads (pull.c). */
struct commit_parents {
	git_commit *list[8];
	size_t count;
	git_repository *repo;
};

static int add_merge_head(const git_oid *oid, void *payload)
{
	struct commit_parents *p = payload;

	if (p->count == sizeof(p->list) / sizeof(p->list[0]))
		return -1;
	return git_commit_lookup(&p->list[p->count++], p->repo, oid);
}

int lg2_commit(git_repository *repo, int argc, char **argv)
{
	struct commit_parents parents = { { NULL }, 0, repo };
	size_t i;
	const char *opt = argv[1];
	const char *comment = argv[2];
	int error;

	git_oid commit_oid,tree_oid;
	git_tree *tree;
	git_index *index;
	git_object *parent = NULL;
	git_reference *ref = NULL;
	git_signature *author_signature, *committer_signature;

	/* Validate args */
	if (argc < 3 || strcmp(opt, "-m") != 0) {
		fprintf(stderr, "usage: git commit -m <message>\n"); /* ace: stderr, exit 1 */
		return 1;
	}

	error = git_revparse_ext(&parent, &ref, repo, "HEAD");
	if (error == GIT_ENOTFOUND) {
		printf("HEAD not found. Creating first commit\n");
		error = 0;
	} else {
		/* ace: any other error stops here (lg2 went on and made a root commit). */
		check_lg2(error, "Could not read HEAD", NULL);
	}

	check_lg2(git_repository_index(&index, repo), "Could not open repository index", NULL);
	/* ace: an unfinished merge (pull's conflicts) must be fixed and added first. */
	if (git_index_has_conflicts(index))
		fatal("commit: unmerged files: fix the conflicts, then git add them", NULL);
	check_lg2(git_index_write_tree(&tree_oid, index), "Could not write tree", NULL);;
	check_lg2(git_index_write(index), "Could not write index", NULL);;

	check_lg2(git_tree_lookup(&tree, repo, &tree_oid), "Error looking up tree", NULL);

	check_lg2(git_signature_default_from_env(&author_signature, &committer_signature, repo),
			"Error creating signature", NULL);

	/* ace: after a merge (pull with conflicts) the commit also has MERGE_HEAD
	 * as a parent, and ends the merge state, as git commit does. */
	if (parent)
		parents.list[parents.count++] = (git_commit *)parent;
	if (git_repository_state(repo) == GIT_REPOSITORY_STATE_MERGE)
		check_lg2(git_repository_mergehead_foreach(repo, add_merge_head, &parents),
			"Could not read MERGE_HEAD", NULL);

	check_lg2(git_commit_create(
		&commit_oid,
		repo,
		"HEAD",
		author_signature,
		committer_signature,
		NULL,
		comment,
		tree,
		parents.count, (const git_commit **)parents.list), "Error creating commit", NULL);
	if (parents.count > 1)
		check_lg2(git_repository_state_cleanup(repo), "Could not end the merge", NULL);
	for (i = 1; i < parents.count; i++)
		git_commit_free(parents.list[i]);

	git_index_free(index);
	git_signature_free(author_signature);
	git_signature_free(committer_signature);
	git_tree_free(tree);
	git_object_free(parent);
	git_reference_free(ref);

	return error;
}
