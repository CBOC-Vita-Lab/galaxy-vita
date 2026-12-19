# Super Mario Galaxy for PS Vita — 3.2.2 Release Notes

> **The Star Ball fix, all the way down.** 3.2.1 caught the blue screen at the end of the rolling-ball courses; 3.2.2 removes its cause, fixes the frozen picture some players still saw in Rolling Green, and brings two Performance-mode picture fixes from your reports.

Install `Galaxy-Vita.vpk` over any 2.x or 3.x install. Your saves, settings and `hdtex.pack` stay as they are.

## The Star Ball (#54, #55, #57)

- **What players saw:** in 3.2, the screen turned blue after the Star Ball dropped into a hole in Rolling Green or at the end of Melty Molten's Through the Meteor Storm, while the game kept running behind it. 3.2.1's safety checks stopped the blue screen, but in Rolling Green some players still got a frozen picture after the first jump hole (#57).
- **The cause:** when the ball is off the ground, on a jump hole or a rail, the game works out its spin from an "up" direction kept in a short-lived value, and read that value after it had gone out of scope. On the Wii the old value happened to still be there. On the Vita the compiler reuses that memory, so the spin came out invalid. From there it spread to the ball's position, to Mario riding it, and to the camera following them.
- **The fix:** the value now lasts as long as it's needed. It is a two-line change in the game's own code, and nowhere else in the game uses that pattern.
- **A second safety net:** every frame, the ball's own state (its spin, and Mario's pose on it) is checked, and anything invalid is reset. If that ever happens, a `hole:` line in `ux0:data/smg/log.txt` says which part and where. 3.2.1's checks stay too.
- **Checked on a PS Vita:** Melty Molten's Through the Meteor Storm with every safety check turned off, in Performance and in Quality, and with the defaults: the ride ends, the Power Star appears and no invalid value appears anywhere; the opening town and the Comet Observatory in Performance with the new particle rule and with 3.2.1's, including screenshots taken at the same moments; and normal tours of the five test stages in Performance and in Quality, in which no safety check was ever needed. Our test shortcut could not reach Rolling Green's exact jump hole, but the log from #57 shows the same failure there.

## Performance-mode picture (#56)

- **Toads and other characters up close:** Performance mode switched nearby Toads to their simpler distant model too early, and the same for the other characters that use the same detail switch (penguins, bunnies and the like). Characters within the game's own detail distance of Mario now keep the full model; farther ones are simplified as before.
- **Lamp and window glows:** Performance mode thins out particle effects to save time, and small glows could lose sparkles from one moment to the next. Effects that hold 16 particles or fewer at a time are no longer thinned sparkle by sparkle: each is drawn complete or, far away, left out entirely, the same share as before, so a glow you can see stays steady. Big ones (dust, grass, snow) are thinned as before. On a PS Vita in Performance, the Comet Observatory (the place with the most small effects) runs at 56.6 fps on average with the new rule and with 3.2.1's, and the opening town at 57.3 with both. If the lamps at the start of the game still blink for you, please tell us on #56.

## Still open

- **Mario's and Rosalina's eyes in close-ups (#56).** One player sees white eyes in cutscenes, in a galaxy's opening camera and when switching to first-person view. In normal play the eyes draw correctly on our test Vita in both modes, so we have not reproduced it yet. A screenshot, your `log.txt`, and whether you have `hdtex.pack` installed all help.

## Unchanged

- The 5,651-shader package, saves, settings, `hdtex.pack` and multiplayer (build id `3.0.0`, protocol 5) are the same as 3.2.1.
- Engineering details: [TECHNICAL.md](TECHNICAL.md#version-322-changes).
