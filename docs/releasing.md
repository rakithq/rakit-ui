# Releasing

A release puts the code of `develop` on `main` with a tag `vX.Y.Z`. What
each part of the version promises is in
[ADR 0013](adr/0013-semantic-versioning.md). The steps below use version
0.2.0 as an example.

## Before the release

- All pull requests for the release are merged into `develop`, and CI on
  `develop` is green.
- Find the version (ADR 0013, point 4). Before 1.0, a breaking change or a
  new feature since the last tag needs a new minor version. When there are
  only fixes, use a new patch version. The changelog script shows the
  breaking changes, features and fixes since the last tag:

  ```sh
  sh scripts/changelog.sh 0.2.0
  ```

## Steps

1. Make the release branch from `develop`:

   ```sh
   git fetch origin
   git switch -c release/0.2.0 origin/develop
   ```

2. Make sure that `RKUI_VERSION_MAJOR`, `RKUI_VERSION_MINOR` and
   `RKUI_VERSION_PATCH` in `include/rakit_ui.h` give the version of the
   release. A pull request with a planned break sets them already (ADR 0013,
   point 6). If not, change them on the release branch.
   The video of the web demo (`web/src/demo.mp4`) also shows a version. Make it
   again when the page looks different from the video
   ([web/README.md](../web/README.md#build)).
3. Add the section of the release to `CHANGELOG.md`, then read it and edit
   the text if necessary:

   ```sh
   sh scripts/changelog.sh --write 0.2.0
   ```

4. Commit with the subject `chore(release): 0.2.0`, push the branch, and
   open a pull request into `main`. Merge it with a merge commit, not with a
   squash.
5. Tag the merge commit on `main` and push the tag. Only an organization
   admin can push a `v*` tag.

   ```sh
   git fetch origin
   git tag -a v0.2.0 -m "Rakit UI 0.2.0" origin/main
   git push origin v0.2.0
   ```

6. Make a GitHub release from the tag, with the section of `CHANGELOG.md` as
   its text. This also starts the workflow "Web demo page", which publishes the
   [web demo](../web/README.md) with the code of the tag. If the workflow fails,
   run it again, or start it by hand from `main`.
7. Open <https://rakithq.github.io/rakit-ui/> after the workflow. Make sure that
   the page shows the new version, that the three examples draw, and that a
   change of the CSS shows in the drawing. A browser can keep the old page for 10
   minutes.
8. Merge `main` back into `develop` with a pull request and a merge commit.
   GitHub deletes the release branch after the merge into `main`, so push it
   again at the merge commit first:

   ```sh
   git push origin origin/main:refs/heads/release/0.2.0
   ```

   Do not use a squash merge for this pull request. The changelog script
   finds the last tag only when `develop` contains it. When `develop` does
   not contain a version tag, the script stops with an error.

## Fix releases

A fix for a release that cannot wait for `develop` goes on a branch
`hotfix/0.2.1` from `main`. Do steps 2 to 8 with that branch in place of the
release branch.
