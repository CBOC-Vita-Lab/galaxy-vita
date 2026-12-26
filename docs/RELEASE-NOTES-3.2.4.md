# Super Mario Galaxy for PS Vita — 3.2.4 Release Notes

> **The picture and sound faults from #56, and saves that no longer freeze the game.**

Install `Galaxy-Vita.vpk` over any 2.x or 3.x install. Your saves, settings and `hdtex.pack` stay as they are, and multiplayer works with 3.0–3.2.3 (build id `3.0.0`, protocol 5).

## Picture and sound fixes

- **Lamps, windows and castle lights glow softly again (#56).** In Performance mode their glow was drawn as bright square plates. It is round and soft now. In Quality mode we fixed a cause of small lights blinking while you walk. We tested the Quality part on a computer only.
- **Mario's eyes no longer turn white when you switch to the first-person view (#56).** The original game does this too; we now hide the eyelid that caused it. See-through players in multiplayer (Star Race ghosts) get the same fix. We have not looked at this one on a PS Vita yet, so please tell us how it looks for you.
- **Flower beds stay in view (#56).** In Performance mode far flower and bush beds used to vanish. Now the eight nearest far beds stay in view. They are drawn in a simpler way and do not sway until you come closer.
- **The Bowser emblem on the "life lost" screen is whole again (#56).** Its right half was a smeared band.
- **Damaged pictures in the bottom left corner (#56).** On light, still screens (the opening letter, the galaxy map) the game could start drawing into a picture that was still on the display. It now waits. We could measure this on a PS Vita, but we have not seen the reported fault ourselves, so please tell us if it is gone for you.
- **Pictures from the previous save (#56).** After loading another save, an old picture could flash up in water, haze and scene changes. We found and fixed two ways this could happen, but could not reproduce the report itself.
- **The jingle when you leave a dome (#56).** On our PS Vita a piece of the sound was late both times we left a dome with the old setting. The game now keeps more sound ready while it loads: three exits, none late.

The crystals with something inside look the way they do in the original game, as far as its code and pictures of it show, so we left them alone.

## Reliability

- **Saving no longer freezes the game.** If the memory card is not back yet after sleep or the PS button, the save is tried again for up to 20 seconds. If it still fails, you see the message and can keep playing. Before, the game froze or closed.
- **A movie that cannot be read is tried again** instead of standing still for good. If it still fails, the game goes on without it. We tested the save and movie changes on a computer with made-up card faults, not with a real one.
- **Several values that were never set are set now**, in the same family as the Star Ball bug: Mario next to walls and pipes, a bunny in the air, moving ground, and the Ball Beamer's shadow.
- **The graphics timer recovers.** On stock consoles the timer behind the automatic quality control could stop for the rest of a session.
- **Multiplayer:** the names of games already running nearby (Same Wi-Fi and Nearby) go through the same word filter as all other names.

## Speed

On a PS Vita at 500 MHz with four cores, average pictures a second (three runs of 3.2.3, one run of the final 3.2.4):

| Galaxy | 3.2.3 | 3.2.4 |
|---|---|---|
| Honeyhive | 52.5 (52.5, 52.3, 52.6) | 52.7 |
| Beach Bowl | 45.1 (48.0, 46.5, 40.8) | 46.7 |
| Comet Observatory | 56.2 (55.8, 56.7, 56.1) | 56.0 |
| Freezeflame | 57.9 (57.9, 57.9, 58.1) | 58.1 |
| Good Egg | 59.2 (59.1, 59.7, 58.8) | 58.8 |

That is the same speed: runs differ by about this much.

With stock clocks and three cores (set by a test switch on the same Vita; three runs of 3.2.3, one run of the final 3.2.4):

| Galaxy | 3.2.3 | 3.2.4 |
|---|---|---|
| Honeyhive | 49.4 (49.6, 49.3, 49.3) | 49.3 |
| Beach Bowl | 39.3 (37.8, 39.9, 40.0) | 44.6 |
| Comet Observatory | 51.6 (51.5, 51.7, 51.6) | 51.0 |
| Freezeflame | 57.1 (57.0, 57.0, 57.3) | 57.0 |
| Good Egg | 58.2 (57.8, 58.2, 58.6) | 57.8 |

Beach Bowl was also at 44.5 and 44.8 in two runs of an earlier 3.2.4 test build. The game goes back to 60 there where 3.2.3 stayed at 30. The other galaxies run at the same speed.

**A correction.** Our 3.2.3 notes said Beach Bowl went from 37.57 to 46.04 fps on a stock Vita. The graphics timer had failed during that run, so the figure cannot be relied on. We have withdrawn it.

## Tested

On one PS Vita, with the final build: a tour of five galaxies in Performance mode at 500 MHz, one with stock clocks and three cores, one in Quality mode, standing still at the start of Honeyhive, and a Safe Mode start. An earlier 3.2.4 test build made eight more runs. The switch between two saves, leaving a dome and the galaxy map were tested on earlier 3.2.4 test builds. No crash and no changed save in any of them.

**Not tested:** sleep and wake on the console and a game between two consoles.

## Unchanged

- The 5,651 compiled shaders (`8ab5b3ee`), saves, settings, `hdtex.pack` and the multiplayer version are the same as in 3.2–3.2.3.
- Engineering details: [TECHNICAL.md](TECHNICAL.md#version-324-changes).
