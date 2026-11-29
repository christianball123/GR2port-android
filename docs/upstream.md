<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# Importing fixes from upstream

`origin` is the [Android fork](https://github.com/gabew100/GR2port). `upstream` is the [desktop GR2port project](https://github.com/junminlee2004/GR2port), which uses `main`. Keep the fork's `main` tracking `origin/main` and bring changes in on topic branches. The [port plan](../plan.md) records the starting revision.

## Set up a clone

Run the first line only if `git remote get-url upstream` reports no such remote. The last line initializes the dependency commits pinned by the current branch.

```sh
git remote add upstream https://github.com/junminlee2004/GR2port.git
git fetch --no-tags upstream main
git submodule update --init --recursive
```

Use CMake 3.30 or newer for the checked-in desktop presets. The Windows preset uses Ninja and `clang-cl`; prepare the Visual Studio build environment with the Windows SDK before running it. See the [desktop workflow](../.github/workflows/build.yml) for the compiler and system dependencies it uses. With those prerequisites in place:

```sh
cmake --preset x64-Clang-Release
cmake --build Build/x64-Clang-Release
```

## Import a specific fix

Start with a clean working tree and an up-to-date fork `main`. If the fix needs earlier commits, review and import them in dependency order. Replace `UPSTREAM_FIX_SHA` with the selected commit ID.

```sh
git fetch --no-tags upstream main
git switch main
git switch -c sync/upstream-fix
git log --right-only --cherry-pick --no-merges --oneline HEAD...upstream/main
git show UPSTREAM_FIX_SHA
git cherry-pick -x UPSTREAM_FIX_SHA
```

If there is a conflict, resolve the behavior on both platforms and preserve the `(cherry picked from commit …)` line in the commit message. Add it with the full source SHA if Git omitted it. Use `git cherry-pick --abort` to discard a pick in progress. Put Android follow-ups in separate commits where possible.

## Bring in a larger batch

From a clean, current fork `main`, use a merge so Git remembers the shared history. Review the changes and build before committing. Use `git merge --abort` to leave an in-progress merge.

```sh
git fetch --no-tags upstream main
git switch main
git switch -c sync/upstream-main
git log --left-right --oneline HEAD...upstream/main
git diff --stat HEAD...upstream/main
git merge --no-ff --no-commit upstream/main
```

For either kind of import, review `.gitmodules` and gitlink changes. If the import updates submodule URLs or pins, run `git submodule sync --recursive` followed by `git submodule update --init --recursive`. Review changes around shared entry points and Android platform guards. Run `git diff --check`, build the affected desktop target, and run the Android checks that exist for the affected code. For a staged merge, also run `git diff --cached --check` before `git commit`.

In the PR, record the upstream SHA or range, any conflict choices that affect behavior, and the checks run. Keep the merge commit when landing a full sync; squashing it loses upstream ancestry. Keep individual cherry-pick trailers when landing selected fixes so the next import can trace their source.
