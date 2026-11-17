# Application icon

The user supplied `Gemini_Generated_Image_r6ifw0r6ifw0r6if.jfif` on 2026-09-22.
`logo-source.jpg` preserves that original JPEG artwork. Its Sleet Vision wordmark
is part of the supplied image; application identity and settings remain Apollo.

`logo-icon-emblem.png` is the current square icon master: the large, centered
eye emblem with its ice shards and droplets, without lettering. It was edited
with the built-in image generation tool on 2026-09-22 at the user's request so
the symbol is easier to recognize at small icon sizes. The original artwork
remains unchanged in `logo-source.jpg`; `logo-icon-zoom.png` preserves the earlier
version with the wordmark. The current edit prompt is recorded in
`artifacts/app-icon-emblem/prompt.txt`.

`apollo-icon.png` is the square master downsampled to 512 pixels, without added
padding. `apollo.ico` contains 16, 20, 24, 32, 40, 48, 64, 128 and
256-pixel versions. The Qt application embeds the PNG for window/taskbar icons;
Windows embeds the ICO in the executable for Explorer and shortcuts.

The icon is bundled at build time and does not depend on the Downloads folder.
To regenerate the PNG and ICO, run `artifacts/app-icon/prepare_icon.py` with
a Python environment that has Pillow installed. It packages the existing master
and does not regenerate or redesign the artwork.

The desktop embeds `capture-horizon.jpg` as idle preview artwork. This generated orbital sunrise is drawn only when the preview label contains a status message. Live frames follow the existing pixmap rendering path.
