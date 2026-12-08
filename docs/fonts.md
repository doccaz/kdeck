# D200 label fonts

The deck draws key labels itself, in one face. `FontName` is the family name Studio sends. It is not a font installed on this computer, and not the filename of a font file.

Source: Ulanzi Studio 3.4.16 (`Win_Ulanzi_Studio_V3.4.16.20261117.exe`). The list is a run of C strings in `UlanziDeck.exe`, immediately after `alignTop.png`. The faces are Qt resources at `:/UlanziDeck/resource/fonts/`. `Config/setting.json` only stores the current choice; the default there is Source Han Sans SC. Only that name is verified to draw a label on this D200. The other names are what this Studio build offers.

Send the `FontName` column. The resource name is only where the face lives inside Studio.

| FontName | Resource in UlanziDeck.exe |
|---|---|
| Source Han Sans SC | `SourceHanSansSC-Regular-2.otf` |
| FZShuSong-Z01 | `FangZhengShuSong-GBK-1.ttf` |
| DejaVu Sans | `DejaVuSans.ttf` |
| Bareona | `Bareona-2.ttf` |
| Crimson Text | `CrimsonText-Italic-4.ttf` |
| Magiera | `Magiera-Script-2.ttf` |
| Syke | `Syke-Italic-2.otf` |

The name tables inside the Magiera and Syke files say "Magiera Script" and "Syke Italic". The combo, and therefore `FontName`, uses the short names in the table.

`Roboto-Regular-14.ttf` is in the same resource folder. Studio uses it for some of its own widgets. It is not in the label list.

Firmware 5.3.1 on this D200 draws the same face for `Source Han Sans SC`, `Crimson Text`, `Syke` and `Bareona`. The name was sent both in `0x000B` and, the way Studio does it, as `ViewParam[0].Font` on every key, and the page was uploaded again. `Weight` is sent the same way (Studio's own value is 80, and the page plugin ships 50) and the drawn strokes do not change. Size and color do. The font files above are inside Studio, loaded there for its own preview. They are not on the device.

Key labels are now drawn into the key pictures by the host (see `docs/protocol.md`), because the firmware pins its own text to the bottom edge and has no spacing field. The face of those painted labels is the host font, the same one used for the large-cell label. `FontName` and `Weight` are still sent, and still do not select a face or a weight.
