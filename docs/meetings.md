# Calls: muting the microphone and the Meetings profile

Google Meet and Microsoft Teams run in a browser (Microsoft retired Teams' own Linux client) and Slack is an Electron application. None of them lets
another program read *whether you are muted in the call*, so KDeck does two things that work from outside: it mutes the **system's** microphone
and speakers, which can be read back, and it sends each program's **own keyboard shortcuts** to the window that has the focus.

## Mute keys for the system (every program at once)

Two key actions, in the key editor under *Microphone: mute or unmute* and *Speakers: mute or unmute* (`{"type": "audio", "op": "micmute"}` and
`"speakermute"` in `deck.json`):

- they mute or unmute **every** real microphone, or every pair of speakers, through PipeWire (not only the default device: a call may be on a USB
  microphone while the default is the laptop's). The key shows *muted* only when all of them are, and a press mutes all when any is live. Every
  program is muted at once, whichever window has the focus, and that is the whole point: the key works in the middle of a call even when Meet, Teams or Slack is not in front;
- the key **shows the state**. Give the key a second look (Look 2), and it is shown while muted and the first look otherwise. A look with a badge
  and nothing else keeps the key's label and picture and puts a red **MUTED** strip over them (see [obs.md](obs.md) for badges). It also follows
  a mute made elsewhere: a keyboard's mute key, the volume applet, another program. KDeck looks at the sound system only while a key of the profile
  uses it;
- a key that does this cannot also *show its next look when pressed* (the two would fight); the editor and the file both refuse that combination;
- it needs **`pactl`** (it lists the devices and sets their mute, and tells KDeck about changes at once; without it the keys use **`wpctl`**,
  WirePlumber's tool, on the default device only, and KDeck asks again every few seconds). A failure shows as a notification with the program's own words.

Meet notices a muted system microphone and says so ("Your microphone is muted"), but its own mute button is not the one that moved: the key and the
call can disagree about which of them did it. That is the price of not needing anything inside the browser.

## The Meetings profile

*Meetings* is one of the ready-made profiles (*Load* or *Add pages* on the Deck tab). A home page with **Mic** and **Speakers** and the logos of Meet,
Teams and Slack (press one to see that program's keys, **hold** it to open the program: Meet and Teams in the browser, Slack as an application), and three
pages that come up **by themselves** when that call's window has the focus
(rules on the Applications tab, matched by the *title* of the browser window for Meet, Teams and Slack in a browser, and by the application for the Slack
application):

| Page | Rule | Keys (besides Mic and Speakers) |
|---|---|---|
| Google Meet | window title starts with `Meet - ` (or with an en dash), or is `Google Meet` (the installed web app's window) | Camera `Ctrl+E`, Hand `Ctrl+Alt+H`, Mute Meet `Ctrl+D` |
| Microsoft Teams | window title contains `Microsoft Teams` | Camera `Ctrl+Shift+O`, Hand `Ctrl+Shift+K`, Mute Teams `Ctrl+Shift+M`, Leave `Ctrl+Shift+H` |
| Slack | the `slack` (or `com.slack.Slack`) application, or a window title containing `- Slack` (Slack in a browser) | Huddle start or end `Ctrl+Shift+H`, Huddle mic `Ctrl+Shift+Space` |

These are the shortcuts the programs list in their own help ([Meet](https://support.google.com/a/users/answer/9896256),
[Teams](https://support.microsoft.com/en-us/accessibility/teams/keyboard-shortcuts-for-microsoft-teams),
[Slack](https://slack.com/help/articles/201374536-Slack-keyboard-shortcuts)). Things to know:

- the keys send the shortcut to **the window that has the focus**: the program's keys only work while its window is in front. The Mic and
  Speakers keys do not have that limit;
- the title rules depend on what the browser puts in the window title, which Google and Microsoft may change: if a page does not come up by
  itself, look at the title of the window and change the rule on the Applications tab. The home page has a key for each page by hand;
- Teams' web app has no shortcut for the camera (`Ctrl+Shift+O` is the desktop apps'), so that key may do nothing there;
- Meet has no shortcut for leaving a call, so there is no Leave key on its page (closing the tab would leave, but could also close something else);
- the keys and pages are ordinary ones: rename, move or delete them in the panel.

## What is not possible from outside

Reading the call's own state (am I muted *in Meet*, is my camera on) or Teams' presence needs the program's cooperation: a browser extension for
Meet and Teams, or Microsoft Graph (an Azure app registration an administrator has to allow) for presence. KDeck does neither.
