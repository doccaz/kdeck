# Translating KDeck

KDeck uses KDE's translation system (KI18n): the texts of the program are written with `i18n()` and looked up in one catalog, named
`kdeck`. A translation is one file per language, `po/<language>/kdeck.po`, and the build compiles and installs it by itself
(`ki18n_install` in `src/daemon/CMakeLists.txt`): adding the file is all that is needed to ship a language.

## Starting a language, or updating one

```sh
sh po/extract-messages.sh                      # writes po/kdeck.pot from every i18n() call in src/ (C++ and QML)
mkdir -p po/pt_BR
msginit -i po/kdeck.pot -l pt_BR -o po/pt_BR/kdeck.po     # a new language
msgmerge -U po/pt_BR/kdeck.po po/kdeck.pot                # an existing one, after the sources changed
```

`po/kdeck.pot` is generated and is not kept in git. Translate the `msgstr` entries with any editor for `.po` files (Lokalize is the
KDE one). Some messages have a context (`msgctxt`), a note for the translator that says where the text appears; the `%1`, `%2` in a
message are filled in with values at run time and must be kept.

## Trying it

```sh
cmake -S . -B build && cmake --build build
cmake --install build --prefix /tmp/kdeck-try          # puts kdeck.mo under /tmp/kdeck-try/share/locale/<language>/LC_MESSAGES/
XDG_DATA_DIRS=/tmp/kdeck-try/share:$XDG_DATA_DIRS LANGUAGE=pt_BR kdeck-daemon
```

`tests/tst_translations.cpp` checks the whole way without a real translation: the template is extracted from the C++ and QML sources
(including messages with a context), a catalog is compiled, and KDE's own lookup finds and uses it.

## What is translated today, and what is not

Translated (when a catalog exists): the control panel, which is written with `i18n()` (about 170 texts: labels, buttons, tooltips,
notes), and the tray icon and the daemon's command line help (about 20 texts).

**Not yet translatable**, because they are plain English strings built in code that does not use KI18n (about 150 in all):
- the reasons the key editor shows when an edit is refused, and the one-line summaries of what a key does ("Next page", "Go to
  Games"), in `src/model/profileeditor.cpp` (about 35);
- the notes of the Studio import ("Program keys (3) now start..."), in `src/model/studioimport.cpp` (about 46);
- the reasons an action is not valid, in `src/actions/action.cpp`, and the errors of the action engine (`tr()`, 11), in
  `src/actions/`; that library is Qt Core only on purpose, so it would need a way to hand the text to KI18n (a function the daemon
  supplies, for example) rather than a link to KF6;
- the error messages about the settings file, in `src/store/deckstore.cpp` (about 60); they are technical and may stay in English.

Turning the first three groups into `i18n()` calls is mechanical but touches many tests that compare the English text; do it one
file at a time and run the suite after each.
