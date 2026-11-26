Translations
============

The GUI of Bitcoin Efficient can be translated. The translations in
`src/qt/locale` come from Bitcoin Core. Text that Bitcoin Efficient added or
changed appears in English in every language until someone translates it.

Bitcoin Efficient has no Transifex project. Translations are contributed as
pull requests in this repository.

### Helping to translate

Each language has one file, `src/qt/locale/bitcoin_<lang>.ts` (for example
`bitcoin_de.ts`, or `bitcoin_pt_BR.ts` for a regional variant). To translate:

1. Regenerate the English source file if it is out of date (see below), so
   that it contains all the current text.
2. Open the file for your language in
   [Qt Linguist](https://doc.qt.io/qt-5/linguist-translators.html) and
   translate the entries.
3. Leave the names Bitcoin Efficient and BTCE, program names and option names
   untranslated. Keep placeholders such as `%1` and `%n`.
4. Open a pull request that changes only that language file.

To add a new language, copy `bitcoin_en.ts` to a file with the new language
code, and add the file to `src/Makefile.qt_locale.include` and to
`src/qt/bitcoinefficient_locale.qrc`.

### Writing code with translations

Scripts extract the text to translate from both the Qt and the non-Qt source
files, so it is rarely necessary to edit the files in `src/qt/locale` by hand.
[translation_strings_policy.md](translation_strings_policy.md) explains how to
write text in the code so that it can be translated.

`src/qt/locale/bitcoin_en.ts` is special: it is the source for all other
translations. Whenever text in the source code changes, this file must be
updated to match. To regenerate it, run:

```sh
cd src/
make translate
```

This needs `gettext` and Qt's `lupdate`. The build turns the `.ts` source
files into binary `.qm` files automatically.

**Example Qt translation**
```cpp
QToolBar *toolbar = addToolBar(tr("Tabs toolbar"));
```

### Before a release

Regenerate `bitcoin_en.ts` and commit it, so that translators work from the
text the release will contain.
