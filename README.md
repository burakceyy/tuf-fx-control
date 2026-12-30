<div align="center">

<img src="app.ico" width="110" alt="FX Control">

# ⚡ FX Control ⚡

### Lightweight laptop control center for the ASUS TUF FX506

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6?style=for-the-badge&logo=windows) ![Language](https://img.shields.io/badge/Language-C%20%2F%20Win32-00599C?style=for-the-badge&logo=c) ![Device](https://img.shields.io/badge/Device-TUF%20FX506-e0be60?style=for-the-badge&logo=asus) ![License](https://img.shields.io/badge/License-MIT-2ea44f?style=for-the-badge) ![UI](https://img.shields.io/badge/UI-EN%20%7C%20TR-8a63d2?style=for-the-badge)

<a href="#en">🇬🇧 English</a> • <a href="#tr">🇹🇷 Türkçe</a>

**[⬇️ Download the latest release](../../releases/latest)**

</div>

---

<a id="en"></a>

## ✨ Features

| Area | What it does |
|---|---|
| 🏠 **Home** | Live CPU/GPU clock, usage, temperature, memory clock, fan RPM, storage & RAM usage, 4 operating modes (`Windows`, `Silent`, `Performance`, `Turbo`), dGPU `Standard` / `Eco` switch (auto-hidden when unsupported) |
| 🌀 **Fans** | 7 modes (`Auto`, `Off`, `Curve`, `Manual`, `Smart`, `Target °C`, `Max`), CPU/GPU curve editor, 3 custom profiles (`Game`, `Study`, `Movie`), presets (`0-RPM`, `Silent`, `Balanced`, `Turbo`), thermal protection, ramp speed, stall warning, adjustable fan slow-down delay |
| 🌈 **Lights** | 4 brightness levels, Awake/Sleep/Boot states, **13 effects** (`Static`, `Breathing`, `Color cycle`, `Strobe`, `Temperature`, `Rainbow`, `Fire`, `Police`, `CPU load`, `Battery`, `Audio` [Speaker/Mic with 6 modes], `Screen` [Ambilight + dominance brightness], `Cursor`), **Camera Gestures** (customizable Left/Right & Up/Down actions with 5s cooldown), live descriptions |
| 🖥️ **Screen** | 9 visual color modes (`Default`, `Racing`, `Scenery`, `RTS/RPG`, `FPS`, `Cinema`, `Eyecare`, `Vivid`, `E-Reading`) |
| 🎛️ **Control** | Battery status & remaining time, AC/battery auto operating mode switch, screen brightness, volume & mute, quick shortcut keys, saved Wi-Fi networks & connect |
| 📊 **System** | Fan automation (`Game`, `Night`, `Battery/AC`), CSV log, always-on-top overlay, idle light off, low battery alert, refresh rate toggle, 3-min quick cooling, live CPU/GPU temp graph |
| ⚙️ **Settings** | Start in tray with Windows, English (default) / Turkish UI, 6 themes (`Dark`, `Light`, `Red`, `Ocean`, `Green`, `Purple`), battery charge limit (`60%` / `80%` / `100%`), **Device Selection** (Camera, Microphone, Speaker), reset to defaults |
| 🧩 **Extra** | Always on top, auto refresh rate (`max Hz` on AC / `60Hz` on battery), `Fn-Lock`, `+5%` charge limit, light timeout (AC/battery), PCIe ASPM, Modern Standby network, lid-closed AC, sleep-to-hibernate, iGPU memory (`UMA`), stop ASUS services, **Key Bindings** (20 shortcuts, 34 actions + custom `.exe` app picker), **App profiles** (up to 4 programs with their own settings), export/import settings, temperature alert, tray temperature icon |

## 🪟 Interface
- Modern theme with the app logo and large screen-mode cards
- Separate close window: `Minimize to Tray`, `Exit App` or `Cancel`, with an option to remember the choice
- `Undo` for the last change, shown only on the tab where it was made
- `Defaults` resets the settings of the current tab

> [!NOTE]
> On **Extra → System & Power**, `Defaults` also resets Windows power settings you changed in the app to: moderate PCIe power saving, network on in Modern Standby, sleep on lid close (AC), hibernate after 180 min (battery). `Undo` does not revert these Windows settings.

## 📦 Requirements
- ASUS TUF FX506 (targets FX506LH/LHB)
- **ASUS System Control Interface** driver
- Administrator rights

## 🚀 Quick start
Download `FXControl.exe` from [Releases](../../releases), double-click it and accept the administrator prompt.

## 🔨 Build from source

```mermaid
flowchart LR
    A[📥 Get code] --> B[🧰 Install GCC] --> C[🖼️ windres] --> D[⚙️ gcc] --> E[✅ FXControl.exe]
    style A fill:#0078D6,color:#fff
    style B fill:#8a63d2,color:#fff
    style C fill:#e0be60,color:#000
    style D fill:#f0465a,color:#fff
    style E fill:#2ea44f,color:#fff
```

### 1️⃣ Get the source
```bat
git clone https://github.com/burakceyy/tuf-fx-control
cd tuf-fx-control
```
### 2️⃣ Install the compiler (once)
```bat
winget install BrechtSanders.WinLibs.POSIX.UCRT
```
Then open a **new** terminal so `gcc` is found.

### 3️⃣ Build
```bat
build.bat
```
Or run the commands by hand:
```bat
windres app.rc -O coff -o app.res
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32 -lole32
```

## ⌨️ Usage

| Action | How |
|---|---|
| Cycle fan mode | `Ctrl` + `Alt` + `M` |
| Quick menu | Right-click the tray icon |
| Settings | `HKLM\SOFTWARE\FXControl` |
| CSV log | `%ProgramFiles%\FXControl\log.csv` |

> [!WARNING]
> This program writes directly to the embedded controller. **Use at your own risk.** Wrong fan settings can cause overheating. Running it alongside Armoury Crate may cause conflicts.

> [!NOTE]
> Color modes are approximations, not ASUS GameVisual profiles. The UI runs with SYSTEM rights. Not affiliated with or endorsed by ASUS.

## 📄 License
[MIT](LICENSE)

---

<a id="tr"></a>

<div align="center">

# 🇹🇷 Türkçe

### ASUS TUF FX506 için hafif laptop kontrol merkezi

**[⬇️ Son sürümü indir](../../releases/latest)**

</div>

## ✨ Özellikler

| Alan | Neler yapar |
|---|---|
| 🏠 **Giriş** | Canlı CPU/GPU sıklık, kullanım, sıcaklık, bellek frekansı, fan RPM, depolama ve RAM kullanımı, 4 çalışma modu (`Windows`, `Sessiz`, `Performans`, `Turbo`), dGPU `Standart` / `Eco` geçişi (desteklenmiyorsa otomatik gizlenir) |
| 🌀 **Fan** | 7 mod (`Otomatik`, `Kapalı`, `Eğri`, `Manuel`, `Akıllı`, `Hedef °C`, `Maksimum`), CPU/GPU eğri editörü, 3 özel profil (`Oyun`, `Ders`, `Film`), hazır ayarlar (`0-RPM`, `Sessiz`, `Dengeli`, `Turbo`), sıcaklık koruması, hız geçişi, fan durma uyarısı, ayarlanabilir fan yavaşlama gecikmesi |
| 🌈 **Işıklar** | 4 parlaklık seviyesi, Uyanış/Uyku/Açılış durumları, **13 efekt** (`Sabit`, `Nefes`, `Renk döngüsü`, `Yanıp sönme`, `Sıcaklık`, `Gökkuşağı`, `Alev`, `Polis`, `CPU yükü`, `Pil`, `Ses` [Hoparlör/Mikrofon ve 6 mod], `Ekran` [baskın renk + parlaklık], `İmleç`), **Kamera Hareketi** (5 sn sınırlı, özelleştirilebilir Sağa/Sola ve Yukarı/Aşağı eylemleri), canlı açıklamalar |
| 🖥️ **Ekran Ayarları** | 9 görsel renk modu (`Default`, `Racing`, `Scenery`, `RTS/RPG`, `FPS`, `Cinema`, `Eyecare`, `Vivid`, `E-Reading`) |
| 🎛️ **Kontrol** | Pil durumu ve kalan süre, fiş/pil otomatik çalışma modu geçişi, ekran parlaklığı, ses ve sessize alma, hızlı kısayol tuşları, kayıtlı Wi-Fi ağları ve bağlanma |
| 📊 **Sistem** | Fan otomasyonu (`Oyun`, `Gece`, `Fiş/Pil`), CSV kaydı, ekran göstergesi, boştayken ışık söndürme, düşük pil uyarısı, yenileme hızı geçişi, 3 dk hızlı soğutma, canlı CPU/GPU sıcaklık grafiği |
| ⚙️ **Ayarlar** | Windows ile tepside başlatma, İngilizce (varsayılan) / Türkçe arayüz, 6 tema (`Koyu`, `Açık`, `Kırmızı`, `Okyanus`, `Yeşil`, `Mor`), pil şarj sınırı (`%60` / `%80` / `%100`), **Aygıt Seçimi** (Kamera, Mikrofon, Hoparlör), varsayılana sıfırlama |
| 🧩 **Ek** | Her zaman üstte, otomatik Hz (fişte en yüksek / pilde `60Hz`), `Fn-Lock`, `+5` şarj sınırı, ışık kapanma süresi (fiş/pil), PCIe ASPM, Modern Standby ağı, kapak kapalıyken çalışma, uykudan hazırda beklemeye, iGPU belleği (`UMA`), ASUS hizmetlerini durdurma, **Tuş Atamaları** (20 kısayol, 34 eylem + özel `.exe` uygulama seçimi), **Uygulama profilleri** (4 programa kadar özel ayar), ayarları dışa/içe aktarma, sıcaklık uyarısı, tepsi simgesinde sıcaklık |

## 🪟 Arayüz
- Uygulama logolu modern tema ve büyük ekran modu kartları
- Ayrı kapatma penceresi: `Arka Planda Tut`, `Uygulamayı Kapat` veya `İptal`; seçim istenirse korunur
- Son değişiklik için `Geri al`; yalnızca değişikliğin yapıldığı sekmede görünür
- `Varsayılan`, bulunduğunuz sekmenin ayarlarını sıfırlar

> [!NOTE]
> **Ek → Sistem & Güç** sekmesinde `Varsayılan`, uygulamadan değiştirdiğiniz Windows güç ayarlarını da şu değerlere döndürür: PCIe tasarrufu orta, Modern Standby’da ağ açık, fişte kapak kapanınca uyku, pilde 180 dk sonra hazırda bekleme. `Geri al` bu Windows ayarlarını geri getirmez.

## 📦 Gereksinimler
- ASUS TUF FX506 (FX506LH/LHB hedeflenmiştir)
- **ASUS System Control Interface** sürücüsü
- Yönetici yetkisi

## 🚀 Hızlı başlangıç
[Releases](../../releases) sayfasından `FXControl.exe` dosyasını indirin, çift tıklayın ve yönetici iznini onaylayın.

## 🔨 Kaynaktan derleme

```mermaid
flowchart LR
    A[📥 Kodu al] --> B[🧰 GCC kur] --> C[🖼️ windres] --> D[⚙️ gcc] --> E[✅ FXControl.exe]
    style A fill:#0078D6,color:#fff
    style B fill:#8a63d2,color:#fff
    style C fill:#e0be60,color:#000
    style D fill:#f0465a,color:#fff
    style E fill:#2ea44f,color:#fff
```

### 1️⃣ Kaynağı indirin
```bat
git clone https://github.com/burakceyy/tuf-fx-control
cd tuf-fx-control
```
### 2️⃣ Derleyiciyi kurun (bir kez)
```bat
winget install BrechtSanders.WinLibs.POSIX.UCRT
```
`gcc` bulunabilsin diye **yeni** bir terminal açın.

### 3️⃣ Derleyin
```bat
build.bat
```
Ya da komutları elle çalıştırın:
```bat
windres app.rc -O coff -o app.res
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32 -lole32
```

## ⌨️ Kullanım

| İşlem | Nasıl |
|---|---|
| Fan modunu sırayla değiştir | `Ctrl` + `Alt` + `M` |
| Hızlı menü | Tepsi simgesine sağ tık |
| Ayarlar | `HKLM\SOFTWARE\FXControl` |
| CSV kaydı | `%ProgramFiles%\FXControl\log.csv` |

> [!WARNING]
> Bu program gömülü denetleyiciye doğrudan yazar. **Risk size aittir.** Yanlış fan ayarı aşırı ısınmaya yol açabilir. Armoury Crate ile birlikte kullanmak çakışmaya neden olabilir.

> [!NOTE]
> Renk modları ASUS GameVisual profilleri değil, yaklaşık ayarlardır. Arayüz SYSTEM yetkisiyle çalışır. ASUS ile bağlantılı veya onaylı değildir.

## 📄 Lisans
[MIT](LICENSE)
