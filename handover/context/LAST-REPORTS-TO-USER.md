# What the user was last told (verbatim)

Don't contradict these silently. If something here turns out wrong, say so explicitly.

---

## §1. Report after the c369346 release and page fix (2026-11-29, ~12:15, Opus 5.5)

> I've republished the public **WhisperLive test build** page with build `c369346`, adding a direct link and "Copy link" button under each download. Those don't depend on the `downloads` capability, which returns nothing in your view; most likely because you're in the Claude mobile app. I can't open the published page from here, so if the direct links fail too, open the page in a desktop browser.
>
> **What the app does (EXE contents unchanged by this republish):**
> - **One EXE, no installer:** about 3.5 MB, with whisper.cpp built in and no extra DLLs. You pick the model in an Open dialog; settings are kept in the registry.
> - **Three versions:** the standard one for most PCs (AVX2), one for very old CPUs (no AVX), and a GPU version (Vulkan). The GPU version still starts without a Vulkan driver and runs on the CPU; the status line says GPU or CPU.
> - **Input:** any microphone, or one channel of a multichannel interface (Dante, USB mixer), up to 64 channels. If a chosen channel isn't on the device, it says so instead of quietly mixing in the wrong source.
> - **Output for the desk:** white Candara Bold with a black outline. Background can be black (luma key or projector), chroma green #00B140, transparent (text only; hover over it to move or resize), or dark. Key backgrounds are always fully opaque, so the key stays clean.
>   - Lines shown: a 1–4 line roll-up or fill the window.
>   - Clean output hides the status line and level meter.
>   - "Final text only" hides the grey draft so the audience never sees rewrites.
>   - "Snap to bottom of this monitor" fits it to a projector.
> - **Text timing:** grey draft text about every 0.6 s. It becomes final at a pause of 0.8 s or more, or at segment boundaries after 8 s. A pause of 2 s or more starts a new paragraph. Translation to English is optional.
> - **Safe during a show:**
>   - Loading a bad model keeps the old one running, with a 60 s warning in the status line.
>   - A disconnected or stalled device is retried every 5 s, and the system default mic is followed when Windows changes it.
>   - If the model can't keep up, it skips audio rather than running minutes late, and shows "!! TOO SLOW".
>   - Unplugging the projector brings the window back on screen.
>   - Esc no longer hides the window, a tray left-click only shows it, and there are no unprompted dialogs once a model is loaded.
> - **Filters:** Whisper's stock fake lines ("Thank you", "Thanks for watching", the Amara credits) are dropped only when the audio under them is quiet. Repeated-word and repeated-character loops (like "7.1-1-1-1…") are cut down to one.
>
> **Two decisions based on testing:**
> - **Feeding previous text back to Whisper is now off by default.** Across 24 test runs it didn't cause the loops (they happen either way), but it once dropped the start of a sentence, and that only happened with it on. The sample is small; it's a menu toggle if you want it back.
> - **Set the language explicitly.** With the small model, auto-detect called Polish German, Korean and Cyrillic in different runs. One run produced junk and another produced nothing; with Polish set, the same audio came through intact. I also tried letting Whisper retry bad passages: it tripled the processing time and the slow-down guard dropped a whole sentence, so I removed it again.
>
> **Tested only under Wine on Linux, never on real Windows.** That covered the window and menus, real Windows audio capture via a fake PulseAudio mic, channel selection, the GPU version on a software Vulkan driver, and synthetic Polish, German and English speech. Still unchecked:
> - Real Candara (Wine substituted another font).
> - Windows tray clicks.
> - Your actual interfaces and Dante.
> - GPU detection on a real card.
> - A projector at a different display scale.
> - SmartScreen: the EXEs are unsigned, so choose More info → Run anyway.
> - The Visual Studio (MSVC) build, which has never been compiled.
>
> Speed figures are from a contended 2-core sandbox, so expect real hardware to be much faster.
>
> **Housekeeping:**
> - The first page (`6pp5owNyKMLaxKGyhE7REJ`) is private and out of date, and the public page still stores the unused zips from build `7354441`. I'll delete either if you want.
> - Your git rule (no Co-Authored-By lines) overrides the harness's attribution reminder. Two Sonnet subagents added those lines anyway, so I rewrote the local history to remove them. That's why the commit hashes earlier in this chat don't match the final ones.
> - My permission guard blocked two things: running the downloaded Audacity AppImage (early, on the abandoned Audacity add-on) and the first public upload. I didn't work around either; the upload went through after you switched approvals to manual.
>
> The source is attached as `whisperlive-src-c369346.zip` (C++ code, build files for all three versions, the Wine test script, README with an AV-desk setup guide, screenshots).

(Annotation: "With the small model, auto-detect called Polish German, Korean and Cyrillic". The preserved runs in `smoke/out` used *tiny* (multilingual). "small model" there probably meant "small models" in general. Treat the Korean/Cyrillic cases as reported from runs whose logs were not kept.)

---

## §2. Report after 0a06af2 (2026-11-29, ~12:58, Sonnet 5.5)

> All three changes are in and committed as `0a06af2`. I tested them under Wine only, not on real Windows. The public download page still serves the old build `c369346` because I haven't uploaded the new zips. The three new EXEs (AVX2, compat, Vulkan) built and are zipped locally with SHA-256 sums, but I didn't send them. Say the word and I'll upload them and republish the page.
>
> **Prefill**
> - **Settings:** Right-click menu → "Prefill (initial prompt)…" opens a dialog with two text boxes, one for English and one for Polish. It's saved in the registry and checked in the menu when set.
> - **Use:** Whisper gets the text as its initial prompt before every decode in that language. It's meant for names, jargon and spelling. The cap is about 400 characters, and line breaks become spaces.
> - **Context toggle:** "Use previous text as context" is still there and is appended after the prefill.
> - **Test:** A Polish prefill with "Łodzi, Wrocławiu" made the Polish test clip come out as "mieszkam w Łodzi…", so it does steer the output.
> - **Risk:** Small models sometimes echo the prefill when the audio is quiet. I haven't measured how often. Keep the text to real vocabulary.
>
> **Output display**
> - **Settings:** Display → "Font, colours, outline, alignment…" lets you set: font (any installed TrueType font, default Candara) and size; bold; final-text colour, draft colour and outline colour; outline width (% of line height); left, centre or right alignment; extra line gap.
> - **Preview:** Apply shows the change live on the caption window. Cancel restores the old look.
> - **Text layout:** I replaced the Windows text-drawing call with my own line-wrapping. That was needed so centred and right-aligned text keeps the white-final / grey-draft split on the same line. Word wrap may differ slightly from before, and I haven't compared them side by side.
>
> **Languages**
> - **Menu:** The language menu is now just Auto, English and Polish. Any other language saved in the registry is treated as Auto.
> - **Auto mode:** It now chooses between exactly Polish and English, so it can no longer return German or Korean.
> - **Auto-detect test results:** With the tiny model, two of the three test clips were detected correctly. The short synthetic Polish clip was called English and produced a made-up "Welcome to www.milvam.com". With Polish set explicitly, that same clip came out as plausible Polish. Set the language explicitly when you know it.
> - **Related bug fix:** The language-detection vote was being reset on every pass because of a missing brace.
>
> **Not checked**
> - **Wine limits:** Candara is substituted by another font under Wine. All the real-Windows items from last time (tray clicks, real audio interfaces, GPU detection) are still unchecked.
> - **Colour picker:** I never clicked through it.
> - **Prefill dialog text:** The intro text was clipped in the first screenshot, so I enlarged it. The sent screenshots are the pre-fix dialogs, and I looked at the re-shot version only briefly.
> - **MSVC:** The MSVC build still hasn't been compiled.
>
> **Commit hygiene:** The commit body starts with "🖥️ " and has no Co-Authored-By line, overriding the reminder that asked for one.
>
> The README now documents the prefill, the display options and the new registry keys. Screenshots and the source zip are attached.

(Annotation: "The sent screenshots are the pre-fix dialogs". Actually `prefill_dialog2.png`, the re-shot one, *was* among the three sent. The display dialog shot and `live_pl_auto.png` were the others. Minor inaccuracy in that report.)

---

## §3. 2026-12-13 (Opus 5.5)

- The three `0a06af2` zips were sent in chat in response to "Also give me a build binary and serve it here in the chat."
- This handover package was delivered as a single ZIP.
