# RGB565 lightmaps

`tga2dds input.tga -o output.dds -a rgb565` writes an uncompressed legacy
DDS containing R5G6B5 pixels. Alpha is discarded. The default dither is
stochastic kernel switching (SKS), ported from `cra-web/port`:

- BoonStandard: left-to-right scanning, independent FS/JJN selection for
  each channel and pixel, lowbias32 hash, seed 12345, G/B/R bits 31/30/29.
- Two edge-repeated seeding rows above, two seeding columns on each side,
  and two unprocessed overshoot columns on each side. Padding initializes
  the diffusion without changing the exported dimensions.
- The default opposing-point gamut overshoot penalty remains enabled.
- Source values are already linear RGB. Error accumulation and Euclidean
  distance both use that space directly, without sRGB or perceptual transforms.
- Candidate values use NeL's scaled DDS decode grid, so error is measured
  against the U8 values that the loader will actually produce.

Use `--dither bayer` for the previous RGB565 ordered dither, or
`--dither none` for direct high-bit truncation. `--dither sks` explicitly
selects the default. These options apply only to `-a rgb565`.
`-m` builds mipmaps before independently dithering each level.
The existing `-a tga16` RGB555 route remains available with its old Bayer dither.

The shape build pipelines choose RGB565 for color lightmaps. Grayscale
lightmaps remain eight-bit TGAs. Both pipelines rebuild color lightmaps
when the converter executable is newer, migrating old Bayer outputs on
the next build. Explicit RGB565 converter invocations always recompute:
the DDS header does not record the dither recipe, so a format/timestamp
match alone cannot safely identify equivalent output.

Installation copies the DDS files and removes the superseded TGA
representation. Existing `.shape` texture references keep their `.tga`
names: the Ryzom client's existing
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
The `tga2dds_rgb565` CTest covers mode changes, linear mean preservation,
small images, gradients, random colors, endpoints, mipmaps and DXT loading.
Its SKS hashes were generated from the original Rust scanner, quantizer,
overshoot penalty and diffusion kernels in `cra-web/port` (revision
`d99deaac539f58fa49708100cf7a0dc1116bb523`), with identity transfer and
distance functions and the scaled DDS grid substituted as described above.
The C++ implementation uses rolling error rows and matches those reference
outputs byte-for-byte. The port retains the upstream BSD-3-Clause notice.
