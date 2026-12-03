# Offline interface fonts

The compiled fonts (`src/ui/nuros_font_20.c`, `nuros_font_28.c`, `nuros_clock_96.c`) are NurOS raster subsets made from these OFL 1.1 originals. The repository includes Roboto, the generated C data and all three license notices. The Noto originals are generation inputs only.

| Input | SHA-256 | Source and license |
| --- | --- | --- |
| Roboto.ttf | d7598e12c5dbef095ff8272cfc55da0250bd07fbdecbac8a530b9b277872a134 | [Roboto](https://github.com/google/fonts/tree/main/ofl/roboto) · [OFL](Roboto-OFL.txt) |
| NotoSansArabic[wdth,wght].ttf | 63111b5b2e074dd48cc67692e0a2726d86ee94c1c37fe8598257b7b4e87e869e | [Noto Sans Arabic](https://github.com/google/fonts/tree/main/ofl/notosansarabic) · [OFL](NotoSansArabic-OFL.txt) |
| NotoSansSC[wght].ttf | a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da | [Noto Sans SC](https://github.com/google/fonts/tree/main/ofl/notosanssc) · [OFL](NotoSansSC-OFL.txt) |

After a translation change, download the matching originals, check their hashes and run the generator from the project root. It uses LVGL's lv_font_conv 1.5.3 (via Node.js) and writes all three fonts; the Han subset is taken from the translation sources.

```sh
python3 tools/generate_font.py /path/to/NotoSansArabic.ttf /path/to/NotoSansSC.ttf \
    --converter "npx --yes lv_font_conv@1.5.3"
python3 tools/check_font_coverage.py
```

LVGL's built-in Montserrat fonts (OFL 1.1, shipped with LVGL) provide the widget symbols. [Converter](https://github.com/lvgl/lv_font_conv) · [Localization guide](../../docs/INTERNATIONALIZATION.md)
