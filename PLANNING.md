# Private planning checkout

Public clones build and verify as usual. OpenGSD uses an optional private GitHub
checkout at `.planning/`. The public tree records the mount path through the
setup script and ignore rule. The private URL and revision stay in the nested
checkout. Public branches and tags can advance independently of planning.

## Setup and daily use

From the public project root, authenticate `gh` with an account that has access
to the private repository. Get its name from a maintainer.

```sh
sh tools/planning mount OWNER/REPO
sh tools/planning status
```

Run OpenGSD from the project root so it sees the public source and mounted
planning state. Keep `commit_docs: false` in the private OpenGSD config. Its
automatic documentation commits skip the outer checkout. At a planning
checkpoint or before switching machines, run `sh tools/planning sync` to commit
and push the private checkout in one step. An optional argument sets the private
commit message. Run `sh tools/planning pull` before starting on another clone.
Pull requires a fast-forward. If sync is rejected because the branch advanced,
the local commit is preserved for you to reconcile inside `.planning/`.

Each clone or worktree has its own optional checkout. For scanners,
prefer `git ls-files` or a fresh public checkout. Default ignore-aware search in
the outer checkout skips planning. Search tracked planning with
`git -C .planning grep -n PATTERN`. Any scanner that walks the working directory
directly should exclude `.planning/`, `.local/`, `.gsd/` and `build/`.
OpenGSD checks that read planning history through the outer Git repository
find none. Use `git -C .planning log` for planning history. Mount planning
separately in any new execution worktree.

## Public boundary

Use ignored `.local/` or an external directory for owner libraries, inventories,
machine-specific configuration, logs and private results. Reserve tracked
public paths for source, tests, documentation and intentionally published
evidence. The public check rejects staged files or gitlinks at the private
paths, including force-added entries, and absolute home directory paths in any
tracked file. With `--history` it also rejects any commit reachable from `HEAD`
that held a private path, and needs a full-depth clone. It depends on review
for sensitive content copied into other files.

CI checks the public tree and runs the portable gate with no planning
credentials, and checks history too. The full local gate stays available on the
supported macOS host. You can enable the same check at commit and push
time with `git config --local core.hooksPath .githooks`; the pre-push hook
checks the history of the checked-out branch. If you already use custom hooks,
call `sh tools/check-public-tree` from your existing pre-commit hook and
`sh tools/check-public-tree --history` from your pre-push hook.

A GNU C `-Werror` warning leg is available but opt-in. Set `JW_VERIFY_GCC=1`
before pushing, and the pre-push hook runs it after the history check; or run
`cmake -P cmake/VerifyGcc.cmake` directly. It is not part of the canonical gate
and adds no job, cache, container or dependency. On a host without GNU GCC it
prints `JW_GCC: skipped (no GNU C compiler)` and exits 0; set
`JW_GCC_MUST_RUN=ON` to make that a failure. The hosted portable leg remains
the required GCC `-Werror` surface.
