# UI fonts

Fonts generated for the Imp Lab screens. They are subsets: only the glyphs the screens need, so they take a few
KB of flash instead of the >100 KB of a full built-in LVGL font of the same size.

| File | Size | Glyphs | Used for |
|---|---|---|---|
| `implab_value_36.c` | 36 px, 4 bpp | ` 0123456789.-+°C%RH:_` | reading values on the home screen tiles, date and time entry |

Source font: **Montserrat Medium** (SIL Open Font License 1.1), the same font LVGL's built-in fonts are made from,
from the LVGL repository: `scripts/generators/built_in_font/Montserrat-Medium.ttf`.

## Regenerating

Run in this directory (needs Node.js; `<lvgl>` is `modules/lib/gui/lvgl` in the workspace):

```sh
npx -y lv_font_conv@1.5.2 --font <lvgl>/scripts/generators/built_in_font/Montserrat-Medium.ttf \
  --size 36 --bpp 4 --no-compress --format lvgl --symbols " 0123456789.-+°C%RH:_" \
  --lv-include lvgl.h -o implab_value_36.c
```

Then replace the absolute font path in the `Opts:` line of the generated header with `<lvgl>/...`, so no local
path ends up in the repository. To add a glyph, add it to `--symbols` and regenerate.
