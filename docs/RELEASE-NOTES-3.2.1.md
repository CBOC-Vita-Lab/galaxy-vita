# Super Mario Galaxy for PS Vita — Version 3.2.1

> **The start-up fix for 3.2, and the fix for the Star Ball blue screen.**

If 3.2 closed by itself while the game was starting, 3.2.1 is for you. Everything else is the same as 3.2: the same picture, the same speed, the same 5,651 precompiled shaders. Your saves, settings and `hdtex.pack` carry over, and multiplayer still uses build id `3.0.0` (protocol 5), the same as 3.0–3.2.

---

## What was wrong

Some players found that 3.2 closed by itself during start-up, every time, while 3.0.4 worked on the same Vita (GitHub #53).

The cause was one request at start-up. 3.2 asks the `kubridge` plug-in how fast the Vita's processor is running, so it can decide whether to use its cached-streaming speed-up. That question exists only in `kubridge` 0.3.1 and newer. On a Vita with an older `kubridge` loaded, the plug-in could not answer, and the game closed instead of carrying on. A Vita with a current `kubridge`, or with none, was never affected.

## What 3.2.1 does

- **It checks before it asks.** If `kubridge` can't answer, the game writes a `kubridge: 0 ...` line to `log.txt` and uses the same paths as 3.0.4 (no cached streaming and no `kubridge` crash handler).
- **Nothing else changes.** If your Vita already started 3.2 fine, 3.2.1 plays the same.

## Is my kubridge old?

If you installed Galaxy with an installer or plug-in pack that came with its own `kubridge`, it may be an older one. You don't need to do anything: 3.2.1 works either way. Updating `kubridge` to 0.3.1 or newer is optional, and turns on the cached-streaming speed-up.

## The blue screen at the end of the Star Ball courses (#54, #55)

In Rolling Green Galaxy and in Melty Molten Galaxy's Through the Meteor Storm, some players saw the screen turn blue after the Star Ball dropped into the goal hole. The game kept running behind it: Mario could still be heard and the Pause menu still opened.

- **What the blue is:** the game's own empty background colour. Every picture starts as that blue, and the sky and the world are drawn over it.
- **What went wrong:** when the goal hole pulled the Star Ball to its centre, the ball could end up with an invalid position. Mario rides the ball and the camera follows them, so the camera went invalid too, and nothing could be drawn over the blue any more. We reproduced it on a PS Vita at the end of Through the Meteor Storm.
- **What 3.2.1 does:** an invalid hole result is thrown away and the ball stays where it was; the ball goes back to its last good position if anything else ever breaks it; and the camera keeps its last good view if it ever comes out invalid. The right-stick Free Camera also rejects invalid positions now. With the fix the ride ends normally and the Power Star appears.
- **If you still see it,** attach `ux0:data/smg/log.txt` copied before you start the game again (or `log.txt.prev` if you already restarted). 3.2.1 writes `hole:`, `goal:` and `[camguard]` lines at that moment.

## More in 3.2.1

- **The log says which version wrote it.** The first line of `log.txt` now reads "release 3.2.1".
- **A failed start keeps its log.** If the game closed during its last start, the next start saves that run's log as `log.crash.txt`. Please attach it if you report a problem.
- **A start-up memory line** in `log.txt`, to help with any future start-up report.
- **PSVshell profiles.** The automatic 500 MHz profile is written only for PSVshellPlus, never into the original PSVshell's folder, and a profile you made yourself is never replaced.

## What we tested

On a PS Vita at 500 MHz with four cores:

- **Normal start-up** with a current `kubridge`: the cached-streaming speed-up stays on, exactly as in 3.2.
- **Start-up as on a Vita with an older `kubridge`:** the game skips `kubridge` and plays normally. Frame pacing was the same as with `kubridge` on the same stages.
- **All five test stages** (Comet Observatory, Good Egg, Honeyhive, Beach Bowl, Freezeflame) in Performance and in Quality mode, on both paths: no crash, and at least 16 MB of memory free on the heaviest stage.
- **A start that failed:** the next start kept its log as `log.crash.txt`.
- **The camera safeguard:** the end of Melty Molten's Through the Meteor Storm, with the blue screen reproduced when every new check was turned off and fixed with 3.2.1 as shipped, in Performance and in Quality mode (the ride ends and the Power Star appears); and a normal tour of the five test stages in which no check was ever needed.

## Still open

- Rosalina's eyes and the lamp light (#56) are not part of this update. They are written up in [Known Issues](../KNOWN-ISSUES.md).

If the game still closes on start-up, please open an [issue](https://github.com/CBOC-Vita-Lab/galaxy-vita/issues) and attach `ux0:data/smg/log.txt`.
