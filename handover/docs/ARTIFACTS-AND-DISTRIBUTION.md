# Claude artifacts and distribution

## Pages

| Slug | Short URL | Title | Visibility | State |
|---|---|---|---|---|
| `1aaf014b-077e-40bf-a1bd-35e1daaa6667` | https://claude.ai/artifact/4J7QHC4bws9WQAGEYqiP8r | WhisperLive test build | **public** ("link fails for nobody") | Live version `1795954408-b2c3` (2026-11-29 12:13 UTC), serves build **c369346** |
| `2f2aaa97-2ecf-49df-9fee-5060f2bb45a3` | https://claude.ai/artifact/6pp5owNyKMLaxKGyhE7REJ | WhisperLive test build | owner-only | Stale (version `1795953104-329b`). The user was offered deletion and never answered. **Delete only if he asks.** |

The page source is `release/c369346/index.html` in this package (originally `/home/claude/release-page/index.html`, 17 KB), with screenshots in `release/c369346/shots/`.

## Assets on the public page (build c369346)

| Asset file | Blob path |
|---|---|
| `WhisperLive-avx2-win64-testbuild-c369346.zip` | `/_blob/9535ecd2e97bd31c1b2087e59dd2f7a0` |
| `WhisperLive-compat-win64-testbuild-c369346.zip` | `/_blob/4343b062b7cd754ad6e14ca60835bca8` |
| `WhisperLive-gpu-vulkan-win64-testbuild-c369346.zip` | `/_blob/3b458bbe18fc1a9f078a278f50e33c04` |

The page also still holds the unused `7354441` zips. The user was offered their removal; no answer.

## How it was done, and the traps

1. `publish_files` refuses `.zip`. Upload zips with `upload_asset`; the page references them through the declared capabilities.
2. The first page was created owner-only. Uploading public assets to it failed with **HTTP 422**. Publishing a new page that the user then made public worked. Visibility can't be changed from tools; the user does it in the UI.
3. When republishing a public artifact, pass `shared_live: "public"` (and `artifact_title`) or the call is rejected.
4. **The permission guard blocked the first public EXE upload.** It was not worked around. The user set tool approvals to manual and the retry succeeded. Respect that pattern.
5. The page declares the `downloads` / `assets` capabilities (`declare_capabilities`). **In the Claude mobile app, downloads fail** with "Downloads aren't available in this view". Fix applied: each row also shows a direct absolute `/_blob/<id>` link and a "Copy link" button, with the message "This view can't save files (the Claude mobile app usually can't). Use the direct link below, or open this page in a desktop browser."
6. Whether the direct links work on mobile was never confirmed by the user. On 2026-12-13 he asked for the build "served here in the chat", which suggests in-chat `SendUserFile` is the channel he prefers now. The three `0a06af2` zips were delivered that way.

## To publish 0a06af2 (or later) to the public page

1. `get_artifact` on the slug → current `version` + `read` mode (expect `public`).
2. `upload_asset` for each zip, with the artifact's `shared_live: "public"`.
3. Edit `index.html`: new hash, new blob paths, new SHA-256s, new notes (prefill, display dialog, PL/EN). Then `publish_files` or `publish_version` with `base_version` = current and `shared_live: "public"`.
4. Optionally remove the old assets (c369346, 7354441), but only with the user's OK. The live page links to them until replaced.

Before using any artifact tool, load its schema via ToolSearch and call `guide` once per session (server instruction).

## Alternatives the user has infrastructure for (ask first)

- **GitHub Releases** in org `pandruszkow-vibe`: durable and scriptable; needs a push of the repo.
- **S3 (Garage) connector** "Andruszkow.com Claude S3 bucket access": `write_object` + `presign_url` gives a direct download link.
