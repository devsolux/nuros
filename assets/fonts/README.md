# Offline interface fonts

The compiled font is a NurOS raster subset made from these OFL 1.1 originals. The repository includes Roboto, the generated C data and all three license notices. The Noto originals are generation inputs.

| Input | SHA-256 | Source and license |
| --- | --- | --- |
| Roboto.ttf | d7598e12c5dbef095ff8272cfc55da0250bd07fbdecbac8a530b9b277872a134 | [Roboto](https://github.com/google/fonts/tree/main/ofl/roboto) · [OFL](Roboto-OFL.txt) |
| Noto Sans Arabic variable TTF | 63111b5b2e074dd48cc67692e0a2726d86ee94c1c37fe8598257b7b4e87e869e | [Noto Sans Arabic](https://github.com/google/fonts/tree/main/ofl/notosansarabic) · [OFL](NotoSansArabic-OFL.txt) |
| Noto Sans SC variable TTF | a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da | [Noto Sans SC](https://github.com/google/fonts/tree/main/ofl/notosanssc) · [OFL](NotoSansSC-OFL.txt) |

For a translation change, obtain the matching originals, install LVGL's lv_font_conv 1.5.3 in a development environment, and run the following from the project root. Supply the actual paths to the downloaded TTF files. The converter is needed only for regeneration.

```sh
python3 tools/generate_font.py /path/to/arabic.ttf /path/to/chinese.ttf
```

[Converter](https://github.com/lvgl/lv_font_conv) · [Localization guide](../../docs/INTERNATIONALIZATION.md)
