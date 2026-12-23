# NFC çıkartma rehberi

> Bu belge [nfc.md](nfc.md)'nin Türkçe çevirisidir; esas metin İngilizcedir.

Kutunun üstündeki bir NFC çıkartma, oyuncunun QR okutmak ya da adres yazmak
yerine telefonunu dokundurarak oyunu açmasını sağlar. Pasif bir eklentidir
(bkz. [tasarım §4](design.tr.md)): kablo yok, firmware yok, açılacak ayar yok.
Ücretsiz bir telefon uygulamasıyla bir kez yazılır.

## 1. Hangi çıkartma

- Önerilen çip **NTAG215**; **NTAG213** ve **NTAG216** de aynı şekilde çalışır.
  Hepsi NFC Forum Type 2'dir, Android ve iPhone okuyabilir.
- Kapasite sorun değildir: aşağıdaki kayıt yaklaşık 20 bayttır, NTAG213'ün bile
  144 bayt kullanıcı belleği vardır.
- Düz kâğıt/PET çıkartmalar metal üstünde çalışmaz. Kutu metalse (ya da
  çıkartma geniş bir toprak yüzeyinin üstüne geliyorsa) **metal üstü**
  (anti-metal, ferrit tabanlı) çıkartma kullanın.
- 25–30 mm yuvarlak çıkartma iyi bir boydur; küçük antenler daha isabetli
  dokunuş ister.

## 2. Adresi yazma

Kayıt tam olarak **`http://192.168.4.1`** olmalıdır: tek köken, ana makine adı
yok, `https` yok (bkz. [tasarım §3](design.tr.md)). Başka bir adres farklı bir
köken açar; oyuncunun `localStorage`'daki token'ı bulunmaz ve yeni oyuncu gibi
görünür.

1. Ücretsiz bir NFC yazma uygulaması kurun: **NXP TagWriter** veya **NFC
   Tools** (ikisi de Android ve iPhone'da var). iPhone'da yazmak için iPhone 7
   veya daha yenisi gerekir.
2. **URI / URL / Bağlantı** türünde yeni bir kayıt oluşturun.
3. `http://192.168.4.1` girin. Uygulamada önek menüsü varsa `http://` seçip
   yalnızca `192.168.4.1` yazın; `www.` ya da sonda bir yol eklenmediğini
   kontrol edin.
4. Uygulama onaylayana kadar telefonu çıkartmanın üstünde tutarak yazın.
5. Başka bir telefonla dokunarak deneyin; sonra (isteğe bağlı) uygulamadan
   **çıkartmayı salt okunur kilitleyin**, kimse üstüne yazamasın. Kilit
   kalıcıdır: kilitli çıkartma yeniden yazılamaz, yalnızca değiştirilir.

## 3. Nereye yapıştırılır

- Kutunun dışına, kart etiketinin ya da Wi-Fi QR kodunun yanına; oyuncular
  tek bir yere baksın.
- Metalden, pilden ve kartın toprak yüzeyinden uzağa; araya birkaç milimetre
  plastik ya da ara parça koymak işe yarar.
- Telefonlar NFC'yi farklı yerlerden okur: Android telefonların çoğu arka
  yüzün ortasından, iPhone üst kenarından. Çıkartmanın yanına "buraya dokun"
  gibi bir etiket aramayı kısaltır.

## 4. Oyuncu dokununca ne olur

| | Kutunun Wi-Fi'ında | Kutunun Wi-Fi'ında değil |
|---|---|---|
| Android (NFC açık, ekran kilidi açık) | Varsayılan tarayıcıda `http://192.168.4.1` açılır | Tarayıcı açılır, sayfa yüklenmez |
| iPhone XS ve sonrası | Bildirim çıkar; dokununca Safari açılır | Safari açılır, sayfa yüklenmez |
| iPhone 7 – X | Arka planda okuma yok; bir NFC uygulamasıyla okutulur (doğrulanacak) | Aynı |

- Çıkartma yalnızca adresi taşır; ağa bağlamaz. Henüz `PartyGames-XXXX`
  ağında olmayan oyuncu önce Wi-Fi QR koduyla (yönetici telefonu ya da OLED)
  bağlanır, sonra yeniden dokunur.
- Sahada doğrulanacak: dokunuşla açılan tarayıcının portal giriş
  penceresinden farklı davranıp davranmadığı ve Android'in "sınırlı bağlantı"
  durumunun (tasarım §3) buna etkisi.

## 5. İsteğe bağlı: Wi-Fi çıkartması

İkinci bir çıkartmaya `PartyGames-XXXX` SSID'si ve WPA2 şifresiyle bir
**Wi-Fi kaydı** (WSC, `application/vnd.wfa.wsc`; NFC Tools ve TagWriter
yazabilir) konabilir.

- Android böyle bir kayıtla ağa bağlanabilir; çıkan istem üreticiye göre
  değişir (telefon başına doğrulanacak).
- iPhone Wi-Fi NFC kayıtlarını yerleşik olarak **okumaz**; iPhone kullanan
  oyuncular Wi-Fi QR kodunu kullanır.
- Yönetici Wi-Fi şifresini değiştirirse çıkartmanın yeniden yazılması gerekir;
  bu yüzden kilitlemeyin.
- Ayrı bir çıkartma olarak tutun: telefon genellikle bir çıkartmanın yalnızca
  ilk kaydını işler (doğrulanacak).
