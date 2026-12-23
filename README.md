# ESP32 Party Games

**English** · [Türkçe](README.tr.md)

**Jackbox-style party games with no app and no internet, on a $5 ESP32.**

[![Flash from browser](https://img.shields.io/badge/Flash_from_browser-ESP32--S3-a78bfa?style=for-the-badge)](https://emirfs.github.io/esp32-party-games/)
[![CI](https://github.com/Emirfs/esp32-party-games/actions/workflows/ci.yml/badge.svg)](https://github.com/Emirfs/esp32-party-games/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

![Four phone screens from a game of Vampires & Villagers: the lobby with ready players, the vampire's role card, the night's victim pick and the news at dawn](docs/media/hero.png)

The board opens its own Wi-Fi; everyone at the table joins it and plays in the
phone browser. Six games so far: **Vampires & Villagers** (Werewolf/Mafia-style)
for 5–15 players; two word games for 4–15, **Who's the Spy** and **Impostor
Word**; **Who's Most Likely**, a quick voting game for 3–15; and two games of
typed answers, **Who Wrote It** (4–12) and **Same Mind** (3–15). Roles, secret words, night moves and
votes live on the box, so nobody can peek and nobody
needs to be the narrator. The UI speaks English, Turkish and German.

## Quick start (2 minutes)

1. **Flash.** Plug an ESP32-S3 board (≥ 8 MB flash) into a computer, open the
   [browser flasher](https://emirfs.github.io/esp32-party-games/) in Chrome or
   Edge and click **Install**. Prefer the command line? Grab the `.bin` from
   [Releases](https://github.com/Emirfs/esp32-party-games/releases/latest) and run
   `esptool.py --chip esp32s3 write_flash 0x0 esp32-party-games-<version>.bin`.
2. **Join the Wi-Fi.** Power the board from a phone (USB-C OTG) or a power bank.
   On every phone join `PartyGames-XXXX` with password `partygames`; the sign-in
   page opens by itself, or open `http://192.168.4.1`.
3. **Become admin.** Everyone picks a name, avatar and colour. The first phone to
   tap **Become admin** runs the game; it also shows a Wi-Fi QR code for late
   arrivals. Admin phone lost? Hold the board's BOOT button for 5 seconds.
4. **Play.** Players tap **I'm in**; the admin picks a game, sets the options
   and taps **Start**.

## How to play Vampires & Villagers

- **Roles:** vampires (1–3 depending on the player count), a doctor, a seer and
  villagers. Hold your role card to peek at it.
- **Night:** everyone plays at once and every screen has a task (vampires pick a
  victim, the doctor protects, the seer inspects, villagers mark a suspect), so
  tapping your phone gives nothing away. Vampires see each other's picks live.
- **Dawn:** the box tells who died, if anyone.
- **Discussion and vote:** argue, then everyone votes in secret; the votes are
  revealed together and the top suspect is lynched. A tie gets one runoff.
- **Win:** the village wins when every vampire is dead; the vampires win when
  they are at least as many as everyone else.
- Dead players become ghosts and (by default) see every role.

Full rules: [docs/design.md §8](docs/design.md#8-vampires--villagers-rules).

## How to play Who's the Spy

- **Secret word:** everyone gets the same word, except the spy, who only sees
  its category. Hold your card to read it.
- **Clues:** going round the table from a random first player, everyone says one
  word or a short sentence about the word: enough to show you know it, not
  enough for the spy to guess it. Then discuss.
- **Vote:** everyone votes in secret; whoever gets the most votes is out and
  their role is revealed.
- **Win:** catch the spy and the civilians win, unless the spy then picks the
  secret word out of 8 choices. The spy wins by surviving 3 rounds (an option)
  or when only two players are left.

Full rules: [docs/design.md §9](docs/design.md#9-whos-the-spy-rules).

## How to play Who's Most Likely

Each round a question appears ("Who is most likely to become famous?") and
everyone secretly picks a player. The votes are revealed together; everyone who
picked the most-voted player scores a point. Votes are anonymous by default, so
the scores stay hidden until the end. Full rules:
[docs/design.md §10](docs/design.md#10-whos-most-likely-rules).

## How to play Impostor Word

Like Who's the Spy, but the impostor gets a word too: a similar one (cat and
tiger), and nobody is told who the impostor is, not even the impostor. Give
clues, listen for the one that sounds off, and vote. Full rules:
[docs/design.md §11](docs/design.md#11-impostor-word-rules).

## How to play Same Mind and Who Wrote It

- **Same Mind:** the box asks for something short ("A fruit"), everyone types an
  answer, and everyone who wrote the most common answer scores.
  [Rules](docs/design.md#12-same-mind-rules).
- **Who Wrote It:** everyone answers an open question in writing, then guesses
  who wrote each of the anonymous answers. [Rules](docs/design.md#13-who-wrote-it-rules).
- In both, the admin can swap any round's question for their own.

## Hardware: bare or box

| | **Bare** | **Box** |
|---|---|---|
| Hardware | Any ESP32-S3 board (≥ 8 MB flash), USB-C cable to a phone | Bare + any of: speaker, LED ring, OLED, button, LiPo battery, NFC sticker |
| Game host | The admin phone (usually the one powering the board) runs the game: start, timers, settings | Same, plus the box shows phase/timer/QR and plays narration itself |
| Firmware | Same binary | Same binary; each add-on is switched on in the admin settings |

Every add-on is optional and has a phone fallback; the game never requires one.
Reference board: ESP32-S3 N16R8 (DevKitC-1).

## Build from source

Requirements: [PlatformIO Core](https://platformio.org/install/cli) running on
Python 3.13 or older (its ESP-IDF builder cannot install its Python packages on
3.14 yet), Node.js 20+.

```sh
cd firmware
pio run -t upload      # builds web/ first, embeds it, flashes the board
pio device monitor
pio test -e native     # game logic unit tests and the bot simulator on your PC
```

## UI development without a board

The host simulator runs the same `core/` and `games/` code as the box on your PC:

```sh
cd firmware && pio run -e host
cd ../web && npm run sim                       # terminal 1: simulator + WebSocket bridge
PG_BOX=http://localhost:7420 npm run dev       # terminal 2, in web/: UI with hot reload
```

(PowerShell: `$env:PG_BOX="http://localhost:7420"; npm run dev`.) Every player
needs its own tab with its own `?dev=` name, e.g. `http://localhost:5173/?dev=ada`,
`?dev=bob`, … (without it all tabs share one player id). Against a real
board instead: join its Wi-Fi from your PC and run `npm run dev` in `web/`.

## Documentation

- [docs/protocol.md](docs/protocol.md) — WebSocket protocol and view schema
- [docs/add-a-game.md](docs/add-a-game.md) — add your own game
- [CONTRIBUTING.md](CONTRIBUTING.md) — setup, rules, tests, pull requests
- [docs/roadmap.md](docs/roadmap.md) — phases, tasks and status
- [docs/design.md](docs/design.md) — design, add-on plan and game rules

## Languages

The UI opens in the phone's language when that is Turkish or German and in
English otherwise; the EN/TR/DE buttons switch it. Strings live in `web/src/i18n.ts`.
Docs are written in English; guides and rules have Turkish translations next to
them (`*.tr.md`).

## License

MIT — see [LICENSE](LICENSE).
