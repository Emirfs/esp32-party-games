# ESP32 Party Games — Design

> Türkçe: [design.tr.md](design.tr.md). This English text is the source of truth.

An offline, app-free party game box on an ESP32-S3. Open source (MIT): one
firmware for every board, every add-on optional, so anyone can build it with
the board they have. The UI is English and Turkish: it opens in Turkish when the
phone's language is Turkish, otherwise in English, and players can switch with
the EN/TR buttons.

## 1. Two setups, one firmware

| | **Bare** | **Box** |
|---|---|---|
| Hardware | Any ESP32-S3 (≥ 8 MB flash) + USB-C cable to a phone | Bare + optional add-ons (section 4) |
| Who runs the game | **Admin phone**: picks the game, sets options, starts it, manages timers; shows the public table info (phase, timer, votes) and plays the narration | Same admin phone; the box also shows phase/timer/QR itself and plays narration through its own speaker |
| Players | Their own phones: the secret card (role, night action, vote) | Same |

Rule: the firmware boots without any add-on and every game is playable without
one. Add-ons only enrich the experience; each has a phone fallback.

**Capacity:** 15 Wi-Fi stations (ESP32-S3 SoftAP limit) → 15 phones including the
admin. Three settings make this possible (`firmware/sdkconfig.defaults`):

- The DHCP server hands out 8 addresses by default; the 9th phone joins Wi-Fi but
  gets no IP → `CONFIG_LWIP_DHCPS_MAX_STATION_NUM=16`.
- SoftAP and ESP-NOW share 17 hardware keys; the ESP-NOW default reserves 7 and
  caps SoftAP at 10 → `CONFIG_ESP_WIFI_ESPNOW_MAX_ENCRYPT_NUM=0`.
- One WebSocket per phone plus page-load connections → socket limit 32.

## 2. Admin

- The box starts without an admin. The first phone that taps **"Become admin"**
  in the lobby becomes the admin; the right is bound to that phone's token and
  kept in persistent storage (NVS).
- "The phone the ESP is plugged into" cannot be detected over USB: a phone
  browser cannot talk to the board over USB. In practice the person who plugs
  the cable in is the first to join and becomes admin.
- The admin can also play. Admin controls never reveal hidden information; the
  table view (public information) is a separate tab on the admin's phone.
- Admin rights can be handed to another phone. If the admin phone is lost or
  locked, holding the board's **BOOT button for 5 s** resets the admin (no extra hardware).
- Admin settings: game and rule options, timers, kicking players, Wi-Fi
  password, enabling add-ons and changing their pins.

## 3. Joining

- The box opens the `PartyGames-XXXX` network (WPA2, default password
  `partygames`; the admin can change it). The admin phone (or the OLED) shows a
  Wi-Fi QR code.
- A captive DNS resolves every name to `192.168.4.1`; the phone's "is there
  internet" probe lands on the portal page and the OS opens its sign-in sheet.
- **"Play"** on the portal → the box marks that phone (by MAC) as accepted and from
  then on answers its probes with "online". Goal: the phone stays on the network
  instead of falling back to mobile data. Android's HTTPS probe still fails; the
  resulting "limited connectivity" behaviour is measured in the phase 0 field test.
- One origin: **`http://192.168.4.1`**. Player tokens live in `localStorage`,
  which is per origin, so every link, QR code and redirect uses this address;
  never a hostname.
- No HTTPS → no secure context: Wake Lock, service workers, push and
  `crypto.randomUUID` are unavailable. A silent looping video keeps the screen
  on; randomness comes from `crypto.getRandomValues`.

## 4. Optional add-ons

All off by default; enabled from the admin settings, where their pins can also
be changed. The pins below are defaults for the N16R8 DevKitC-1.

| Add-on | In the game | Without it | Default pins |
|---|---|---|---|
| I2S amp (MAX98357A) + speaker | Narration from the box; recordings in flash | Admin phone plays it | BCLK 4, LRCK 5, DIN 6 |
| WS2812B LED ring (≤ 16 LEDs) | Phase colour, countdown, one LED per player | Admin phone table view | DATA 14 |
| 1.3" OLED SH1106 (I2C) | Wi-Fi QR and address on the box | Admin phone shows the QR | SDA 8, SCL 9 |
| Arcade button | Continue / go to vote; buzzer in quiz games | Admin phone buttons | 10 (to GND, internal pull-up) |
| LiPo + charger/boost board | Power independent of phone OTG; battery level | USB power from the phone | ADC 1 (100k/100k divider) |
| NFC sticker (NTAG215) | Tap to open `http://192.168.4.1` ([how-to](nfc.md)) | QR / typed address | — (passive) |

Pins to avoid: 0/3/45/46 (strapping; 0 = BOOT button, read-only use),
19/20 (USB), 26–32 (flash), 33–37 (octal PSRAM), 43/44 (UART log).

Power: the LED ring can draw 1 A at full brightness, the speaker 0.6 A peaks.
LED brightness is capped at ~20 % in software; with LEDs + speaker a battery is
recommended.

## 5. Architecture

```
firmware/   PlatformIO + ESP-IDF 5.5 (no Arduino, so sdkconfig limits can change)
  src/      wifi_ap, dns_server, http_server, ws_hub (httpd adapter), nvs_store, boot_button
  src/core/ json, hub (sockets ↔ players), room (profiles, lobby, admin, game host), game interface
  src/games/ registry, vampires
  src/host/ host simulator: core/ + games/ over stdin/stdout (UI work without a board)
  test/     native unit tests and bot simulators (`pio test -e native`)
web/        Vite + Preact + TS → one HTML file, gzipped → embedded in the firmware
docs/       design, protocol, field tests, roadmap
```

- **The box is always right.** A phone states an intent (`act`, `vote`); the
  firmware decides validity and outcome. After every state change each phone
  gets only its own view, in full (no diffs; ~2.5 KB per message for 15 players),
  and changes within the same 250 ms share one view.
  Nobody can cheat, and a reconnecting phone recovers with one message.
- **Single-file web:** JS and CSS are inlined; a phone loads the UI over one TCP
  connection (the socket pool is small). The UI is embedded in the firmware, so
  one `.bin` installs everything, also straight from the browser (ESP Web Tools).
- **Game module interface** (`firmware/src/core/game.h`; game logic depends on
  neither Arduino nor ESP-IDF and is tested on a PC). Players are room seats
  (`pid` 0–14), fixed for a whole game, so a game keeps plain pid-indexed state
  that it snapshots with one `memcpy`:

```cpp
class Game {
  virtual const char* setup(PlayerMask players, const json::Value& options) = 0;
  virtual const char* onAction(int pid, const json::Value& msg) = 0;  // error code or nullptr
  virtual void onTimer() = 0;                                          // one phase timer
  virtual const char* adminSkip() = 0;
  virtual void privateView(int pid, json::Writer& out) const = 0;
  virtual void boardView(json::Writer& out) const = 0;                 // table / admin tab
  virtual bool finished() const = 0;
  virtual bool won(int pid) const = 0;
  virtual std::string save() const = 0;                                // snapshot after every phase
  virtual bool load(const uint8_t* data, size_t len) = 0;
};
```

  The room gives the game a `GameHost`: `rng()`, `setTimer(ms)`,
  `phaseChanged()` (snapshot to NVS), `buzz(players, pattern)`, `online(pid)`.
  Adding a game: [add-a-game.md](add-a-game.md).

## 6. Identity and dropouts

- On first visit the phone generates a random id (`localStorage`); the profile
  (name, avatar, colour, stats) is stored on the box in NVS.
- Every connection starts with `hello{id}`; a new socket with the same id closes the old one.
- A socket silent for 15 s is closed (a locked phone stops pinging); the table
  view shows "disconnected". The game does not wait: when time runs out the vote
  counts as "abstain" and the night action as "none".
- Game state is written to persistent storage at every phase change; after a power cut the game resumes.

## 7. WebSocket messages

The single source is [protocol.md](protocol.md): every message, error code and
the full view schema. In short:

| Direction | Messages |
|---|---|
| Phone → box | `hello{id}` · `ping{c}` · `profile{name, avatar, color}` · `ready{on}` · `claimAdmin` · `transfer{pid}` · `kick{pid}` · `settings{wifiPass}` · `restart` · `start{game, options}` · `skip` · `end` · `ack{phaseId}` · `act{phaseId, target}` · `vote{phaseId, target}` |
| Box → phone | `welcome{proto}` · `pong{c}` · `view{seq, view}` · `buzz{p}` · `err{code}` |

`phaseId` rejects late moves; `seq` lets a phone drop stale views. Narration
on the admin phone uses the browser's speech synthesis; the box speaker
(`sound{id}`) comes with the optional add-on in phase 5.

## 8. Vampires & Villagers rules

(Turkish: *Vampir Köylü*; a Werewolf/Mafia-style game.)

**Roles:** Vampire, Villager, Doctor, Seer, and the optional Jester. Later: Hunter, Lovers.

| Players | 5–6 | 7–9 | 10–12 | 13–15 |
|---|---|---|---|---|
| Vampires | 1 | 2 | 3 | 3 |
| Doctor + Seer | 1 + 1 | 1 + 1 | 1 + 1 | 1 + 1 |
| Jester (option, off by default) | – | 1 | 1 | 1 |

**Jester:** with the option on and 7+ players, one villager is dealt the Jester
instead. The jester wins alone if they get lynched: the game ends at that
verdict and everyone else loses. Any other way (killed at night, alive at the
end) the jester loses, whichever side wins. At night the jester marks a suspect
like a villager (the mark counts in the suspicion distribution), the seer sees
them as "not a vampire", and they count among "everyone else" for the vampires'
win. Their role shows like any other: in the verdict (with the reveal option),
to ghosts and at the end.

**Flow:** `LOBBY → ROLE CARD → NIGHT → DAWN → DISCUSSION → VOTE → VERDICT → (NIGHT | RESULT)`

- **Role card:** visible while held down; night starts when everyone taps "Got it".
- **Night:** everyone acts at the same time and **everyone has a task on screen**
  (vampire: victim, doctor: protect, seer: inspect, villager: mark a suspect),
  so touching the screen gives nobody away. Vampires see each other and each
  other's picks live; ties are broken randomly among the tied. A night lasts
  **at least 25 s and at most 60 s**: it waits even if everyone finishes early,
  otherwise its length would be a clue. Every phone vibrates with the same
  pattern at the start and end (on iPhone: screen colour/sound).
- **Resolution order:** doctor's protection → vampires' target (dies unless
  protected) → the seer's private result. The doctor cannot protect the same
  person two nights in a row but may protect themselves.
- **Dawn:** "X died" / "nobody died"; optionally the villagers' suspicion
  distribution (who marked whom is never shown).
- **Discussion:** 3 min by default; the admin can end it early.
- **Vote:** every living player votes for someone or for "nobody"; votes stay
  hidden until everyone has voted, then are shown openly. The player with the
  most votes is lynched; on a tie, one more round among the tied only, and if it
  is still tied nobody is lynched.
- **Verdict:** the lynched player's role is revealed (option, on by default).
- **Win:** a lynched jester wins alone (checked first, at the verdict); the
  village wins when every vampire is dead; the vampires win when living
  vampires ≥ everyone else alive.
- **The dead** become ghosts; with the option on (default) they see every role and cannot interfere.

## 9. Who's the Spy rules

(Turkish: *Casus Kim?*; a word game for 4–15 players.)

**Roles:** one spy, everyone else a civilian. The box picks a category and a
secret word from a built-in bilingual word list (6 categories of 12 words).
Civilians see the category and the word; the spy sees only the category (option,
on by default) or nothing.

**Flow:** `LOBBY → ROLE CARD → CLUES → VOTE → VERDICT → (CLUES | GUESS | RESULT)`

- **Role card:** like Vampires: held down to read, the spy's card has the same
  layout as everyone else's, the clues start when everyone taps "Got it".
- **Clues:** the box draws a random first player among everyone still in (the
  spy included, so being first says nothing) and lists the order around the
  table. Each player says one word or a short sentence about the secret word out
  loud, specific enough to prove they know it but vague enough not to give it
  to the spy; then the table discusses. 3 min by default; the admin can end it early.
- **Vote:** as in Vampires: every player still in votes for someone or for
  "nobody", votes stay hidden until everyone has voted, the most votes is out; a
  tie gets one runoff among the tied, still tied means nobody is out.
- **Verdict:** the voted-out player's role is always revealed. A civilian who is
  out stays at the table and stays quiet.
- **Guess:** if the spy is voted out, they get 30 s to pick the secret word from
  8 words of the category (option, on by default). Right: the spy wins anyway;
  wrong or no answer: the civilians win. The admin cannot skip this phase.
- **Win:** the civilians win when the spy is caught (and misses the guess); the
  spy wins after surviving the set number of rounds (3 by default, 1–5) or when
  only two players are left.

## 10. Who's Most Likely rules

(Turkish: *Kim Yapar?*; a light voting game for 3–15 players, no roles.)

- **Question:** each round the box picks a question not asked yet in this game
  from a built-in bilingual list ("Who is most likely to become famous?").
- **Vote:** everyone secretly picks a player (themselves too). 30 s by default;
  the votes are revealed as soon as everyone has voted.
- **Results:** how many votes each player got and who got the most. Everyone
  who picked a most-voted player (ties included) scores a point: the game
  rewards reading the room.
- **Anonymous by default:** nobody sees who voted for whom, and because a public
  "+1" would give that away, each phone sees only its own points until the end.
  With the option "show who voted for whom" every vote and score is public.
- **End:** after the set number of rounds (10 by default, 3–20) the scores are
  revealed; the highest score wins (ties share the win, nobody wins at 0).

## 11. Impostor Word rules

(Turkish: *Sahtekâr Kelime*; a variant of Who's the Spy for 4–15 players.)

- **Words:** the box picks a pair of similar words from a built-in bilingual
  list (cat/tiger, tea/coffee, 40 pairs). Everyone gets one side of the pair;
  the impostor gets the other side.
- **Nobody knows their role.** The card shows only a word, so the impostor
  believes they are a civilian until their clues start to sound off. Anyone
  may suspect it is them.
- **Clues, vote, verdict, rounds and win:** exactly as in Who's the Spy
  (section 9), with "impostor" for "spy". A voted-out player learns their role.
- **No guess:** a caught impostor loses at once; the civilians win.
- **End:** both words of the pair are revealed.

## 12. Same Mind rules

(Turkish: *Aynı Kafa*; 3–15 players, no roles.)

- **Question:** each round asks for one short thing ("A fruit"), from a
  built-in bilingual list of 40, or typed by the admin (see below).
- **Write:** everyone types an answer (up to 24 characters) without seeing the
  others'. 30 s by default; it ends early once everyone has answered.
- **Reveal:** equal answers are grouped, ignoring case, Turkish letters and
  punctuation ("ELMA!" = "elma"). Everyone in the biggest group scores a point
  (every group tied for biggest scores; a group of one never does).
- **End:** after the set number of rounds (8 by default, 3–15) the highest
  score wins. Answers in different languages do not match.

## 13. Who Wrote It rules

(Turkish: *Kim Yazdı?*; 4–12 players, no roles.)

- **Question:** an open question ("The worst gift you could get"), from a
  built-in bilingual list of 30, or typed by the admin.
- **Write:** everyone types an answer (up to 40 characters). 60 s by default.
- **Guess:** the box shows every answer, shuffled and without names. For each
  answer but your own, pick who wrote it. 60 s by default; it ends early once
  everyone has guessed everything. With fewer than two answers there is
  nothing to guess.
- **Reveal:** each answer with its author and who guessed right; every right
  guess is a point.
- **End:** after the set number of rounds (5 by default, 3–10) the highest
  score wins.

**Typed text (both games):** the box cleans everything a phone types before
anyone else sees it: invalid text is refused, control characters and extra
spaces are removed, and the length is capped. While writing, each phone sees
only its own answer. **The admin's own question:** during writing the admin can
replace the round's question with their own (up to 80 characters); the answers
so far are dropped and the round starts over. The next round goes back to the
built-in list.

## 14. Phases

Phases, tasks and exit criteria live in [roadmap.md](roadmap.md); the launch in [launch-plan.md](launch-plan.md).
