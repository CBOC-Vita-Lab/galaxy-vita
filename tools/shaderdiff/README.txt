shaderdiff: what a fragment-text switch of the generator saves.

  tools/shaderdiff/run.sh --list vgx_shaderlist.bin --mode 1 [--used] [--dump out/] [--top 12]
  tools/shaderdiff/run.sh --random 3000 --mode 1          (no list at hand; a corpus biased to literal selectors: it OVERSTATES the saving)

It builds with the host compiler, sets the game's picture defaults (the switches that change fragment text), and for every fragment key of the
list (made as the game warms it: CanonListFsKey) generates the text with GXV_FS_MIXFOLD=0 and with =MODE, then prints keys changed, statements,
texture reads, mix() calls, an estimated ALU-op count and characters, old vs new, and the top keys by ops saved. --dump writes
<keyhash>.old.txt / <keyhash>.new.txt for every changed key.

Does the Sony compiler already fold it? (needs the owner's local/shacc-tools; not available in the cloud workspace)
  tools/shaderdiff/run.sh --list vgx_shaderlist.bin --mode 1 --used --dump out/
  tools/shaderdiff/audit_pairs.sh out/ 12 1
and compare the instruction count of mf-<hash>-old-* with mf-<hash>-new-* (the JSON next to each .gxp). Equal for every pair: leave
GXV_FS_MIXFOLD off. The text goes to the compiler in the form tools/audit_shacc_fragment.sh already takes; if it wants the vitaGL-translated
form rather than the "#version 100" GLSL the game hands to glShaderSource, run both texts through the same step first (the comparison only
needs the two to take the same road).
