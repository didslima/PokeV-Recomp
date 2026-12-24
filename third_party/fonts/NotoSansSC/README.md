Noto Sans CJK SC Medium 2.004 (SIL Open Font License 1.1, `OFL.txt`; https://github.com/notofonts/noto-cjk), cut down
to what the start screen and the F1 menu draw (`runtime/ui/cjk_font.mm`): GB 2312, kana, full-width forms, and every
character of `runtime/ui_text.c` and of PKHeX.Core's zh-Hans names. Made with fontTools:

    pyftsubset NotoSansCJK-Medium.ttc --font-number=2 --text-file=<characters> --layout-features='' --no-hinting \
        --name-IDs='*' --output-file=NotoSansSC-Medium.otf

`tools/test_ui_text.py` fails when a translation uses a character it doesn't have.
