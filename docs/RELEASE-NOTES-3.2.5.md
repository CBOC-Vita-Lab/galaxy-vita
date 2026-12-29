# Super Mario Galaxy for PS Vita — 3.2.5 Release Notes

> **Water that keeps up with the camera, much smoother swimming at Beach Bowl, no more white glare in Good Egg's glass capsule, and more faults from #56 fixed.**

Install `Galaxy-Vita.vpk` over any 2.x or 3.x install. Your saves, settings and `hdtex.pack` stay as they are, and multiplayer works with 3.0–3.2.4 (build id `3.0.0`, protocol 5).

## Water

- **The water no longer trails behind the camera (#60).** In Performance mode at Beach Bowl and Sea Slide, what you saw in and under the water was one picture old, so it seemed to lag when you turned. Everything now moves together.
- **Swimming at Beach Bowl is much smoother.** With the camera under water it runs at 53 to 60 pictures a second instead of 34.
- **Freezeflame's cold water (#61)** takes less work for the graphics chip, and the first dive no longer has to prepare its picture. On our PS Vita it stays at 58 to 60. We could not reproduce the heavy slowdown and freezing from the report, so please tell us if you still see it, and attach `ux0:data/smg/log.txt`.

Swimming at Beach Bowl on a PS Vita (Performance mode, 500 MHz), pictures a second:

| Camera | 3.2.4 | 3.2.5 |
|---|---|---|
| Under water | 34 | 53 to 60 |
| At the surface | 33 | 31 to 36 |

At the surface, the busiest stretch still settles at an even 30.

## Picture

- **No more white glare inside the glass capsule of Good Egg's second star (#43).** In Performance mode the big reflection on the glass sat right in front of the camera. It is back in its place, and so are similar highlights on other glass, ice and crystal. Quality mode never had this fault.
- **The black line down Rosalina's dress is gone (#56).** Her model for middle distances has a slit in the front of the dress. It is drawn closed now.
- **No more smeared colours when you switch to the first-person view.** The zoom effect stretched one line of the picture over the whole screen.
- **The light behind Rosalina at the Gateway tower** no longer goes out when she moves to the edge of the screen (#56). We have not seen this one on a PS Vita yet.
- **Damaged corner on light screens (#56).** We found one more way in which the game could draw into a picture that was still on the display, and closed it.
- **Some repeating textures** ended in a smeared stripe. They repeat correctly now.

## Reliability

- **"Game files not found" now tells you why (#59).** The game uses the first complete copy on any memory card, and says which file is missing, cut short or damaged. If the card stops answering, you see the name of the file instead of a loading screen that never ends.
- **Files are replaced more safely.** On the PS Vita, replacing a file deletes the old one first. If the card failed at that moment twice in a row, both the old and the new save could be lost. The old file now stays until the new one is there.
- **A short hiccup of the buttons or the stick (#36)** is bridged for a moment and no longer pauses the game.
- **Sound:** the sound output opens again cleanly after a pause, the star selection keeps more sound ready while it loads, and Lumas are heard when they take a Star Bit.
- **After the PS button (reported on Reddit).** We looked for a reason why the game could start over when you come back from the LiveArea, and found none in the game. The log now says how long the game was paused and how the last run ended, so please attach it if this happens to you.

## Speed

On a PS Vita at 500 MHz with four cores, average pictures a second (one tour each, the final builds):

| Galaxy | 3.2.4 | 3.2.5 |
|---|---|---|
| Honeyhive | 52.7 | 52.6 |
| Beach Bowl | 46.7 | 45.9 |
| Comet Observatory | 56.0 | 56.2 |
| Freezeflame | 58.1 | 59.4 |
| Good Egg | 58.8 | 59.1 |

The tour stays out of the water. That is the same speed: runs differ by about this much, and Beach Bowl by more (40.5 and 45.9 in two tours of 3.2.5, 40.8 to 48.0 in earlier versions, depending on when the game goes back from 30 to 60). In six more runs at Beach Bowl, 3.2.5 averaged 50.9 with this version's new steps on and 49.4 with them off.

With stock clocks and three cores (set by a test switch on the same Vita; one tour each):

| Galaxy | 3.2.4 | 3.2.5 |
|---|---|---|
| Honeyhive | 49.3 | 48.8 |
| Beach Bowl | 44.6 | 44.5 |
| Comet Observatory | 51.0 | 51.1 |
| Freezeflame | 57.0 | 57.5 |
| Good Egg | 57.8 | 57.7 |

## Tested

On one PS Vita, with the final build: a tour of five galaxies in Performance mode at 500 MHz, a second tour of six stages with glass and water, Good Egg's glass capsule, six runs at Beach Bowl, the screen switched off and on during play, and a Safe Mode start. The tours with stock clocks and in Quality mode, the swimming and the stills of the water were made with the build just before it, which differs only in the glass highlights. Earlier 3.2.5 test builds made 47 more runs. No crash and no changed save in any of them.

**Not tested:** a game between two consoles, a memory card that fails while saving (only simulated on a PC), and the light behind Rosalina at the Gateway tower.

## Unchanged

- The 5,651 compiled shaders (`8ab5b3ee`), saves, settings, `hdtex.pack` and the multiplayer version are the same as in 3.2–3.2.4.
- Engineering details: [TECHNICAL.md](TECHNICAL.md#version-325-changes).
