# Keeping up with upstream

This repository is a fork of `HaiKamDesu/BBCF-Improvement-Mod`. The **Sync upstream** workflow
(`.github/workflows/sync-upstream.yml`) checks it every Monday, and whenever you press
**Actions > Sync upstream > Run workflow**.

- **Nothing new:** it does nothing.
- **New commits that merge cleanly:** it pushes them to `chore/sync-upstream` and opens a PR.
  The PR lists the commits, changed build files, the files both sides changed, and web
  addresses that are new to the code. If a sync PR is already open, it adds to that one,
  keeping anything you pushed to the branch.
- **Conflicts:** nothing is pushed. The run fails, and its summary names the files. If the
  repository has Issues turned on, it also opens an issue.

`master` never changes until you merge the PR.

## Building a sync PR

A build runs scripts that come with the code (`tools/*.ps1`, commands in the `.vcxproj`), so
nothing builds on `chore/sync-upstream` by itself, not even after a push made by hand. Look
through the changes first, then use **Actions > Build > Run workflow** and pick that branch.
Pushing more commits does not build them either: look at what is new and start it again.

The build has a read-only token and a throwaway machine. What it produces is a DLL that runs on
your own PC, so that is the part worth being careful about.

## Merging a sync PR

Merging builds `master` automatically, so only merge what you would be happy to build.

Use **Create a merge commit**. Squash and rebase drop the link to upstream's history, so the
next sync would bring the same commits, and the same conflicts, back.

## Setup

- **Settings > Actions > General > Workflow permissions:** tick **Allow GitHub Actions to
  create and approve pull requests**. Without it the branch is pushed but the PR is not opened.
- GitHub turns scheduled workflows off after 60 days without activity in a public repository.
  Turn it back on from the workflow's page in the Actions tab.

## Resolving conflicts by hand

```bash
git remote add upstream https://github.com/HaiKamDesu/BBCF-Improvement-Mod.git   # once
git fetch origin && git fetch upstream
git checkout -B chore/sync-upstream origin/master
git merge upstream/master        # fix the files, then: git add <files> && git commit
git push -u origin chore/sync-upstream
```

If the branch already holds a sync that is not merged yet, start from it instead:
`git checkout -B chore/sync-upstream origin/chore/sync-upstream`.
