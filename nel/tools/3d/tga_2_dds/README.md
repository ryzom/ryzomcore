# RGB565 lightmaps

`tga2dds input.tga -o output.dds -a rgb565` writes an uncompressed legacy
DDS containing R5G6B5 pixels. Alpha is discarded. The converter applies
ordered Bayer dithering before high-bit truncation: thresholds 0–7 for
red/blue and 0–3 for green. `-m` builds mipmaps before dithering each level.
The existing `-a tga16` RGB555 route remains available.

The shape build pipelines now choose this route for color lightmaps.
Grayscale lightmaps remain eight-bit TGAs. Installation copies the DDS
files and removes the superseded TGA representation. Existing `.shape`
texture references keep their `.tga` names: the Ryzom client's existing
`CPath::remapExtension("dds", "tga", true)` resolves them to DDS, as does
the shape viewer. Other consumers of processed assets need that same
extension mapping. Source/intermediate lightmaps remain full-color TGAs.

`CBitmap` reads the standard legacy RGB565 masks (F800/07E0/001F) into
opaque RGBA, using scaled expansion to U8. Every packed code survives
high-bit truncation back to 565. GPU upload still uses the lightmap's
existing RGB565 setting. The reader supports tightly packed mip chains,
mipmap skipping, and an explicit top-level row pitch. Multilevel NPOT
textures are rejected because NeL's bitmap mip dimensions use ceiling
halves whereas DDS uses floor halves. Single-level NPOT images are allowed.

Verification: `MiscBitmapRGB565.*` in `nel_misc_test` covers all 65,536
packed codes, padded rows, size probing, mip skipping and malformed data.
The `tga2dds_rgb565` CTest exercises the real CLI, Bayer quantization,
format changes, cached multi-input conversion and mipmap output.
