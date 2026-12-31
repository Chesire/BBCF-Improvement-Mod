# Keeping up with upstream

This repository is a fork of `HaiKamDesu/BBCF-Improvement-Mod`. The **Sync upstream** workflow
(`.github/workflows/sync-upstream.yml`) checks it every Monday, and whenever you press
**Actions > Sync upstream > Run workflow**.

- **Nothing new:** it does nothing.
- **New commits that merge cleanly:** it pushes them to `chore/sync-upstream`, opens a PR and
  starts the build on that branch. The PR lists the commits, the files both sides changed, and
  web addresses that are new to the code. If a sync PR is already open, it adds to that one,
  keeping anything you pushed to the branch.
- **Conflicts:** nothing is pushed. The run fails, and its summary names the files. If the
  repository has Issues turned on, it also opens an issue.

`master` never changes until you merge the PR.

## Merging a sync PR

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
