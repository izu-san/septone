# Single-line skin text (#21)

The main-thread renderer accepts resolved UTF-8 and a format-independent style
(font path, raster size in pixels, alignment, overflow, RGBA and bottom-left
skin pixel rectangle). Loaders resolve IDs and paths. Only selection integrates
in M1. Use settled title destinations (refs 10/12) and songlist.text entries
3/5 for ordinary songs/folders relative to each row, falling back to entry 1,
then the row rectangle. Default channels to 255. Keep images below preview text.

Compare against exch-bms2/beatoraja 0.8.9 (83574048ba489082eb46df7fe9806b464bf1f526),
skin/SkinTextFont.java, SkinText.java and select/BarRenderer.java.
For a short mixed Japanese/Latin number and symbol string, anchor the advance
at x on the left (0), center (1) or right (2). Scale the nominal font size
(default destination height, clamp raster to 1..256) to destination height.
For input longer than the box width, use these modes. Allow overflow (0), shrink horizontally
(1), or truncate to a fitting cluster prefix without ellipsis (2).
Compare layout rules, not pixel identity. Exclude wrapping, bidi, animation,
effects, bitmap atlases and additional loaders/screens.

Resolve scalable faces inside the trusted stationary skin tree. For missing,
invalid or unsupported fonts (including Luxe_Flat BMFont .fnt) and missing
characters, try Fontconfig's Japanese sans face, then draw a visible box.
Shape left-to-right runs with HarfBuzz, rasterize with FreeType and reuse
glyph textures across frames until preview teardown. Test with original Lua
and strings, system Noto CJK, software pixels, absent fonts and unsupported
codepoints. Navigate a local unmodified Luxe_Flat through mixed songs and a
folder, verify title and row changes and compare tree hashes as in selection-preview.md.

## Measurement and fallback

Java bar status 2/4/0 maps to Lua 3/5/1. Use final destination channels
clamped to bytes, default left and allow overflow. Skip nonpositive rectangles.
Measure by summed advances. Shrink only when wider. Align after fitting.
Round and clamp raster pixels before scaling by height / raster pixels,
then apply output scaling. Center the primary ascender-to-descender span
vertically and share its baseline. Use FreeType default hinting.

Decode malformed input as U+FFFD. Choose by nonzero Unicode glyph index
per scalar before shaping (skin face zero, then Fontconfig match with its
index, preferring Noto Sans CJK JP). Split on face or script changes,
attaching Common and Inherited to the preceding script where available.
Use Japanese language and LTR. Missing glyphs use one em boxes. Truncate
only between HarfBuzz clusters within runs. Cross-font combining sequences
and complex emoji are outside M1. Cache by face, pixel size and glyph ID.
CI installs Noto CJK. Compare geometry and coverage rather than exact bitmaps.

Retain a contrasting backing behind the current preview title so that
embedded lettering in static background images cannot obscure it.
