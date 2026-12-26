# TRBot

A Geometry Dash macro recorder, player and editor for **Windows x64**. This alpha targets **Geometry Dash 2.2091** and **Geode 6.1.0**.

## Install and run

1. Close the game. If Geode is missing, run [`geode-installer-v6.1.0-win.exe`](https://github.com/geode-sdk/geode/releases/tag/v6.1.0).
2. Get `method110.trbot.geode` from the private build or [build it from source](docs/build.md). Copy the file to `Geometry Dash\geode\mods\`.
3. Start the game, enter a level and press **Right Alt** to open TRBot.
4. To record, click **Record**, play, then click **Save**. To replay, press **Ctrl + O** with the menu open, choose the matching `.txt` or `.slc` file and click **Play**.

**Video export only** — download [`ffmpeg-release-essentials.zip`](https://www.gyan.dev/ffmpeg/builds/), extract `bin\ffmpeg.exe` beside `GeometryDash.exe`, then use **Render → Start render** in normal mode. Export starts at frame zero.

## Feature status

| Feature | Available in this alpha | Limits |
| --- | --- | --- |
| Macros | TXT and Silicate SLC3 playback, editing and conversion | Recording and TXT export capture jumps only |
| Playback | P1/P2 re-recording, manual clicks, practice checkpoints, timeline seeking | Seeking backward may restart the level |
| Bookmarks | Click **+** beside **Pause** to save a snapshot. Click its marker to return. | Session only. After a level reload, **Seek** rebuilds the snapshot from the macro. |
| Editor | Live preview, frame offsets, CPS graph and timewarps | **Live** changes stay in memory until you save |
| Visuals | Hitboxes, trails and trajectory previews through pads, orbs, portals and Dual | Supports common movement and spawn triggers. Complex trigger chains and keyframes can diverge. |
| Render | MP4 with optional song audio | No Start Pos, practice mode or sound effects |

**Show trajectory** — green shows **Hold**, orange shows **Release**. Shared segments alternate colors. An upright hitbox marks the last safe physics tick. It hides when the player enters it.

**Experimental** — Show trajectory, Fast seeking and Scan offsets on retry. **Tools** is empty.

**Keys** — **V** toggles Frame Advance. **C** steps forward and **B** steps back. **F9** saves the current recording. During playback or export, **F9** stops it.

## TODO

- Fix inconsistent Backstep behavior.
- Test bookmark restores and music sync on long levels.
- Add left/right input recording.

[Build and tests](docs/build.md) · [Third-party notices](THIRD_PARTY.md)
