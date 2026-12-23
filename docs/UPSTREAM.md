# Tracking Codeberg upstream

This GitHub repository is a fork of [StillDeadcode/radiance on Codeberg](https://codeberg.org/StillDeadcode/radiance). The histories are shared (our `main` contains upstream's `fdf733d9` Radiance 2.13.0, `60883f88` Radiance 2.12.1, `45bdf760` Radiance 2.12.0, `127f1647` Radiance 2.11.0, `666dc202` Radiance 2.10.0 and `acd90986` Radiance 2.9.0 as ancestors), so upstream commits can be merged in at any time without losing our changes.

## Remotes

For a local clone, use `origin` for this GitHub repo and `upstream` for Codeberg:

```sh
git remote -v
# origin   https://github.com/pwnedbygary/radiance.git
# upstream https://codeberg.org/StillDeadcode/radiance.git
```

If your clone still has the old remotes, rename them once:

```sh
git remote rename origin upstream   # old origin was Codeberg
git remote rename github origin     # old github was this fork
git branch --set-upstream-to origin/main main
```

## Manual sync

```sh
scripts/upstream-sync.sh --check    # show new upstream commits without changing anything
scripts/upstream-sync.sh            # merge upstream/main into the current branch
```

The script fetches `upstream/main` and **merges** it into the current branch. Merging preserves our commits and history; nothing is rebased or force-pushed. If upstream conflicts with our changes, git leaves the conflicts in the working tree to resolve by hand, then:

```sh
git add <resolved files>
git commit
git push origin <branch>
```

## Automated sync (GitHub Actions)

`.github/workflows/upstream-sync.yml` runs weekly (Mondays 06:00 UTC) and can be started manually from the Actions tab (`workflow_dispatch`):

1. Fetches Codeberg `main`.
2. If upstream has new commits, merges them into a fresh `upstream-sync` branch off `origin/main`.
3. If the merge is clean, pushes `upstream-sync` and opens (or updates) a pull request against `main` for review and testing.
4. If the merge conflicts, aborts the merge locally in the runner, leaves `main` untouched, and opens (or updates) an issue titled **Upstream sync conflict** listing the conflicting files.

The workflow never pushes directly to `main`; merging the upstream-sync PR is always a deliberate step after reviewing and testing.

## Making our changes safely

- Work on feature branches and merge them into `main` via pull requests; avoid force-pushing or rebasing `main`, which would rewrite the shared history and make upstream merges harder.
- Keep our changes in separate, focused commits; when upstream changes overlap, resolve conflicts by keeping the fork's behaviour and adapting to upstream's new APIs.
- After merging upstream engine changes, rebuild the local image with `scripts/build-local-radiance.sh` (`radiance-local:<version>-ui`) and update `RADIANCE_IMAGE` in `/home/garyb/radiance-compose/.env`.
