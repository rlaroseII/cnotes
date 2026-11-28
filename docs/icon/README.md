# cnotes icon

A `[[wikilink]]` around a terminal cursor: linked notes, in the terminal.

- `cnotes.svg`: the source. Drawn with shapes only (no fonts), so it renders
  the same everywhere. Edit this one; the PNGs are made from it.
- `cnotes-16.png` … `cnotes-512.png`: ready-made sizes.
- `social-preview.png`: 1280×640 image for GitHub's social preview
  (Settings → General → Social preview).

Colours: background `#1a1b26`, brackets `#7dcfff`, cursor `#c0caf5`, the same
palette as the screenshots. Same license as the rest of cnotes (MIT).

Regenerate the PNGs after editing the SVG:

    pip install cairosvg
    for s in 16 32 64 128 256 512; do
      cairosvg docs/icon/cnotes.svg -W $s -H $s -o docs/icon/cnotes-$s.png
    done
