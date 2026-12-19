# Translations

The interface is written in English in the code (`tr("...")`). Every other language is a Qt translation file
here, `winters-unified-controller_<code>.ts`, which CMake compiles to `.qm` and embeds in the executable.
The language list in Settings is built from the files that are embedded, so there is no table of languages to edit.

Available now: `es` (Español). English is the source language and needs no file.

## Add a language (example: Portuguese, code `pt_BR`)

1. Create the file from the current strings (needs `qt6-tools`; `lupdate` may be called `lupdate-qt6`):

       lupdate src -no-obsolete -source-language en_US -target-language pt_BR \
               -ts translations/winters-unified-controller_pt_BR.ts

2. Open it in Qt Linguist (`linguist translations/winters-unified-controller_pt_BR.ts`) or any text editor and
   fill in every `<translation>`. **Do not skip the `I18n` / `English` entry**: it is the name of the language in
   its own language ("Português (Brasil)"), and it is what the language list shows.

3. Add the file to `TS_FILES` in `CMakeLists.txt`:

       TS_FILES
         translations/winters-unified-controller_es.ts
         translations/winters-unified-controller_pt_BR.ts

4. Build. That is all: the new language appears in Settings > Language, and is also picked automatically when the
   desktop is set to it (the exact code is tried first, `pt_BR`, then the bare language, `pt`).

For plural strings (`%n ...`) Qt Linguist shows one box per plural form of the language.

## After changing strings in the code

Refresh every `.ts` (new strings appear as *unfinished*, removed ones are dropped):

    cmake --build build --target update_translations

or run the `lupdate` command above with `-ts` pointing at each existing file. Strings that are not wrapped in
`tr()` are not translated, so wrap any new text shown to the user. Text that is not a literal in the place where it
is shown (like the names in `Profile.h`) is marked with `QT_TRANSLATE_NOOP("Context", "...")` and looked up with
`QCoreApplication::translate("Context", text)`.

Qt's own texts (the *Cancel* / *Open* buttons, the color dialog...) come from `qt6-translations`, which the
installer already requires; nothing to do per language.
