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

## Two names for one catalogue

The program's own text (the daemon, and all C++ code, including the reasons the panel shows when an edit is refused) is looked up in the
catalogue **`kdeck`**. The QML text of the control panel is looked up by System Settings in a catalogue named after the plugin,
**`kcm_kdeck`**, and in no other: a catalogue installed only as `kdeck.mo` never reaches it, and nothing says so. There is one template and one
`po/<language>/kdeck.po` per language; the build installs the compiled file twice, as `kdeck.mo` and as `kcm_kdeck.mo` (`src/daemon/CMakeLists.txt`).
`tst_kcmdomain` (which loads the real panel plugin) and the `install_layout` test guard this.

## Keeping a language up to date

`catalogues_complete` (CTest, `tests/check_catalogues.sh`) extracts the template again from the sources and fails when a language lacks a
message, has one that is still *fuzzy* (a guess `msgmerge` made from a similar text: someone must read it and clear the flag) or untranslated,
or keeps a message that the sources no longer have. So a new text in the program fails the build's tests until every catalogue has its
translation: run the two commands above, translate what `msgmerge` left empty or fuzzy, and check with `msgfmt --check -o /dev/null`.

## Languages

Brazilian Portuguese (`po/pt_BR/kdeck.po`), Simplified Chinese (`po/zh_CN/kdeck.po`) and Traditional Chinese (`po/zh_TW/kdeck.po`)
are complete (all of the template). Brazilian Portuguese terms: *tecla* for a key, *página*, *aparência* for a look, *rótulo* for a
label, *célula grande* for the large cell, *cena* and *entrada* for an OBS scene and input; "o deck" is the device. Chinese terms:
*按键*/*按鍵* for a key, *页面*/*頁面*, *外观*/*外觀* for a look, *标签*/*標籤* for a label, *大单元格*/*大儲存格* for the large cell,
*场景*/*場景* and *来源*/*來源* for an OBS scene and source; "the deck" is *面板*. The words of the macro and key syntax stay in
English because they are typed and parsed (`wait`, `click`, `left`, `ctrl+z`).

## Trying it

```sh
cmake -S . -B build && cmake --build build
cmake --install build --prefix /tmp/kdeck-try          # puts kdeck.mo under /tmp/kdeck-try/share/locale/<language>/LC_MESSAGES/
XDG_DATA_DIRS=/tmp/kdeck-try/share:$XDG_DATA_DIRS LANGUAGE=pt_BR kdeck-daemon
```

`tests/tst_translations.cpp` checks the whole way without a real translation: the template is extracted from the C++ and QML sources
(including messages with a context), a catalog is compiled, and KDE's own lookup finds and uses it.

## What is translated today, and what is not

Translated (when a catalog exists), about 300 texts in all: the control panel (labels, buttons, tooltips, notes), the tray icon and the
daemon's command line help, and the texts that the code behind them hands to the panel and the notifications:
- the reasons the key editor shows when an edit is refused, and the one-line summaries of what a key does ("Next page", "Go to
  Games"), in `src/model/profileeditor.cpp`;
- the notes of the Studio import ("Program keys (3) now start..."), in `src/model/studioimport.cpp`; each reason for a key that lost
  its action is a whole sentence, so it can be translated whole;
- the reasons an action is not valid, what an action does as shown on its key ("Run firefox"), and the errors of the action
  engine, in `src/actions/`. Both libraries (`kdeck_model`, `kdeck_actions`) link KF6::I18n for this; with no catalog `i18n()` returns
  the English text, so nothing changes for English.

**Left in English on purpose:**
- the error messages about the settings file, in `src/store/deckstore.cpp` (about 60); they are technical, quote the file's own field
  names, and are meant for someone editing `deck.json` by hand;
- the words of the macro and key syntax (`click left; wait 200`, `ctrl+shift+z`, the scroll directions): they are what the user types
  and the program parses back, so a translation would break them;
- the names of mouse buttons and keys on a key's summary ("Left click"), which come from tables of the program.
- the names, descriptions, page names and key labels of the **ready-made profiles** (`data/presets/*.json`). They are data and not program
  text, and a person who reads the deck in another language often wants the labels of a key in English (they are the names of programs and
  OBS actions): a translator who wants them otherwise retitles the keys in the panel, or ships a profile of their own. A decision, not a gap.

- the **words on badges** (REC, LIVE, PVW, ON, IN USE, MUTED, REPLAY): they are the marks of broadcast and recording equipment, the same in every
  language, and `src/store/keybadge.cpp` draws them into the key's picture. (The labels of the editor's badge controls are translated.)

**Translated in the files themselves** (not through the catalogue, because the desktop, KDE's notification system and the software centres read them
directly): the desktop entry (`data/org.kde.kdeck.desktop`) and the notification names and descriptions (`data/kdeck.notifyrc`) have `Key[pt_BR]=`
lines; the panel's plugin file (`src/kcm/kcm_kdeck.json`) has `"Description[pt_BR]"` and `"X-KDE-Keywords[pt_BR]"` (the module's name, *Streamdeck*, is a
name and stays); and the AppStream metadata (`data/org.kde.kdeck.metainfo.xml`) has an `xml:lang="pt_BR"` twin after each `<summary>`, `<p>` and `<li>`.
`tst_translations` fails if one of them has no Brazilian Portuguese. A new language adds its own line or twin next to each.

Left in English: the systemd unit's description (systemd does not translate units) and the documents (`README.md`, `docs/`, the changelog).

When a message needs a number or a name, write it as `%1`, `%2` in one whole sentence (`i18n("Could not run %1", program)`) rather than
gluing pieces of English together: word order differs between languages. `tests/tst_translations.cpp` checks, with a catalog made
in the test, that the editor, the importer and the actions library really say what the catalog says.
