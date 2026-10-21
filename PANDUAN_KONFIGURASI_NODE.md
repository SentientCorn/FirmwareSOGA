# 📘 Panduan Lengkap Konfigurasi & Operasional Node SOGA Smart Farm

Dokumen ini berisi panduan menyeluruh untuk mengonfigurasi, memasangkan (*pairing*), mengoperasikan, dan mengkalibrasi seluruh node pada ekosistem **SOGA Smart Greenhouse**:
1. **`NodeVPD_ESP32`** — Node Sensor Iklim Mikro (Suhu, Kelembapan Udara, SVP, VPD)
2. **`NodeVMC_ESP32` (+ `NodeVMC_STM8`)** — Node Sensor Kelembapan Tanah 5-Kanal (*Multi-Probe*)
3. **`NodeControl_ESP32`** — Gateway Komunikasi & *Dynamic Cluster Aggregator* ($1 \dots \infty$ Node)
4. **`NodeControl_STM32`** — Kontroler Utama Fertigasi, Kalman Filter Tandon, & HMI TFT LCD

---

## 1. Arsitektur Pairing Modular ($1 \dots \infty$ Node Tanpa Flash Ulang)

Seluruh node ESP32-C3 menyimpan konfigurasinya di dalam memori **NVS (*Non-Volatile Storage* / Flash Preferences)**. Artinya, konfigurasi **tidak akan hilang** meskipun listrik mati, dan kamu bisa menggunakan **1 kode firmware yang sama** untuk puluhan node berbeda tanpa perlu mengubah kode atau *compile* ulang.

```
   [NodeVPD_1..M] ──┐
   (target_ctrl:    │      (MQTT Broker)
   "Soga_Tank_Node")├──► gh/<gh_id>/node/+/telemetry ──► [NodeControl_ESP32]
                    │                                    (Auto-Discovery &
   [NodeVMC_1..N] ──┘                                     Cluster Average)
   (target_ctrl:                                                │
   "Soga_Tank_Node")                                      UART2 │ (115200 baud)
                                                                ▼
                                                         [NodeControl_STM32]
                                                         (Fertigasi & TFT LCD)
```

### Konsep *Reverse-Binding* (`target_ctrl`)
- Setiap node sensor (`NodeVPD` maupun `NodeVMC`) memiliki parameter **`target_ctrl`** (default: `"Soga_Tank_Node"`).
- `NodeControl_ESP32` otomatis mendengarkan semua paket telemetri di greenhouse tersebut, lalu **menerima dan merata-ratakan** seluruh node sensor yang memiliki `"target_ctrl"` sesuai dengan `"node_id"` milik `NodeControl` tersebut (atau `"*"` untuk semua kontroler).
- Jika suatu node sensor mati atau terputus lebih dari **30 detik**, node tersebut otomatis dikeluarkan dari perhitungan rata-rata agar tidak mengganggu keputusan penyiraman.

---

## 2. Tiga Jalur Mengubah Konfigurasi (Berlaku di Semua Node ESP32)

Kamu dapat memilih salah satu dari **3 cara** berikut untuk mengubah konfigurasi node kapan saja:

### Jalur A: Melalui USB Serial Monitor (115200 baud)
Hubungkan board ESP32-C3 ke laptop, buka **Serial Monitor (baudrate `115200`, Line Ending `Newline / Both NL & CR`)**, lalu ketikkan perintah berformat JSON satu baris.

| Perintah Dasar | Fungsi |
| :--- | :--- |
| `{"cmd": "get_config"}` | Menampilkan seluruh konfigurasi yang sedang tersimpan di NVS saat ini. |
| `{"cmd": "set_config", ...}` | Mengubah satu atau beberapa parameter sekaligus dan menyimpannya ke NVS. |
| `{"cmd": "start_portal"}` | Membuka mode WiFi Access Point (Captive Portal) secara paksa selama 3 menit. |
| `{"cmd": "reset_config"}` | Mengembalikan seluruh pengaturan ke nilai *default* pabrik (`config.h`) lalu *reboot*. |

### Jalur B: Melalui MQTT Remote Config (Tanpa Kabel / Over-The-Air)
Saat node sudah terhubung ke broker MQTT, kirimkan payload JSON yang sama ke topik khusus konfigurasi node tersebut:
- **Topik**: `gh/<gh_id>/config/<node_id>`
  - Contoh untuk `Soga_VMC_1` di `GH-001`: `gh/GH-001/config/Soga_VMC_1`
  - Contoh untuk `Soga_VPD_2` di `GH-001`: `gh/GH-001/config/Soga_VPD_2`
  - Contoh untuk `Soga_Tank_Node` di `GH-001`: `gh/GH-001/config/Soga_Tank_Node`

### Jalur C: Melalui WiFi Captive Portal (Halaman Web HP/Laptop)
Jika node gagal terhubung ke WiFi sebanyak **3 putaran berturut-turut** (misal saat dibawa ke lokasi baru atau router ganti *password*), atau jika diberi perintah `{"cmd": "start_portal"}`:
1. Node otomatis memancarkan sinyal WiFi Hotspot bernama: **`SOGA-CFG-<NODE_ID>`** (contoh: `SOGA-CFG-Soga_VMC_1`).
2. Sambungkan HP atau laptop ke WiFi tersebut (tanpa *password*).
3. Buka browser dan akses **`http://192.168.4.1`**.
4. Isi formulir yang tampil di layar, lalu klik **Simpan ke NVS & Reboot**.

---

## 3. Konfigurasi `NodeVPD_ESP32` (Sensor Iklim Mikro)

File terkait: [`NodeVPD_ESP32/include/config.h`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeVPD_ESP32/include/config.h), [`NodeVPD_ESP32/src/runtime_config.cpp`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeVPD_ESP32/src/runtime_config.cpp)

### Daftar Parameter `NodeVPD_ESP32`
| Parameter JSON | Tipe | Nilai Default | Penjelasan |
| :--- | :--- | :--- | :--- |
| `"node_id"` | String | `"Soga_VPD_1"` | Nama unik node VPD (gunakan akhiran angka: `Soga_VPD_1`, `Soga_VPD_2`, dst.). |
| `"gh_id"` | String | `"GH-001"` | Kode Greenhouse untuk struktur topik MQTT. |
| `"node_num"` | Integer | `2` | Nomor urut node pada topik MQTT `gh/<gh_id>/node/<node_num>/telemetry`. |
| `"target_ctrl"` | String | `"Soga_Tank_Node"` | ID `NodeControl` tujuan *pairing* (isi `"*"` jika ingin dibaca semua kontroler). |
| `"ssid"` | String | `"tempe kanget"` | Nama WiFi (SSID) 2.4 GHz. |
| `"pass"` | String | `"critambekyafi"` | Password WiFi. |
| `"mqtt_host"` | String | `"10.21.27.83"` | IP Address atau domain Broker MQTT. |
| `"mqtt_port"` | Integer | `1883` | Port Broker MQTT. |

### Contoh Skenario: Memasang 2 Node VPD di 1 Greenhouse
Kirimkan lewat Serial Monitor (atau MQTT) ke masing-masing alat:

- **Alat VPD Pertama (Area Depan Greenhouse)**:
  ```json
  {"cmd": "set_config", "node_id": "Soga_VPD_1", "gh_id": "GH-001", "node_num": 11, "target_ctrl": "Soga_Tank_Node"}
  ```
- **Alat VPD Kedua (Area Belakang Greenhouse)**:
  ```json
  {"cmd": "set_config", "node_id": "Soga_VPD_2", "gh_id": "GH-001", "node_num": 12, "target_ctrl": "Soga_Tank_Node"}
  ```
- **Mengganti WiFi & IP Server MQTT saja**:
  ```json
  {"cmd": "set_config", "ssid": "WiFi_Greenhouse", "pass": "rahasia123", "mqtt_host": "192.168.1.100", "mqtt_port": 1883}
  ```

---

## 4. Konfigurasi `NodeVMC_ESP32` (Sensor Kelembapan Tanah 5-Slot)

File terkait: [`NodeVMC_ESP32/include/config.h`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeVMC_ESP32/include/config.h), [`NodeVMC_ESP32/src/runtime_config.cpp`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeVMC_ESP32/src/runtime_config.cpp), [`NodeVMC_ESP32/src/stm8_parser.cpp`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeVMC_ESP32/src/stm8_parser.cpp)

Setiap board `NodeVMC` memiliki **5 konektor sensor tanah (Probe 1 s/d Probe 5)**. Kamu bisa memilih slot mana saja yang aktif agar slot yang kosong/tidak dipasang tidak merusak nilai rata-rata kelembapan tanah (`vmc_avg`).

### Daftar Parameter `NodeVMC_ESP32`
| Parameter JSON | Tipe | Nilai Default | Penjelasan |
| :--- | :--- | :--- | :--- |
| `"node_id"` | String | `"Soga_VMC_1"` | Nama unik node VMC (`Soga_VMC_1`, `Soga_VMC_2`, ..., `Soga_VMC_N`). |
| `"gh_id"` | String | `"GH-001"` | Kode Greenhouse. |
| `"node_num"` | Integer | `3` | Nomor node pada topik MQTT `gh/<gh_id>/node/<node_num>/telemetry`. |
| `"vmc_slot"` | Integer | `1` | Nomor urut zona/lahan (`1..N` tanpa batas, tampil sebagai `LHN1`, `LHN2`, dst. di LCD). |
| `"target_ctrl"` | String | `"Soga_Tank_Node"` | ID `NodeControl` tujuan *pairing*. |
| `"active_probes"` | Array[5] | `[1, 1, 1, 1, 1]` | Status aktif Probe 1..5 (`1` = Aktif, `0` = Nonaktif). |
| `"probes"` | String | `"11111"` | Alternatif format string biner 5 karakter untuk mengatur Probe 1..5. |
| `"probe_mask"` | Integer | `31` (`0x1F`) | Alternatif format bitmask integer (`0..31`) untuk Probe 1..5. |
| `"auto_cutout"` | Integer | `0` | `1` = Otomatis abaikan probe jika nilai ADC mentah ekstrem (`<= 5` konslet atau `>= 1020` kabel putus/tercabut). |
| `"ssid"` | String | `"tempe kanget"` | Nama WiFi (SSID). |
| `"pass"` | String | `"critambekyafi"` | Password WiFi. |
| `"mqtt_host"` | String | `"10.21.27.83"` | IP Address Broker MQTT. |
| `"mqtt_port"` | Integer | `1883` | Port Broker MQTT. |

### Contoh Pengaturan Slot Probe Aktif/Nonaktif (Tanpa Reboot!)
Jika kamu hanya mengubah `active_probes`, `probes`, `probe_mask`, atau `auto_cutout`, perubahan **langsung aktif detik itu juga tanpa perlu me-reboot ESP32**:

1. **Hanya memakai Probe 1, 2, dan 3 (Probe 4 & 5 tidak dipasang)**:
   ```json
   {"cmd": "set_config", "active_probes": [1, 1, 1, 0, 0]}
   ```
   *(Hasil: `soil_moisture` tetap mengirim 5 angka `[70.0, 68.0, 72.0, 0.0, 0.0]`, tetapi `vmc_avg` dibagi 3 menjadi `70.0%`, bukan dibagi 5).*

2. **Hanya memakai Probe 1 dan Probe 5 + Aktifkan Proteksi Kabel Putus (`auto_cutout`)**:
   ```json
   {"cmd": "set_config", "active_probes": [1, 0, 0, 0, 1], "auto_cutout": 1}
   ```
   *(Atau dengan format string: `{"cmd": "set_config", "probes": "10001", "auto_cutout": 1}`)*

3. **Mengaktifkan kembali seluruh 5 Probe**:
   ```json
   {"cmd": "set_config", "active_probes": [1, 1, 1, 1, 1]}
   ```

### Contoh Skenario: Memasang 3 Node VMC (Atau Lebih) ke 1 NodeControl
- **Node VMC Zona 1 (Hanya pakai 3 probe pertama)**:
  ```json
  {"cmd": "set_config", "node_id": "Soga_VMC_1", "node_num": 21, "vmc_slot": 1, "target_ctrl": "Soga_Tank_Node", "active_probes": [1, 1, 1, 0, 0]}
  ```
- **Node VMC Zona 2 (Pakai semua 5 probe)**:
  ```json
  {"cmd": "set_config", "node_id": "Soga_VMC_2", "node_num": 22, "vmc_slot": 2, "target_ctrl": "Soga_Tank_Node", "active_probes": [1, 1, 1, 1, 1]}
  ```
- **Node VMC Zona 3 (Hanya pakai 2 probe pertama)**:
  ```json
  {"cmd": "set_config", "node_id": "Soga_VMC_3", "node_num": 23, "vmc_slot": 3, "target_ctrl": "Soga_Tank_Node", "active_probes": [1, 1, 0, 0, 0]}
  ```
*(Jika suatu saat ingin menambah `Soga_VMC_4`, `Soga_VMC_5`, dst., cukup set `"vmc_slot": 4`, `"vmc_slot": 5` dan `"target_ctrl": "Soga_Tank_Node"` pada alat baru tersebut).*

---

## 5. Konfigurasi & Perintah Kontrol `NodeControl` (`ESP32` + `STM32`)

File terkait: [`NodeControl_ESP32/src/runtime_config.cpp`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeControl_ESP32/src/runtime_config.cpp), [`NodeControl_ESP32/src/net_manager.cpp`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeControl_ESP32/src/net_manager.cpp), [`NodeControl_STM32/Core/Src/app_rtos.c`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeControl_STM32/Core/Src/app_rtos.c)

### A. Parameter NVS `NodeControl_ESP32`
| Parameter JSON | Tipe | Nilai Default | Penjelasan |
| :--- | :--- | :--- | :--- |
| `"node_id"` | String | `"Soga_Tank_Node"` | ID Kontroler ini (menjadi acuan pencocokan `"target_ctrl"` dari node sensor). |
| `"gh_id"` | String | `"GH-001"` | Kode Greenhouse. |
| `"node_num"` | Integer | `1` | Nomor urut kontroler untuk topik perintah `gh/<gh_id>/command/water/<node_num>`. |
| `"vpd_prefix"` | String | `"Soga_VPD"` | Prefix auto-discovery jika paket VPD tidak mencantumkan `target_ctrl`. |
| `"vmc_prefix"` | String | `"Soga_VMC"` | Prefix auto-discovery jika paket VMC tidak mencantumkan `target_ctrl`. |
| `"ssid"` | String | `"tempe kanget"` | Nama WiFi (SSID). |
| `"pass"` | String | `"critambekyafi"` | Password WiFi. |
| `"mqtt_host"` | String | `"10.21.27.83"` | IP Address Broker MQTT. |
| `"mqtt_port"` | Integer | `1883` | Port Broker MQTT. |

**Contoh mengubah konfigurasi `NodeControl_ESP32`**:
```json
{"cmd": "set_config", "node_id": "Soga_Tank_Node", "gh_id": "GH-001", "node_num": 1, "ssid": "WiFi_GH", "pass": "12345678", "mqtt_host": "192.168.1.100"}
```

---

### B. Perintah Kontrol Penyiraman & Resep ke `NodeControl_STM32`
Seluruh perintah di bawah ini dapat dikirimkan melalui **2 jalur**:
1. **Via MQTT** ke topik: `gh/<gh_id>/command/water/<node_num>` (Default: `gh/GH-001/command/water/1`)
2. **Via USB Serial Monitor `NodeControl_ESP32`** (Setiap JSON yang bukan `"cmd": "set_config"` otomatis diteruskan ke STM32 melalui `USART2`).

#### 1. Mengubah Mode Kerja (Otomatis vs Manual)
- **Aktifkan Mode OTOMATIS**:
  ```json
  {"auto_mode": 1}
  ```
- **Aktifkan Mode MANUAL**:
  ```json
  {"auto_mode": 0}
  ```

#### 2. Eksekusi Penyiraman Manual (Langsung Jalan & Bypass Masa Resapan)
- **Siram Air Saja ke Lahan** (Jika tandon habis, otomatis isi air baku dulu lalu siram ke lahan):
  ```json
  {"siram": 1}
  ```
- **Racik Nutrisi AB Mix + Aduk Sirkulasi + Siram ke Lahan**:
  ```json
  {"siram_nutrisi": 1}
  ```

#### 3. Mengubah Takaran / Resep Cairan Secara Dinamis (Satuan Liter)
Kamu bisa mengubah takaran kapan saja dari Dashboard/MQTT:
```json
{"vol_air": 4.0, "vol_a": 0.1, "vol_b": 0.1, "vol_out": 1.5}
```
- `"vol_air"`: Volume pengisian Air Baku (`RLY1`) saat tandon kosong (Liter).
- `"vol_a"`: Volume takaran Pekatan Pupuk A (`RLY2`) (Liter, misal `0.1` = 100 mL).
- `"vol_b"`: Volume takaran Pekatan Pupuk B (`RLY3`) (Liter, misal `0.1` = 100 mL).
- `"vol_out"`: Volume cairan yang disiramkan ke lahan per siklus (`RLY4` + `RLY6`) (Liter).

#### 4. Sinkronisasi Jam RTC STM32 Secara Manual (Opsional)
Secara default `NodeControl_ESP32` menyinkronkan jam WIB dari server NTP ke STM32 setiap 1 jam. Jika ingin mengatur jam secara manual:
```json
{"cmd": "sync_rtc", "h": 14, "m": 30, "s": 0}
```

---

## 6. Ringkasan Topik MQTT Ekosistem SOGA

Dengan `gh_id = "GH-001"`, berikut peta seluruh topik MQTT yang digunakan:

| Arah | Topik MQTT | Pengirim / Penerima | Keterangan |
| :--- | :--- | :--- | :--- |
| **PUB** | `gh/GH-001/node/<node_num>/telemetry` | Semua Node (`VPD`, `VMC`, `Control`) | Mengirim data sensor, `heartbeat` tandon, dan `control_state`. |
| **SUB** | `gh/GH-001/node/+/telemetry` | `NodeControl_ESP32` & Backend Go | `NodeControl` menangkap seluruh telemetri VPD & VMC untuk agregasi klaster. |
| **PUB/SUB** | `gh/GH-001/command/water/1` | Dashboard ➔ `NodeControl_ESP32` | Perintah `siram`, `siram_nutrisi`, `auto_mode`, dan update takaran `vol_*`. |
| **PUB** | `gh/GH-001/command/water/1/ack` | `NodeControl_ESP32` ➔ Dashboard | Konfirmasi selesai/error setelah eksekusi penyiraman manual (`DONE` / `ERROR`). |
| **PUB/SUB** | `gh/GH-001/config/<node_id>` | Dashboard/Admin ➔ Node Spesifik | Mengubah konfigurasi NVS jarak jauh (`set_config`, `get_config`, `reset_config`). |

---

## 7. Kalibrasi Sensor Fisik pada `NodeControl_STM32`

Jika kamu mengganti ukuran tandon atau jenis *flow sensor*, sesuaikan konstanta di [`NodeControl_STM32/Core/Inc/soga_config.h`](file:///d:/TIF/6/Capstone/FirmwareSOGA/NodeControl_STM32/Core/Inc/soga_config.h):

1. **`TANK_HEIGHT_CM`**: Jarak sensor ultrasonik `US1` ke dasar tandon saat tandon benar-benar kosong (cm).
2. **`TANK_EMPTY_DIST_CM`**: Jarak sensor `US1` ke permukaan air minimum aman agar pompa tidak masuk angin (cm).
   - Contoh: Tinggi tandon `30 cm`, batas air minimum `3 cm` dari dasar $\rightarrow$ `TANK_EMPTY_DIST_CM = 27.0f`.
3. **`TANK_AREA_CM2`**: Luas penampang tandon ($\text{cm}^2$).
   - Cara kalibrasi paling akurat: Tuangkan `5.0 Liter` ($5000\text{ mL}$) air ke tandon, ukur berapa cm kenaikan airnya ($\Delta h$), lalu hitung `5000.0 / delta_h`.
4. **`K_PULSE_BASE_FLOW1` & `K_PULSE_BASE_FLOW2`**: Jumlah pulsa sensor per 1 Liter air (default `450.0f` untuk YF-S201).
   - Jika setelah menakar `1.0 Liter` air yang keluar ternyata `1.2 Liter`, kalikan nilai lama dengan `1.0 / 1.2`.

