# VoiceController

Linux için uygulama bazlı ses mikseri ve yönlendiricisi — Windows'taki **Voicemeeter**'ın bir alternatifi.
C++20 ve Qt 6 Widgets ile yazılmıştır; **PipeWire** (yerel API) ve **PulseAudio** desteği vardır.

## Özellikler

- **Her uygulamanın sesi ayrı ayrı**: oynatan ve kayıt yapan her uygulama için ses seviyesi, sessiz ve seviye göstergesi.
- **Her uygulamanın giriş/çıkışı ayrı ayrı**: bir uygulamayı istediğiniz çıkışa (hatta aynı anda birden fazla çıkışa) gönderin, kayıt yapan uygulamanın hangi mikrofonu dinleyeceğini seçin.
- **Yönlendirme (gönderimler)**: herhangi bir giriş veya çıkışı başka bir çıkışa ya da sanal mikrofona yönlendirin (Voicemeeter'daki A1/A2/B1 düğmeleri gibi).
- **Birleştirme**
  - *Birleşik çıkış*: tek bir çıkış, gelen sesi seçilen bütün çıkışlarda aynı anda çalar.
  - *Birleşik giriş*: seçilen bütün mikrofonları karıştıran tek bir sanal mikrofon.
- **Klonlama**: bir çıkışın ya da girişin kendi bağımsız ses/sessiz ayarı olan kopyası.
- **Sanal cihazlar**: boş sanal çıkış ve sanal mikrofon. Oluşturulan cihazlar ve yönlendirmeler kaydedilir; uygulama
  veya ses sunucusu yeniden başladığında otomatik olarak yeniden kurulur.
- **Üç düzen** (Görünüm menüsü):
  - `Ctrl+1` *Mikser şeritleri*: Voicemeeter tarzı dikey şeritler.
  - `Ctrl+2` *Liste*: pavucontrol tarzı sekmeli liste.
  - `Ctrl+3` *Blueprint*: düğüm editörü. Her cihaz ve uygulama bir düğüm, her yönlendirme bir kablo.
- **Beş tema**: Modern (koyu), Modern (açık) — mor palet —, Windows 95, Windows XP, Windows 7. Temalı başlık çubuğu ayarlardan kapatılabilir.
- **Türkçe ve İngilizce** arayüz (varsayılan: sistem dili).

## Derleme

Fedora / Nobara:

```bash
sudo dnf install cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qttools-devel qt6-qtsvg \
                 pulseaudio-libs-devel pipewire-devel
git clone https://github.com/ayberkcn8181/voicecontroller.git
cd voicecontroller
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/voicecontroller
```

Debian / Ubuntu: `qt6-base-dev qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools libqt6svg6 libpulse-dev libpipewire-0.3-dev`.

`pipewire-devel` bulunamazsa derleme bir uyarı verir ve yalnızca PulseAudio arka ucuyla devam eder. Bu sürüm de
PipeWire sistemlerinde `pipewire-pulse` üzerinden tam olarak çalışır; yerel arka uç için paketi kurup yeniden
`cmake` çalıştırmanız yeterli.

Kurulum (isteğe bağlı): `sudo cmake --install build` — program, `.desktop` dosyası ve simge kurulur.

## Kullanım

| Nerede | Ne yapar |
|---|---|
| Şerit üstündeki **A1, A2…** | Donanım çıkışları. Uygulama şeridinde: uygulamanın çaldığı çıkış(lar). Cihaz şeridinde: o cihazın sesini bu çıkışa gönderir. |
| **B1, B2…** | Sanal çıkışlar ve sanal mikrofonlar. |
| **★** | Varsayılan cihaz yapar. |
| **⋯** veya sağ tık | Varsayılan yap, ses seviyesini sıfırla, klonla, birleştir, sanal cihazı kaldır. |
| **Cihazlar** menüsü | Yeni sanal cihaz, çıkışları/girişleri birleştir, klonla, sanal cihaz listesi. |

### Blueprint düzeni

Soldan sağa sütunlar: uygulamalar ve donanım girişleri → sanal cihazlar → donanım çıkışları → kayıt yapan uygulamalar.

| İşlem | Nasıl |
|---|---|
| Bağlamak | Bir düğümün **sağ pimini** başka bir düğümün üzerine sürükleyin. Geçerli hedefler kesikli çerçeveyle vurgulanır. |
| Bağlantıyı kesmek | Kabloya tıklayıp `Delete` tuşuna basın veya kabloya sağ tıklayıp *Bağlantıyı kes*'i seçin. |
| Ses / sessiz / varsayılan | Düğüm içindeki kaydırıcı, **M** düğmesi ve **★**. |
| Düzenlemek | Düğümleri sürükleyin (konumlar kaydedilir); *Otomatik yerleştir* düğmesiyle sütunlara geri dönersiniz. |
| Gezinmek | Arka planı sürükleyerek kaydırın, tekerlekle yakınlaştırın, `F` ile her şeyi gösterin. `Shift` ile sürükleyerek birden çok kablo seçebilirsiniz. |

Kablo kuralları: uygulama → çıkış (birden çok çıkış olabilir), giriş/çıkış → çıkış veya sanal mikrofon (yönlendirme),
giriş/çıkış → kayıt yapan uygulama (kayıt kaynağını değiştirir). Ses akarken kablo üzerinde noktalar hareket eder.

Komut satırı (yalnızca o oturum için geçerlidir, ayarlara yazılmaz):

```bash
voicecontroller --backend pipewire|pulse|auto   # ses arka ucu
voicecontroller --theme win95                   # modern-dark, modern-light, win95, winxp, win7
voicecontroller --lang tr                       # system, tr, en
voicecontroller --list                          # cihazları, akışları ve yönlendirmeleri yazdırıp çıkar
```

## Mimari

```
src/
  core/        AudioBackend (soyut arayüz), RouteManager (kalıcı sanal cihaz/yönlendirmeler), AppSettings
  backends/
    pulse/     libpulse: null-sink, remap-source, loopback ve combine-sink modülleri
    pipewire/  libpipewire: node Props / device Route parametreleri, "default" metadata,
               port bağlantıları (link-factory) ve null-audio-sink düğümleri
  ui/          MainWindow, StripView + ChannelStrip, ListView + NodeRow, BlueprintView (QGraphicsView),
               VuMeter, ThemeManager, diyaloglar
resources/     temalar (QSS), simgeler
translations/  voicecontroller_tr.ts
```

Her iki arka uç da aynı arayüzü uygular, bu yüzden arayüz kodu arka uçtan bağımsızdır. Arka uç `auto` modunda
PipeWire çalışıyorsa yerel PipeWire arka ucunu seçer; bağlanamazsa otomatik olarak PulseAudio protokolüne düşer.

| Özellik | PipeWire arka ucu | PulseAudio arka ucu |
|---|---|---|
| Uygulamayı birden çok çıkışa gönderme | Doğrudan port bağlantıları | Otomatik `module-combine-sink` (kullanılmayınca silinir) |
| Yönlendirme | Port bağlantıları (`object.linger`) | `module-loopback` |
| Sanal çıkış / mikrofon | `support.null-audio-sink` | `module-null-sink` (+ `module-remap-source`) |

Çevirileri güncellemek için: `cmake --build build --target update_translations`, ardından
`translations/voicecontroller_tr.ts` dosyasını Qt Linguist ile düzenleyin.

## Bilinen sınırlamalar

- Kayıt yapan uygulamaların seviye göstergesi, dinledikleri kaynağın seviyesini gösterir.
- PulseAudio arka ucunda çoklu çıkış ve yönlendirmeler loopback/combine modülleri kullandığı için birkaç on
  milisaniye ek gecikme getirir; yerel PipeWire arka ucunda bu gecikme yoktur.
- Saf PulseAudio sunucusu (PipeWire olmadan) üzerinde henüz test edilmedi; geliştirme pipewire-pulse üzerinde yapıldı.

## Lisans

VoiceController, [GNU General Public License v3.0](LICENSE) ile lisanslanmıştır.
