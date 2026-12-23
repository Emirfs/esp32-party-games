# NFC sticker how-to

> Türkçe: [nfc.tr.md](nfc.tr.md). This English text is the source of truth.

An NFC sticker on the box lets a player tap their phone to open the game
instead of scanning a QR code or typing the address. It is a passive add-on
(see [design §4](design.md#4-optional-add-ons)): no wiring, no firmware, no
setting to enable. You write it once with a free phone app.

## 1. Which sticker

- **NTAG215** is the recommended chip; **NTAG213** and **NTAG216** work the
  same way. Any of them is NFC Forum Type 2 and readable by Android and iPhone.
- Capacity is not a concern: the record below is about 20 bytes, and even an
  NTAG213 has 144 bytes of user memory.
- Plain paper/PET stickers stop working on metal. If the enclosure is metal (or
  the sticker sits over a large ground plane), use an **on-metal** (anti-metal,
  ferrite-backed) sticker.
- A round 25–30 mm sticker is a good size; smaller antennas need a more
  precise tap.

## 2. Write the address

The record must be exactly **`http://192.168.4.1`**: one origin, never a
hostname, never `https` (see [design §3](design.md#3-joining)). Another
address opens a different origin, so the player's token in `localStorage`
is not found and they show up as a new player.

1. Install a free NFC writer app: **NXP TagWriter** or **NFC Tools** (both on
   Android and iPhone). Writing on iPhone needs an iPhone 7 or newer.
2. Create a new record of type **URI / URL / Link**.
3. Enter `http://192.168.4.1`. If the app has a prefix menu, pick `http://`
   and type only `192.168.4.1`; check that it did not add `www.` or a
   trailing path.
4. Write it to the sticker by holding the phone on it until the app confirms.
5. Tap the sticker with another phone to check it, then (optional) **lock the
   tag read-only** in the app so nobody can overwrite it. Locking is
   permanent: a locked sticker cannot be rewritten, only replaced.

## 3. Where to stick it

- On the outside of the box, near the board label or the Wi-Fi QR code, so
  players look in one place.
- Away from metal, the battery and the board's ground plane; a few millimetres
  of plastic or a spacer between them helps.
- Phones read NFC at different spots: most Android phones in the middle of
  the back, iPhone at the top edge. A label such as "tap here" next to the
  sticker saves fumbling.

## 4. What happens when a player taps

| | On the box's Wi-Fi | Not on the box's Wi-Fi |
|---|---|---|
| Android (NFC on, screen unlocked) | Opens `http://192.168.4.1` in the default browser | Browser opens, page does not load |
| iPhone XS or newer | Banner/notification; tap it to open Safari | Safari opens, page does not load |
| iPhone 7 – X | No background reading; scan with an NFC app (to be confirmed) | Same |

- The sticker carries only the address; it does not join the network. A
  player who is not yet on `PartyGames-XXXX` joins first with the Wi-Fi QR
  code (admin phone or OLED), then taps again.
- To be confirmed in the field: whether the browser opened from a tap behaves
  differently from the captive portal sign-in sheet, and how Android's
  "limited connectivity" state (design §3) affects it.

## 5. Optional: a Wi-Fi sticker

A second sticker can hold a **Wi-Fi record** (WSC, `application/vnd.wfa.wsc`;
NFC Tools and TagWriter can write one) with the SSID `PartyGames-XXXX` and
the WPA2 password.

- Android can join from such a record; the exact prompt differs by vendor
  (to be confirmed per phone).
- iPhone does **not** read Wi-Fi NFC records natively; iPhone players use the
  Wi-Fi QR code.
- If the admin changes the Wi-Fi password, the sticker has to be rewritten, so
  do not lock it.
- Keep it as a separate sticker: a phone usually acts on only the first record
  of a tag (to be confirmed).
