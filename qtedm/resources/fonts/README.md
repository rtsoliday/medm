# Legacy MEDM Bitmap Fonts

This directory packages the X11 bitmap fonts that reproduce the original MEDM
appearance in QtEDM on Linux. The bitmap fonts are embedded directly into the
executable there. macOS and Windows use native outline fonts for these aliases
because their font backends do not support the X11 bitmap containers. Native
character-cell widths can differ from the X11 widths and can be fractional.
The scalable Charter font is embedded on all three platforms.

## Font inventory

The table below lists the resource key exposed through `LegacyFonts::all()` and
the X Logical Font Description (XLFD) that the data was taken from.  MEDM aliases
(such as `widgetDM_12`) map to these resource keys in `LegacyFonts::font()`.

| Resource key             | XLFD                                                                    |
| ------------------------ | ----------------------------------------------------------------------- |
| `miscFixed8`             | `-misc-fixed-medium-r-normal--8-60-100-100-c-50-iso8859-1`              |
| `miscFixed9`             | `-misc-fixed-medium-r-normal--9-80-100-100-c-60-iso8859-1`              |
| `miscFixed10`            | `-misc-fixed-medium-r-normal--10-100-75-75-c-60-iso8859-1`              |
| `miscFixed13`            | `-misc-fixed-medium-r-normal--13-120-75-75-c-80-iso8859-1`              |
| `miscFixed7x13`          | `-misc-fixed-medium-r-normal--13-100-100-100-c-70-iso8859-1`            |
| `miscFixed7x14`          | `-misc-fixed-medium-r-normal--14-110-100-100-c-70-iso8859-1`            |
| `miscFixed9x15`          | `-misc-fixed-medium-r-normal--15-120-100-100-c-90-iso8859-1`            |
| `sonyFixed8x16`          | `-sony-fixed-medium-r-normal--16-120-100-100-c-80-iso8859-1`            |
| `miscFixed10x20`         | `-misc-fixed-medium-r-normal--20-140-100-100-c-100-iso8859-1`           |
| `sonyFixed12x24`         | `-sony-fixed-medium-r-normal--24-170-100-100-c-120-iso8859-1`           |
| `adobeTimes18`           | `-adobe-times-medium-r-normal--25-180-100-100-p-125-iso8859-1`          |
| `adobeHelvetica24`       | `-adobe-helvetica-medium-r-normal--34-240-100-100-p-176-iso8859-1`      |
| `adobeHelveticaBold24`   | `-adobe-helvetica-bold-r-normal--34-240-100-100-p-182-iso8859-1`        |

In addition, the scalable XCharter Bold typeface is embedded as
`bitstream-charter-bold.otf`. XCharter is an extended Bitstream Charter face;
QtEDM instantiates it when MEDM displays request the scalable
`-bitstream-charter-bold-r-normal` XLFD family.

The OpenType file is XCharter 1.26 from the official CTAN package:
`https://ctan.org/tex-archive/fonts/xcharter`. Its SHA-256 is
`baf595556bbd65749a83b41034c900a8d7f8f5b2a1aa24314319501fdcacce9b`.
The XCharter and original Bitstream redistribution terms are retained in
`charter-license.txt`.

## Sources and regeneration

The bitmaps originate from the X.Org `font-misc-misc`, `font-sony-misc`, and
`font-adobe-100dpi` collections which ship with the Debian/Ubuntu
`xfonts-base`, `xfonts-75dpi`, and `xfonts-100dpi` packages.  The upstream fonts
are either in the public domain or distributed under permissive licences.

To regenerate an embedded font:

1. Convert the source PCF (or BDF) file to an OpenType bitmap container using
   FontForge:

   ```sh
   fontforge -lang=ff -c 'Open($1); Generate($2)' \
       /usr/share/fonts/X11/misc/5x8-ISO8859-1.pcf.gz misc-fixed-8.otb
   ```

2. For the Sony fonts (`8x16.pcf.gz` and `12x24.pcf.gz`), map the space. Their
   sources name the space glyph `C040`, which FontForge leaves without a
   character, so Qt would draw spaces with a wider fallback font. With
   fontTools, add the mapping and keep every other table unchanged:

   ```sh
   python3 - sony-fixed-8x16.otb <<'EOF'
   import sys
   from fontTools.ttLib import TTFont
   font = TTFont(sys.argv[1], recalcBBoxes=False, recalcTimestamp=False)
   for table in font["cmap"].tables:
       table.cmap[32] = "C040"
   font.tables.pop("post", None)  # keep the original glyph-name bytes
   font.save(sys.argv[1])
   EOF
   ```

   The Latin-1 glyphs above U+00A0 stay unmapped: their source names are
   unreliable (the 12x24 font repeats `C252` to `C263`), so Qt draws those
   characters from a fallback font.

3. For the proportional Adobe fonts, give the container the X server's font
   ascent and descent. FontForge sizes the strike to the pixel size, so the
   Helvetica fonts came out at 27 + 7 and Times at 20 + 5, where X reports
   28 + 7 and 20 + 6 (`xlsfonts -ll`). QtEDM places text one ascent below
   its top and chooses fonts by ascent plus descent, as MEDM does with the X
   values, so the smaller numbers drew large Helvetica text a pixel higher
   than MEDM. Patch the bitmap strike, `hhea` and `OS/2` bytes in place and
   copy every other table unchanged; the font-unit values round (ascent up,
   descent down) to the same pixels in FreeType:

   ```sh
   python3 - <<'EOF'
   import struct
   from fontTools.ttLib import TTFont
   from fontTools.ttLib.tables.DefaultTable import DefaultTable
   FIX = {  # pixels from X, then font units
       "adobe-helvetica-24.otb": (28, 7, 815, 200),
       "adobe-helvetica-bold-24.otb": (28, 7, 815, 200),
       "adobe-times-18.otb": (20, 6, 790, 230),
   }
   def raw(font, tag, data):
       table = DefaultTable(tag)
       table.data = bytes(data)
       font[tag] = table
   for name, (asc, desc, uasc, udesc) in FIX.items():
       font = TTFont(name, recalcBBoxes=False, recalcTimestamp=False)
       eblc = bytearray(font.reader["EBLC"])
       for i in range(struct.unpack(">I", eblc[4:8])[0]):
           for off in (16, 28):  # horizontal and vertical line metrics
               eblc[8 + 48 * i + off] = asc & 0xff
               eblc[8 + 48 * i + off + 1] = -desc & 0xff
       raw(font, "EBLC", eblc)
       hhea = bytearray(font.reader["hhea"])
       hhea[4:8] = struct.pack(">hh", uasc, -udesc)
       raw(font, "hhea", hhea)
       os2 = bytearray(font.reader["OS/2"])
       os2[68:72] = struct.pack(">hh", uasc, -udesc)
       os2[74:78] = struct.pack(">HH", uasc, udesc)
       raw(font, "OS/2", os2)
       font.save(name)
   EOF
   ```

4. Create the matching header that exposes a `k<FontName>FontData` array:

   ```sh
   python3 generate_font_header.py \
       bitstream-charter-bold.otf bitstream_charter_bold_otf.h \
       --symbol kBitstreamCharterBoldFont
   ```
