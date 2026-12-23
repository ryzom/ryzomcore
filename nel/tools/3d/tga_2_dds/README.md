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

# Landscape tiles

The landscape maps a tile from the middle of the first pixel of its picture
to the middle of the last one. The last line of a 128 picture therefore lies
on the first line of the next tile, and both hold the same pixels: the
picture repeats every 127 pixels. A 256 picture covers two tiles by two and
is mapped as four 128 pictures, so its two middle lines are equal as well.

Tiles are authored without these lines: 127 pixels a side for a 128 tile and
254 for a 256, or these sizes times a power of two. `--tile 128` or
`--tile 256` says what the input is; `--tile-bank file.bank` looks it up in
a tile bank instead (the diffuse and additive bitmaps of its tiles; other
files are converted as usual), with `--tile-postfix _su` for each postfix
the file names of a season carry. The size alone does not tell the kind: 254
pixels is a 256 tile, and a 128 tile at twice the size.

What the tile mode does (`NL3D::CTileBands`, `CS3TCCompressor::compressTile`):

- A picture as it is authored gets its repeated lines, as bands as wide as
  its scale: the first band again at the end, and in a 256 the band before
  the middle again after it. A picture of 128 or 256 pixels a side (times a
  power of two) has them already; the pixels that must be equal are set to
  their mean, which mends the 256 tiles made before the rule, whose middle
  was not doubled.
- The picture is compressed as usual, with its mipmaps. The mipmaps keep the
  bands down to 128 (256): a pixel of a band is the mean of pixels of the band.
- DXTC gives each block of four by four pixels two end colours of its own,
  so equal pixels in two blocks come out different. The blocks on the
  repeated lines are compressed again with shared end colours
  (`CDxtcEqualPixels`):
  - The blocks on the outer lines take their end colours from the outer line
    alone: its pixels within one block to each side, and both lines round a
    corner. All variations of a tile have the same outer lines, and a 256 has
    those of the 128 tiles twice, so every picture of a tile set arrives at
    the same end colours by itself, and the tiles come out equal where they
    meet. The other pixels of these blocks choose among the colours this
    gives, which costs them quality: on the tiles of the jungle the error of
    these blocks rises by about half (7.3 to 11.3 codes, root mean square;
    they are an eighth of a 128 and a sixteenth of a 256).
  - The blocks on the two middle lines of a 256 share their end colours within
    the picture and take them from all their pixels.
  - At four times the size and more the bands fill whole blocks, which come
    out equal by themselves.
- `--tile-small-mips` is an experiment for the levels below 128 (256), where
  the outer lines differ because each is averaged with its neighbour inside
  the tile: it sets the first and the last line to their mean there, and the
  two middle lines of a 256, and makes them come out equal. It trades the
  seam for a line that shows twice; it is off by default and has to be
  judged by eye.

The converter prints, per level, the number of blocks it compressed again and
their error before and after, and fails when pixels of the repeated lines
still differ.

The landscape tells the built tiles apart by looking at them
(`NL3D::CTile256Layout`): while the last twelve 256 tiles it loaded have
their middle doubled, a 256 is mapped as four 128 pictures; when one of them
does not, as the tiles built before, the 256 tiles are mapped as one picture
again, which is what those were made for. The build rebuilds a tile when the
converter is newer than it.

Verification: `CUT3DTileBands.*` in `nel_3d_test` covers the bands, the mean,
the look at the middle, the twelve tiles and the UVs; the `tga2dds_tile`
CTest converts two variations of a 128 and the 256 of their set and compares
the pixels on which they meet.
