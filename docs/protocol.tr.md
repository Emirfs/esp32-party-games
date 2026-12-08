# WebSocket protokolü v1

> English: [protocol.md](protocol.md). Esas metin İngilizcedir; bu sayfa onun çevirisidir.

Her telefon için `ws://192.168.4.1/ws` adresinde bir WebSocket, JSON metin
çerçeveleri; telefondan gelen mesaj en çok 1024 bayt. Her mesajın bir tür alanı
`t` vardır. Firmware tarafı `firmware/src/core/` içindedir (`hub.cpp`,
`room.cpp`, `games/*`); `firmware/src/ws_hub.h` içindeki özet ve
`web/src/connection.ts` içindeki istemci bu dosyayla aynı commit'te değişir.

**Kutu her zaman haklıdır.** Telefon yalnızca bir niyet bildirir; kutu onu
denetler ve her durum değişiminden sonra her telefona kendi eksiksiz `view`'ini
gönderir. Fark (diff) yoktur: yeniden bağlanan telefon tek mesajla toparlanır.

**Oyuncu kimlikleri.** Telefonun `clientId`'si (rastgele,
`[A-Za-z0-9_-]{1,23}`, `localStorage` içinde `pg.clientId` olarak saklanır) bir
sırdır: onu bilen o oyuncudur. Başka telefonlara asla gönderilmez. Diğer herkes
oyuncunun herkese açık `pid`'ini (oda koltuğu 0–14) görür.

## Bağlantı

| Telefon → kutu | Anlamı |
|---|---|
| `{"t":"hello","id":"<clientId>"}` | Her soketteki ilk mesaj. Aynı kimlikle açılan ikinci soket eskisini kapatır. |
| `{"t":"ping","c":<ms>}` | 3 sn'de bir. 15 sn sessiz kalan soketi kutu kapatır. |

| Kutu → telefon | Anlamı |
|---|---|
| `{"t":"welcome","proto":1}` | hello'ya yanıt; ardından bir `view` gelir. |
| `{"t":"pong","c":<ms>}` | `c`'nin yankısı. |
| `{"t":"view","seq":<n>,"view":{…}}` | Telefonun tüm durumu. `seq` artar; son alınandan küçük `seq`'li görünümü atın. |
| `{"t":"err","code":"<code>"}` | Son istek reddedildi; hiçbir şey değişmedi. |
| `{"t":"buzz","p":[<ms on>,<ms off>,…]}` | Şimdi titre (iPhone: ekranı yakıp söndür). |

`hello`'dan önce gelen mesajlar, ping'ler de dahil, `err` `hello_first` alır;
telefon bunun üzerine `hello`'yu yeniden gönderir (hello'su kaybolmuştur, ör. kutu yeniden başladı).

## Lobi ve yönetici istekleri

| Mesaj | Kim | Etkisi |
|---|---|---|
| `{"t":"profile","name":"Ada","avatar":"🦊","color":3}` | herkes | Profili oluşturur ya da düzenler ve odaya katılır. Ad 1–16 karakter, avatar tek emoji (≤ 16 bayt), renk 0–11. |
| `{"t":"ready","on":true}` | üye, lobi | "Sonraki oyunda varım". |
| `{"t":"claimAdmin"}` | üye | Yalnızca kutunun yöneticisi yokken. |
| `{"t":"transfer","pid":3}` | yönetici | Yönetici yetkisini 3 numaralı üyeye devreder. |
| `{"t":"kick","pid":3}` | yönetici, lobi | 3 numaralı üyeyi odadan çıkarır (yeniden katılabilir). |
| `{"t":"settings","wifiPass":"…"}` | yönetici | Yeni Wi-Fi şifresi (8–63 yazdırılabilir ASCII karakter), yeniden başlatmadan sonra geçerli olur. |
| `{"t":"restart"}` | yönetici | Kutuyu yeniden başlatır. |
| `{"t":"start","game":"vampires","options":{…}}` | yönetici, lobi | Hazır olan tüm üyelerle bir oyun başlatır. |
| `{"t":"skip"}` | yönetici, oyun | Kuralların izin verdiği yerde mevcut fazı erken bitirir. |
| `{"t":"end"}` | yönetici, oyun | Lobiye döner. Biten oyun istatistiklere sayılır, yarıda kesilen sayılmaz. |

## Oyun istekleri

`phaseId` mevcut görünümden alınır; eskimiş olan `err` `late` alır.

| Mesaj | Etkisi |
|---|---|
| `{"t":"ack","phaseId":n}` | Rol kartında "Gördüm". |
| `{"t":"act","phaseId":n,"target":pid}` | Vampir Köylü: gece seçimi (görev türü rolden anlaşılır), gece bitene kadar değiştirilebilir. Casus Kim?: yakalanan casusun tahmini, `target` bir kelime dizinidir. |
| `{"t":"vote","phaseId":n,"target":pid}` | Oy; `-1` = kimse. Oylar açıklanana kadar değiştirilebilir. |

## Hata kodları

`hello_first`, `bad_msg`, `no_profile`, `bad_name`, `bad_avatar`,
`bad_color`, `room_full`, `not_admin`, `admin_taken`, `bad_pid`, `in_game`,
`no_game`, `bad_game`, `too_few`, `too_many`, `bad_pass`, `late`,
`bad_target`, `not_allowed`.

## Görünüm

*İsteğe bağlı* diye işaretlenmedikçe her anahtar her zaman vardır.

```jsonc
{
  "me": 2,                 // my pid, -1 = not a member yet (show the profile screen)
  "profile": {"name": "Ada", "avatar": "🦊", "color": 3, "played": 4, "won": 2},  // or null
  "admin": 0,              // admin's pid, -1 = nobody (offline admins keep it)
  "isAdmin": false,
  "full": false,           // room has 15 members; a new profile is refused
  "players": [             // room members, by pid
    {"pid": 0, "name": "Ada", "avatar": "🦊", "color": 3, "online": true, "ready": true, "inGame": false}
  ],
  "games": [{"id": "vampires", "min": 5, "max": 15}, {"id": "spy", "min": 4, "max": 15}, {"id": "likely", "min": 3, "max": 15}, {"id": "impostor", "min": 4, "max": 15}],
  "endsIn": 23000,         // ms left on the game's phase timer, -1 = none
  "box": {"ssid": "PartyGames-1A2B", "wifiPass": "partygames"},  // optional: admin only
  "game": {…},             // optional: a game exists (running or finished); the game's private view
  "board": {…}             // optional: admin, or a member who is not in the game; public table view
}
```

Kod bloklarındaki yorumlar İngilizce kaynakla birebir aynı tutulur. Kısaca:
`me` benim pid'im (-1 = henüz üye değil, profil ekranını göster); `profile` ya
da `null`; `admin` yöneticinin pid'i (-1 = kimse; çevrimdışı yönetici yetkisini
korur); `full` odada 15 üye var, yeni profil reddedilir; `players` pid'e göre
oda üyeleri; `endsIn` oyunun faz zamanlayıcısında kalan ms (-1 = yok); `box`
isteğe bağlı, yalnızca yöneticiye; `game` isteğe bağlı, bir oyun varsa (sürüyor
ya da bitmiş) oyunun özel görünümü; `board` isteğe bağlı, yöneticiye ya da
oyunda olmayan üyeye herkese açık masa görünümü.

Ekran görünümden çıkar: `me == -1` → profil; `game` var ve `game.seated` →
oyun ekranları; aksi halde lobi (başkaları oynarken `board` ile birlikte).

## Vampir Köylü (`"vampires"`)

Kurallar: [design.tr.md §8](design.tr.md#8-vampir-köylü-kuralları). 5–15 oyuncu.

Başlatma ayarları (eksik ya da aralık dışı → varsayılan):

| Ayar | Varsayılan | Aralık |
|---|---|---|
| `revealRole` (linç edilen oyuncunun rolü gösterilir) | `true` | bool |
| `ghostsSeeRoles` | `true` | bool |
| `suspicion` (şafakta köylülerin şüphe sayıları gösterilir) | `true` | bool |
| `discussionSec` | `180` | 30–600 |
| `voteSec` | `60` | 20–180 |

Fazlar: `role` → `night` → `dawn` → `discussion` → `vote` → `verdict` → `night`
… → `end`. Eşit biten oylama `vote` → `verdict` (`runoff: true` ile) → `vote`
(2. tur) → `verdict` şeklinde ilerler. Roller: `vampire`, `villager`, `doctor`,
`seer`. Süreler: rol kartı ≤ 90 sn, gece 25–60 sn, şafak 8 sn, tartışma ve oylama
ayarlardan, hüküm 8 sn. Yöneticinin `skip`'i `night` ve `end` dışındaki her fazda çalışır.

Özel görünüm (`game`):

```jsonc
{
  "id": "vampires",
  "phase": "night",        // role | night | dawn | discussion | vote | verdict | end
  "phaseId": 7,
  "round": 2,              // night number, 1-based
  "seated": true,          // false: spectator (only id/phase/phaseId/round/seated/players/winner)
  "options": {"revealRole": true, "ghostsSeeRoles": true, "suspicion": true, "discussionSec": 180, "voteSec": 60},
  "players": [             // everyone in the game
    {"pid": 0, "alive": true, "role": "vampire"}   // "role" only when this phone may know it
  ],
  "role": "seer",          // seated only: my role
  "alive": true,           // seated only
  "acked": false,          // role phase: did I tap "Got it"
  "ackCount": 3, "ackTotal": 7,  // role phase
  "task": {"kind": "inspect", "targets": [0, 1, 4], "pick": -1},  // night, alive: kill | protect | inspect | suspect
  "allies": [{"pid": 4, "pick": 1}],             // night, vampire: the other vampires and their picks
  "seen": [{"pid": 1, "vampire": false}],        // seer: every result so far
  "dawn": {"died": 3, "suspicion": [{"pid": 1, "n": 2}]},  // dawn and discussion; died -1 = nobody; suspicion only with the option
  "vote": {"round": 1, "candidates": [0, 1, 4], "mine": -2, "cast": 2, "voters": 6},  // vote; mine -2 = not voted, -1 = nobody
  "tally": {"round": 1, "votes": [{"voter": 0, "target": 4}], "lynched": 4, "role": "vampire", "runoff": false},  // verdict; abstainers are absent; role only with revealRole
  "winner": "village"      // end only: village | vampires; every role is then in players
}
```

Kısaca: `round` 1'den başlayan gece numarası; `seated: false` izleyici demektir
(yalnızca id/phase/phaseId/round/seated/players/winner); `players` oyundaki
herkes, `role` yalnızca bu telefonun bilebileceği durumda; `role` ve `alive`
yalnızca oturan oyuncuda; `acked`, `ackCount`, `ackTotal` rol fazında ("Gördüm"e
dokundum mu, kaç kişi dokundu); `task` gece ve canlıyken (`kill` | `protect` |
`inspect` | `suspect`); `allies` gece, vampirde: diğer vampirler ve seçimleri;
`seen` gözcüde: şimdiye kadarki tüm sonuçlar; `dawn` şafak ve tartışmada
(`died` -1 = kimse; `suspicion` yalnızca ayar açıkken); `vote` oylamada
(`mine` -2 = oy vermedim, -1 = kimse); `tally` hükümde (çekimserler yer almaz;
`role` yalnızca `revealRole` ile); `winner` yalnızca `end`'de (`village` |
`vampires`; o zaman tüm roller `players` içindedir).

`players` içinde rol görünürlüğü: kendi rolüm; vampirsem diğer vampirler;
`revealRole` açıksa linç edilenlerin rolleri; ölüysem ve `ghostsSeeRoles`
açıksa tüm roller; `end`'de herkes için tüm roller. Gözcünün sonuçları yalnızca
`seen` içindedir.

Masa görünümü (`board`, herkese açık): `id`, `phase`, `phaseId`, `round`,
`players` (roller yalnızca herkese açık olduğu yerde: `revealRole` ile linç
edilenler, `end`'de hepsi), `acted` ve `actors` (gece: kaç canlı oyuncunun seçim
yaptığı, asla neyi seçtiği değil; rol fazı: "Gördüm"ler), `dawn`, `vote`
(`mine` olmadan), `tally`, `winner`.

## Casus Kim? (`"spy"`)

Kurallar: [design.tr.md §9](design.tr.md#9-casus-kim-kuralları). 4–15 oyuncu.

Başlatma ayarları (eksik ya da aralık dışı → varsayılan):

| Ayar | Varsayılan | Aralık |
|---|---|---|
| `spyKnowsCategory` (casus kategoriyi görür) | `true` | bool |
| `lastGuess` (yakalanan casus kelimeyi tahmin edebilir) | `true` | bool |
| `rounds` (casusun atlatması gereken ipucu turu) | `3` | 1–5 |
| `clueSec` (ipuçları ve tartışma) | `180` | 30–600 |
| `voteSec` | `60` | 20–180 |

Fazlar: `role` → `clues` → `vote` → `verdict` → `clues` (sonraki tur) … →
`guess` → `end`. Eşitlikler Vampir Köylü'deki gibi bir tur daha oylanır. Roller:
`spy`, `civilian`. Süreler: rol kartı ≤ 90 sn, ipuçları ve oylama ayarlardan,
hüküm 8 sn, tahmin 30 sn. Yöneticinin `skip`'i `guess` ve `end` dışındaki her fazda çalışır.

Kelimeler dizin olarak gönderilir: `secret.category` ve `guess.category`
kategoriyi, `secret.word`, `guess.choices` ve `guess.pick` kategori içindeki
kelimeyi gösterir. Telefon bunları `web/src/i18n.ts` içindeki `SPY_WORDS` ile
çevirir (her dilde 12'şer kelimelik 6 kategori); bu yapı
`firmware/src/games/spy.h` içindeki `Spy::kCategories` ve
`Spy::kWordsPerCategory` ile aynı olmalıdır.

Casusun tahmini `{"t":"act","phaseId":n,"target":<kelime dizini>}` mesajıdır;
yalnızca `guess` fazında, yalnızca casustan ve yalnızca `guess.choices` içindeki
bir kelime için kabul edilir (değilse `bad_target`) ve oyunu hemen bitirir.

Özel görünüm (`game`):

```jsonc
{
  "id": "spy",
  "phase": "clues",        // role | clues | vote | verdict | guess | end
  "phaseId": 4,
  "round": 1,              // clue round, 1-based
  "rounds": 3,             // rounds the spy must survive
  "seated": true,          // false: spectator (only id/phase/phaseId/round/rounds/seated/players/secret at end/winner)
  "options": {"spyKnowsCategory": true, "lastGuess": true, "rounds": 3, "clueSec": 180, "voteSec": 60},
  "players": [             // everyone in the game
    {"pid": 0, "alive": true, "role": "civilian"}  // "role" only for me, for players who are out, and for everyone at end
  ],
  "role": "civilian",      // seated only: spy | civilian
  "alive": true,           // seated only: false once voted out
  "secret": {"category": 2, "word": 7},  // seated only (everyone at end); the spy gets {"category"} or {} (spyKnowsCategory off)
  "acked": false, "ackCount": 3, "ackTotal": 7,  // role phase
  "clues": {"first": 4, "order": [4, 5, 0, 1, 2]},  // clues: who speaks when, everyone still in
  "vote": {"round": 1, "candidates": [0, 1, 2, 4, 5], "mine": -2, "cast": 2, "voters": 5},  // vote; as in Vampires
  "tally": {"round": 1, "votes": [{"voter": 0, "target": 4}], "out": 4, "role": "civilian", "runoff": false},  // verdict; out -1 = nobody, role only when someone is out
  "guess": {"spy": 4, "category": 2, "choices": [3, 7, 0, 11, 5, 9, 1, 6], "pick": -1},  // guess and end (if the spy got to guess); pick -1 = none
  "winner": "civilians"    // end only: civilians | spy
}
```

Masa görünümü (`board`, herkese açık): `id`, `phase`, `phaseId`, `round`,
`rounds`, `players` (elenenlerin rolleri, `end`'de hepsi), `acted`/`actors`
(rol fazı: onaylar), `clues`, `vote` (`mine` olmadan), `tally`, `guess`, ve
`end`'de `secret` ile `winner`.

## Kim Yapar? (`"likely"`)

Kurallar: [design.tr.md §10](design.tr.md#10-kim-yapar-kuralları). 3–15 oyuncu.

Başlatma ayarları (eksik ya da aralık dışı → varsayılan):

| Ayar | Varsayılan | Aralık |
|---|---|---|
| `openVotes` (kimin kime oy verdiği ve oyun sırasında puanlar görünür) | `false` | bool |
| `rounds` | `10` | 3–20 |
| `voteSec` | `30` | 10–120 |

Fazlar: `ask` → `reveal` → `ask` … → `end`. Süreler: soru ayardan, sonuçlar
12 sn. Yöneticinin `skip`'i `ask` ve `reveal`'da çalışır. Rol ve rol kartı
yoktur. Oy `{"t":"vote","phaseId":n,"target":pid}` mesajıdır; oyundaki herhangi
bir oyuncu (kendin dahil) seçilebilir ve herkes oy verene kadar değiştirilebilir;
`ack` ve `act` `not_allowed` alır.

`prompt`, `web/src/i18n.ts` içindeki `LIKELY_PROMPTS`'un dizinidir (her dilde
aynı sayı ve sıra); bu `firmware/src/games/likely.h` içindeki `Likely::kPrompts`
ile aynı olmalıdır.

Özel görünüm (`game`); masa görünümü bir izleyicinin görünümüyle aynıdır:

```jsonc
{
  "id": "likely",
  "phase": "ask",          // ask | reveal | end
  "phaseId": 3,
  "round": 2,              // question number, 1-based
  "rounds": 10,
  "prompt": 17,            // question index into LIKELY_PROMPTS
  "openVotes": false,
  "seated": true,          // false: spectator or board, which see the same public view
  "options": {"openVotes": false, "rounds": 10, "voteSec": 30},  // seated only
  "players": [{"pid": 0, "score": 1}, {"pid": 1}],  // "score": only mine, unless openVotes or at end
  "vote": {"mine": -1, "cast": 2, "voters": 5},     // ask; mine (seated only) -1 = not voted
  "reveal": {                                       // reveal
    "counts": [{"pid": 1, "n": 3}],                 // players with at least one vote
    "top": [1],                                     // most-voted; empty if nobody voted
    "votes": [{"voter": 0, "target": 1}],           // openVotes only
    "scored": [0, 2]                                // openVotes only: who scored this round
  },
  "mine": 1, "scoredMe": true,                      // reveal, seated only: my vote and whether it scored
  "winners": [0, 2]                                 // end only: highest score; empty if nobody scored
}
```

## Sahtekâr Kelime (`"impostor"`)

Kurallar: [design.tr.md §11](design.tr.md#11-sahtekâr-kelime-kuralları). 4–15
oyuncu. Casus Kim? ile aynı oyundur (`firmware/src/games/spy.*`,
`Spy::Variant::Impostor`), şu farklarla:

- Başlatma ayarları: `rounds`, `clueSec`, `voteSec` Casus Kim?'deki gibi;
  `spyKnowsCategory` ve `lastGuess` yoktur (hep kapalı). `guess` fazı yoktur.
- Roller: `impostor`, `civilian`. Kimse kendi rolünü almaz: özel görünümde `role`
  anahtarı yoktur; `players` rolü yalnızca elenenler için (her zaman açıklanır) ve
  `end`'de herkes için gösterir. Elenen oyuncu `role` alır.
- `secret`, `{"pair": p, "side": s}` biçimindedir: bu telefonun kelimesi
  `IMPOSTOR_PAIRS` (`web/src/i18n.ts`, her dilde aynı çiftler ve taraflar)
  içindeki `p` çiftinin `s` (0/1) tarafıdır; bu yapı `Spy::kPairs` ile aynı
  olmalıdır. `end`'de masa dahil herkes sivillerin tarafını alır; sahtekârın
  kelimesi öbür taraftır.
- `end`'de `winner`: `civilians` ya da `impostor`.
