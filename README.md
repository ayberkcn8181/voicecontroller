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

## Kurulum

Hazır paketler [Releases](https://github.com/ayberkcn8181/voicecontroller/releases/latest) sayfasındadır
(x86_64). Dağıtımınıza uyan dosyayı indirin ve indirdiğiniz klasörde kurun:

| Dağıtım | Dosya | Kurulum |
|---|---|---|
| Debian 12 (bookworm) | `voicecontroller_0.1.0-1.debian12_amd64.deb` | `sudo apt install ./voicecontroller_0.1.0-1.debian12_amd64.deb` |
| Debian 13 (trixie) | `voicecontroller_0.1.0-1.debian13_amd64.deb` | `sudo apt install ./voicecontroller_0.1.0-1.debian13_amd64.deb` |
| Ubuntu 24.04 LTS ve türevleri (Linux Mint 22, Pop!_OS 24.04, Zorin OS 18…) | `voicecontroller_0.1.0-1.ubuntu24.04_amd64.deb` | `sudo apt install ./voicecontroller_0.1.0-1.ubuntu24.04_amd64.deb` |
| Ubuntu 26.04 LTS | `voicecontroller_0.1.0-1.ubuntu26.04_amd64.deb` | `sudo apt install ./voicecontroller_0.1.0-1.ubuntu26.04_amd64.deb` |
| Fedora 43 | `voicecontroller-0.1.0-1.fc43.x86_64.rpm` | `sudo dnf install ./voicecontroller-0.1.0-1.fc43.x86_64.rpm` |
| Fedora 44, Nobara | `voicecontroller-0.1.0-1.fc44.x86_64.rpm` | `sudo dnf install ./voicecontroller-0.1.0-1.fc44.x86_64.rpm` |
| openSUSE Tumbleweed | `voicecontroller-0.1.0-1.suse.tw.x86_64.rpm` | `sudo zypper install --allow-unsigned-rpm ./voicecontroller-0.1.0-1.suse.tw.x86_64.rpm` |
| Arch Linux, EndeavourOS, CachyOS | `voicecontroller-0.1.0-1-x86_64.pkg.tar.zst` | `sudo pacman -U ./voicecontroller-0.1.0-1-x86_64.pkg.tar.zst` |

Paket yöneticisi eksik bağımlılıkları (Qt 6, libpulse, libpipewire) kendisi kurar. Program menüde
**VoiceController** olarak görünür ya da terminalden `voicecontroller` ile açılır. Bir PipeWire veya PulseAudio
ses sunucusunun çalışıyor olması yeterlidir (güncel dağıtımların hepsinde varsayılan olarak çalışır).

Arch tabanlı dağıtımlarda paketi `PKGBUILD` ile kendiniz de derleyebilirsiniz. Manjaro gibi paketleri Arch'ın
gerisinden gelen dağıtımlarda bu yol daha güvenlidir:

```bash
git clone https://github.com/ayberkcn8181/voicecontroller.git
cd voicecontroller/packaging/arch
makepkg -si
```

Kaldırmak için: `sudo apt remove voicecontroller`, `sudo dnf remove voicecontroller`,
`sudo zypper remove voicecontroller` veya `sudo pacman -R voicecontroller`.

## Kaynaktan derleme

Listede paketi olmayan dağıtımlar (Gentoo, Void, Alpine, Slackware, eski veya farklı sürümler…) ve geliştirme
için programı kaynaktan derleyin.

**Gereksinimler**

- CMake 3.21 veya üstü, Ninja (ya da make), C++20 destekli derleyici (GCC 10+ / Clang 13+), pkg-config
- Qt 6.4 veya üstü: Widgets, LinguistTools (`lrelease`) ve çalışma zamanında SVG eklentisi
- libpulse (zorunlu)
- libpipewire-0.3 (isteğe bağlı, yerel PipeWire arka ucu için). Bulunamazsa derleme bir uyarı verip yalnızca
  PulseAudio arka ucuyla devam eder; bu sürüm de PipeWire sistemlerinde `pipewire-pulse` üzerinden tam çalışır.

### 1. Bağımlılıkları kurun

Debian / Ubuntu / Linux Mint:

```bash
sudo apt install build-essential cmake ninja-build pkg-config git qt6-base-dev qt6-tools-dev \
    qt6-tools-dev-tools qt6-l10n-tools libgl-dev libpulse-dev libpipewire-0.3-dev
# SVG eklentisi (simgeler ve tema okları için), sürümünüze uyan satırı çalıştırın:
sudo apt install qt6-svg-plugins   # Debian 13, Ubuntu 25.04 ve sonrası
sudo apt install libqt6svg6        # Debian 12, Ubuntu 24.04
```

Fedora / Nobara:

```bash
sudo dnf install cmake ninja-build gcc-c++ git qt6-qtbase-devel qt6-qttools-devel qt6-linguist \
    qt6-qtsvg pulseaudio-libs-devel pipewire-devel
```

openSUSE (Tumbleweed / Leap 16):

```bash
sudo zypper install cmake ninja gcc-c++ git qt6-base-devel qt6-linguist-devel qt6-tools-linguist \
    libQt6Svg6 libpulse-devel pipewire-devel
```

Arch Linux / Manjaro:

```bash
sudo pacman -S --needed base-devel cmake ninja git qt6-base qt6-tools qt6-svg libpulse pipewire
```

Void Linux:

```bash
sudo xbps-install -S base-devel cmake ninja pkg-config git qt6-base-devel qt6-tools-devel qt6-svg \
    pulseaudio-devel pipewire-devel
```

Alpine Linux / postmarketOS:

```bash
sudo apk add build-base cmake samurai pkgconf git qt6-qtbase-dev qt6-qttools-dev qt6-qtsvg \
    pulseaudio-dev pipewire-dev
```

Gentoo (`dev-qt/qttools` için `linguist` USE bayrağı gerekir):

```bash
echo "dev-qt/qttools linguist" | sudo tee /etc/portage/package.use/voicecontroller
sudo emerge --ask --noreplace dev-build/cmake dev-build/ninja dev-vcs/git dev-qt/qtbase:6 \
    dev-qt/qttools:6 dev-qt/qtsvg:6 media-libs/libpulse media-video/pipewire
```

Diğer dağıtımlarda yukarıdaki gereksinimlerin geliştirme (`-dev` / `-devel`) paketlerini kurun.

### 2. Derleyin ve kurun

```bash
git clone https://github.com/ayberkcn8181/voicecontroller.git
cd voicecontroller
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build
./build/voicecontroller          # kurmadan denemek için
sudo cmake --install build       # program, menü girdisi ve simgeyi /usr/local altına kurar
```

Güncellemek için: `git pull && cmake --build build && sudo cmake --install build`
Kaldırmak için: `sudo xargs rm -v < build/install_manifest.txt`

### Paketleri yeniden üretmek

Release'teki paketler `packaging/build-packages.sh` ile her dağıtımın kendi temiz konteynerinde (podman veya
docker) derlenir ve ardından boş bir konteynere kurularak denenir:

```bash
packaging/build-packages.sh                 # tüm hedefler
packaging/build-packages.sh fedora-44 arch  # yalnızca seçilenler
```

Paketler `dist/` klasörüne yazılır.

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
