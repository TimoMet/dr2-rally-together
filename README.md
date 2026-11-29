# Rally Together for DiRT Rally 2.0

**Race your friends on the same stage, at the same time.** DiRT Rally 2.0's own rally multiplayer only compares times: you never see anyone. Rally Together turns a rally stage into a rallycross race, so every car is on the road together, with collisions, resets onto the road, and your co-driver reading the pace notes. It can also mix car classes (rally cars in rallycross and the other way round).

Rally Together builds on the idea of the ACAT ("Any Car, Any Track") mod by MC (2020-2021). It is a rewrite as a small plugin loaded by the game (no Cheat Engine, no trainer window) that goes further: the event switches by itself without editing its settings, the co-driver reads the pace notes, you get the rally progress bar and pace note icons, you are not disqualified for a missing joker lap, you can choose ghost mode, and a banner shows what is on.

> **Status**: works in solo against the AI, and in a first private multiplayer test (two players, collisions and ghost mode OK).

> Only use it in **Custom events** and **private sessions** you host. The plugin turns itself off outside Custom and Time Trial, so it does not affect dailies, career, leagues or Racenet.

## Features

| Key | Feature |
|---|---|
| **F5** | **Mixed car classes**: pick rally cars for a rallycross event, or rallycross cars for a rally event. |
| **F6** | **Rally → RX**: a rally stage becomes a rallycross race. The plugin forces the event type to rallycross and sets up each stage as an RX final. It also sets the lap count (1 by default). |
| | **Resets on the road**: in Rally → RX mode, a reset puts the car back on the road instead of the start line. |
| | **Pace notes**: in Rally → RX mode on a stage, the co-driver reads the stage's pace notes in place of the RX spotter. |
| | **Rally HUD**: the game's own stage progress bar (every car on it) and the co-driver's pace note icons (experimental). |
| | **Solid cars**: other cars stay solid, the game only ghosts them on a start-grid overlap or a respawn. |
| | **No joker DSQ**: rallycross requires one joker lap and disqualifies you at the finish without it. A stage has no joker, so in Rally → RX mode this rule is off (also on real RX circuits while F6 is on). |
| **F8** | **Ghost mode** (choose it in the menu, before the race): the other cars are transparent and you drive through them. |
| **F7** | Show or hide the **status banner** at the top of the screen. It is visible in the menus, hidden during a race, and shown for a few seconds when you press F5 or F6. |

A short rising beep means "on", a falling beep means "off", and a low beep means "refused" (you are not in Custom or Time Trial).

## Compatibility

- Tested with DiRT Rally 2.0, Steam version **1.18.130** (`dirtrally2.exe` SHA-1 `52e0d34ed0ff3bec5a7d0774bffdbdd95334ec05`). A later game update may break it.
- Windows, and Linux through Proton (tested with Proton Experimental and DXVK).
- The plugin looks for the game code it needs by byte signature and checks the original bytes before patching. If the game is a different version, it leaves out what it cannot find and writes the reason in `RallyTogether.log`. Some features are tied to build 1.18.130 and turn themselves off on any other build: the rally HUD (progress bar, pace note icons), solid cars / ghost mode, the automatic switch of Custom events, and race detection (banner hidden during races).

## Installation

Download the latest zip from the [Releases](https://github.com/TimoMet/dr2-rally-together/releases) page, then copy two files into the game folder (next to `dirtrally2.exe`):

- `dinput8.dll`
- `RallyTogether.ini`

**Linux / Proton only**: in Steam, open the game's *Properties → Launch Options* and set:

```
WINEDLLOVERRIDES="dinput8=n,b" %command%
```

**Ultimate ASI Loader users**: rename `dinput8.dll` to `RallyTogether.asi` and put it with `RallyTogether.ini` in the folder your loader reads.

To uninstall, delete the two files.

### Playing together

Every player in the session installs the plugin. Before the race, **every player sets the same switches**: F6 on, and F8 the same for everyone. The settings are **not synchronised** between players: each game computes the contacts between its own car and the others, so ghost mode on one side only gives one-sided collisions. Resets, pace notes and the HUD are handled on each player's own machine.

## How to use

1. Start the game, then go to **Custom**.
2. Press **F6**. The banner shows `Rally → RX: ON`.
3. Optionally press **F8** for ghost mode.
4. Create a **rally** event (any stage) and start it: it runs as rallycross.

## Settings (`RallyTogether.ini`)

| Key | Default | Meaning |
|---|---|---|
| `Enabled` | 1 | 0 turns the plugin off. |
| `KeyCars`, `KeyRallyToRX`, `KeyOverlay` | 116, 117, 118 | Keys, as Windows virtual-key codes (F5, F6, F7). |
| `Laps` | 1 | Laps forced when a rally stage becomes rallycross (0 = let the game decide). |
| `FixResets` | 1 | Reset onto the road in Rally → RX mode. |
| `CarsAtStart`, `RallyToRXAtStart` | 0 | Turn F5 / F6 on at launch. |
| `Sound` | 1 | Beeps. |
| `Overlay` | 1 | Status banner. |
| `PaceNotes` | 1 | Co-driver pace notes in Rally → RX mode. |
| `PaceNoteIcons` | 1 | Pace note icons in Rally → RX mode. |
| `GameProgressBar` | 1 | The game's stage progress bar in Rally → RX mode. |
| `ProgressBar` | 0 | The mod's own simple progress bar instead. |
| `ForceCollisions` | 1 | Solid cars in Rally → RX mode. |
| `GhostKeepMask` | 641 | Ghost reasons the game may still use (decimal bit mask). |
| `KeyGhosts`, `GhostsAtStart` | 119, 0 | F8 ghost mode key, and ghost mode at launch. |

## Known issues

- **Solo with AI**: the start uses the stage's rally start grid (a single line of 3 slots), and an AI car can spawn inside yours.
- **RX spotter**: on a stage the spotter is replaced by the co-driver, so its calls (laps, positions) are gone.

## How it works

- `src/plugin.c`: proxy `dinput8.dll`, signature scanning, code hooks, key handling.
- `src/overlay.c`: the status banner. It hooks DXGI `Present` through the swap chain vtable and draws text with `ID3D11DeviceContext1::ClearView` rectangles, so it needs no shaders and touches no pipeline state.
- `asm/`: source of the small x64 routines the plugin injects.

Some findings, for the curious:
- The Custom event copy loop is where the event type (`+0x18`) and the RX stage type of each stage descriptor (`+0x28`: 1 invalid, 2 qualifier, 3 semi-final, 4 final) are forced. A rally route keeps "invalid" unless it is changed.
- Race monitors come from game data. The RX list has `AudioSpeechSpotterMonitor` where the rally list has `CodriverMonitor`; the plugin swaps the name at creation time when the route is point-to-point.

## Building

Needs a MinGW-w64 cross-compiler (Fedora: `mingw64-gcc`).

```sh
./build.sh
```

The output goes to `build/` (`dinput8.dll`, `RallyTogether.asi`, `RallyTogether.ini`).

## License

[MIT](LICENSE). Not affiliated with Codemasters or EA.

## Credits

- MC, author of the original ACAT mod for DiRT Rally 2.0, for the idea and the first event-type patch.
- Made with the help of Claude (Anthropic).
