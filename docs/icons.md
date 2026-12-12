# The icons KDeck ships

A key's picture is a file or an icon of the desktop's theme (`theme:name`, with `|` for fallbacks: `theme:kdeck.mic|audio-input-microphone` uses the first
one the theme has). The ready-made profiles use these icons that KDeck installs into the theme, so they are there for every key you make as well. (The key
editor's *Icon…* button opens KDE's own icon chooser; whether it lists these is up to the desktop's icon loader. If it does not, type the name in the **Icon
name** field under it, such as `kdeck.home` (or a chain, `kdeck.home|go-home`); it shows the name of the icon the key has, and the same goes for the large cell.
The profile file has it as `"icon": "theme:kdeck.home"`.)

| Names | What they are |
|---|---|
| `kdeck.mic`, `kdeck.speakers`, `kdeck.camera`, `kdeck.hand`, `kdeck.leave`, `kdeck.headset`, `kdeck.home` | a consistent set of light glyphs for the black keys (the hang-up is red) |
| `kdeck.obs_studio`, `kdeck.google_meet`, `kdeck.microsoft_teams`, `kdeck.slack` | the marks of the programs the Meetings and OBS profiles control |
| `kdeck.obs_folder` | a folder with the OBS Studio mark on it, the picture of the OBS profiles' folder keys |

The names have **no dash** on purpose: the desktop's icon loader falls back from a name with a dash to the part before it (`kdeck-obs-studio` to `kdeck-obs`
to `kdeck`, which is KDeck's own icon), so where an icon was not installed the key showed the application's icon and never reached the next name of its chain.

An icon whose name starts with `kdeck.` is drawn as it is. Other theme icons that are dark and have no colour (Breeze's, on a light theme) are
lightened so that they show on the black key; these were drawn for it already, and the OBS mark has to stay a dark disc.

A profile may name the picture its folder key gets when it is added with *Add pages* (`"icon": "theme:kdeck.obs_folder|folder"` at the top of the profile);
the OBS profiles have a folder with the OBS mark, Meetings a headset, and without one the key shows the theme's folder. To put one on a key you already have, give
the key the icon `theme:kdeck.obs_folder` (or any of the names above) in the editor.

## Where they come from, and their licences

- **The glyphs** are Google's [Material Symbols](https://github.com/google/material-design-icons) (rounded, filled), under the **Apache License 2.0**
  (`LICENSES/Apache-2.0.txt`), recoloured light.
- **The marks** are **trademarks of their owners** (the OBS Project, Google, Microsoft, Slack Technologies). The artwork is classed as not copyrightable
  (simple shapes; public domain) by Wikimedia Commons, where the files come from, and is there only to identify the programs that the profiles control. KDeck
  is not affiliated with them. They are **not** under the licence of KDeck's code (`LICENSES/LicenseRef-Trademark-Logo.txt`), and their owners' brand
  guidelines apply to any use of them. The OBS mark is simplified, with the same shapes, because Qt's SVG renderer does not draw the original's clip paths.

The files are in `data/icons/keys` and `data/icons/logos`; `tst_bundledicons` checks that they are plain pictures (nothing that runs or is fetched), that the
glyphs draw light and the marks keep their colours.
