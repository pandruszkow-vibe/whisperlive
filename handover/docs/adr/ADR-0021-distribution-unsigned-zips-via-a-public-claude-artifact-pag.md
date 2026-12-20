# ADR-0021: Distribution: unsigned zips via a public Claude artifact page; assets via upload_asset

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
The user asked: "Prep an EXE build to test out. Publish as artifact." He then made the page public. The Claude artifact tooling has quirks (below).

## Decision
- One zip per variant: stripped EXE inside. Plus `SHA256SUMS.txt` and `TEST-BUILD-NOTES.txt`.
- Page: hand-built `index.html` (`/home/claude/release-page/index.html`), published to artifact slug `1aaf014b-077e-40bf-a1bd-35e1daaa6667` (`https://claude.ai/artifact/4J7QHC4bws9WQAGEYqiP8r`), which is **public**.
- Zips go up with `upload_asset`, because `publish_files` refuses `.zip`. Use `shared_live: "public"` when republishing a public artifact.
- The page declares the `downloads`/`assets` capabilities. Each row also has a direct `/_blob/<id>` link and a "Copy link" button, because the downloads capability fails in the mobile app view.
- In-chat delivery (`SendUserFile`) is the reliable fallback and was used on 2026-12-13.

## Consequences
+ The user can share one link.
- The page serves `c369346`, not HEAD.
- The old private page `2f2aaa97-…` (`6pp5owNyKMLaxKGyhE7REJ`) is stale; the user was offered its deletion, no answer.
- The public page also still stores the unused `7354441` zips; cleanup was offered, no answer.

## Alternatives considered
- GitHub Releases on `pandruszkow-vibe`: good alternative (signed URLs, durable); needs user consent to publish there.

## Evidence / verification
docs/ARTIFACTS-AND-DISTRIBUTION.md.

## Note, 2026-12-20
Test builds since 2026-12-13 went to the owner directly in chat; they are not on the public page, which is unchanged. A GitHub pre-release `testbuild-0a06af2` on `pandruszkow-vibe/whisperlive` now holds the 0a06af2 zips (the GitHub Releases alternative above, in limited use).
