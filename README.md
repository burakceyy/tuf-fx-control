<div align="center">

<img src="app.ico" width="110" alt="FX Control">

# ⚡ FX Control ⚡

### Lightweight laptop control center for the ASUS TUF FX506

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6?style=for-the-badge&logo=windows) ![Language](https://img.shields.io/badge/Language-C%20%2F%20Win32-00599C?style=for-the-badge&logo=c) ![Device](https://img.shields.io/badge/Device-TUF%20FX506-e0be60?style=for-the-badge&logo=asus) ![License](https://img.shields.io/badge/License-MIT-2ea44f?style=for-the-badge) ![UI](https://img.shields.io/badge/UI-TR%20%7C%20EN-8a63d2?style=for-the-badge)

<a href="#en">🇬🇧 English</a> • <a href="#tr">🇹🇷 Türkçe</a>

**[⬇️ Download the latest release](../../releases/latest)**

</div>

---

<a id="en"></a>

## ✨ Features

| Area | What it does |
|---|---|
| 🌀 **Fans** | 7 modes, CPU/GPU curve editor, profiles, quick cooling, thermal protection, stall warning |
| 📊 **Monitoring** | CPU/GPU clock, usage, temperature, fan RPM, RAM, storage, overlay, CSV log |
| 🎛️ **Control** | Operating modes, AC/battery auto switch, charge limit, brightness, volume, shortcut keys, saved Wi-Fi networks |
| 🌈 **Keyboard** | 10 effects: Static, Breathing, Color cycle, Strobe, Temperature, Rainbow, Fire, Police, CPU load, Battery |
| 🖥️ **Display** | 9 color modes, refresh rate, dGPU Eco (supported devices only) |
| 🎨 **Look** | 6 themes, animated UI, tray menu |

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
cd fx-control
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
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32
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
| 🌀 **Fan** | 7 mod, CPU/GPU eğri editörü, profiller, hızlı soğutma, sıcaklık koruması, fan durma uyarısı |
| 📊 **İzleme** | CPU/GPU sıklık, kullanım, sıcaklık, fan devri, RAM, depolama, ekran göstergesi, CSV kaydı |
| 🎛️ **Kontrol** | Çalışma modları, fiş/pil otomatik geçişi, şarj sınırı, parlaklık, ses, kısayol tuşları, kayıtlı Wi-Fi ağları |
| 🌈 **Klavye** | 10 efekt: Sabit, Nefes, Renk döngüsü, Yanıp sönme, Sıcaklık, Gökkuşağı, Alev, Polis, CPU yükü, Pil |
| 🖥️ **Ekran** | 9 renk modu, yenileme hızı, dGPU Eco (yalnızca destekleyen cihazlar) |
| 🎨 **Görünüm** | 6 tema, animasyonlu arayüz, tepsi menüsü |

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
cd fx-control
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
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32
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
