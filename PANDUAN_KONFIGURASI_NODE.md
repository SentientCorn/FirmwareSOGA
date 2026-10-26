# Panduan Konfigurasi & Kalibrasi Node SOGA

Panduan ini disusun sebagai **buku saku praktis** untuk mengatur identitas node, WiFi, MQTT, serta melakukan **kalibrasi sensor (tanah, ultrasonik, tandon, flow)** dan **tuning irigasi secara langsung (runtime)** tanpa perlu kompilasi atau flash ulang firmware.

---

## Daftar Isi

1. [Cheat Sheet (Copy-Paste Cepat)](#1-cheat-sheet-copy-paste-cepat)
2. [3 Cara Mengirim Perintah](#2-3-cara-mengirim-perintah)
3. [Pengaturan Identitas & WiFi Tiap Node](#3-pengaturan-identitas--wifi-tiap-node)
   - [3.1 Node VPD (Suhu & Kelembapan Udara)](#31-node-vpd-suhu--kelembapan-udara)
   - [3.2 Node VMC (Kelembapan Tanah)](#32-node-vmc-kelembapan-tanah)
   - [3.3 Node Control (Otak Irigasi & Tandon)](#33-node-control-otak-irigasi--tandon)
4. [Panduan Kalibrasi Sensor (Tanpa Flash Ulang)](#4-panduan-kalibrasi-sensor-tanpa-flash-ulang)
   - [4.1 Kalibrasi Sensor Tanah (Node VMC)](#41-kalibrasi-sensor-tanah-node-vmc)
   - [4.2 Kalibrasi Ultrasonik & Tandon (Node Control)](#42-kalibrasi-ultrasonik--tandon-node-control)
   - [4.3 Kalibrasi Flow Sensor (Node Control)](#43-kalibrasi-flow-sensor-node-control)
5. [Perintah Harian & Parameter Irigasi (Node Control)](#5-perintah-harian--parameter-irigasi-node-control)
   - [5.1 Perintah Operasional Harian](#51-perintah-operasional-harian)
   - [5.2 Tuning Parameter Kontrol Otomatis](#52-tuning-parameter-kontrol-otomatis)
6. [Daftar Topik MQTT](#6-daftar-topik-mqtt)

---

## 1. Cheat Sheet (Copy-Paste Cepat)

Semua blok JSON di bawah ini **siap di-copy-paste langsung** ke Serial Monitor (`115200` baud) atau MQTT tanpa perlu menghapus komentar.

### Cek Status & Konfigurasi Saat Ini
```json
{"cmd":"get_config"}
```

### Kalibrasi Cepat Sensor Tanah (`NodeVMC_ESP32`)
* **Rekam titik kering (semua probe sekaligus saat di udara/tanah kering):**
  ```json
  {"cmd":"cal_capture","probe":0,"point":"dry"}
  ```
* **Rekam titik basah (semua probe sekaligus saat dicelup air/tanah jenuh):**
  ```json
  {"cmd":"cal_capture","probe":0,"point":"wet"}
  ```
* **Cek angka ADC mentah & batas kalibrasi tanah:**
  ```json
  {"cmd":"get_cal"}
  ```

### Kalibrasi Cepat Tandon & Flow (`NodeControl_STM32`)
* **Simpan jarak dasar tandon (saat tandon kosong):**
  ```json
  {"cmd":"cal_tank","action":"bottom"}
  ```
* **Mulai hitung pulsa Flow 2 (Outflow ke lahan):**
  ```json
  {"cmd":"cal_flow","flow":2,"action":"start"}
  ```
* **Selesai hitung Flow 2 (misal air tertampung 1.5 Liter):**
  ```json
  {"cmd":"cal_flow","flow":2,"action":"finish","liters":1.5}
  ```

### Kontrol Irigasi Cepat (`NodeControl_STM32`)
* **Siram Air Biasa (Manual):** `{"cmd":"siram"}`
* **Siram + Racik Nutrisi AB (Manual):** `{"cmd":"siram_nutrisi"}`
* **Aktifkan Mode Otomatis:** `{"cmd":"auto_mode","val":1}`
* **Matikan Mode Otomatis (Manual):** `{"cmd":"auto_mode","val":0}`

---

## 2. 3 Cara Mengirim Perintah

Anda bebas memilih salah satu dari 3 jalur berikut untuk mengatur node:

| Metode | Kapan Digunakan? | Cara Pakai |
| :--- | :--- | :--- |
| **1. USB Serial** | Saat setup awal di meja kerja atau kalibrasi langsung di dekat alat. | Colok kabel USB ke ESP32 $\rightarrow$ Buka Serial Monitor (**Baudrate `115200`**, akhiran **Newline / NL & CR**) $\rightarrow$ Paste JSON lalu tekan Enter. |
| **2. MQTT Remote** | Saat alat sudah terpasang di greenhouse dan terhubung ke WiFi. | Publish JSON ke topik `gh/<gh_id>/cmd/<node_id>` (contoh: `gh/GH-001/cmd/Soga_Tank_Node`) menggunakan aplikasi seperti **MQTT Explorer**. |
| **3. WiFi Portal** | Saat ganti nama/password WiFi di lapangan menggunakan HP tanpa laptop. | Jika gagal konek WiFi selama 15 detik (atau tahan tombol `BOOT` 3 detik), konek ke WiFi AP **`SOGA-Setup-<NamaNode>`** (password: `sogasetup`) lalu buka **`http://192.168.4.1`**. |

---

## 3. Pengaturan Identitas & WiFi Tiap Node

Setiap node menyimpan pengaturannya secara permanen di memori internal (**NVS ESP32**), sehingga **tidak hilang meskipun listrik mati**.

### 3.1 Node VPD (Suhu & Kelembapan Udara)

Node VPD membaca sensor DHT22 dan mengirimkan data ke Node Control melalui **ESP-NOW** serta ke server melalui **MQTT**.

* **Ganti Identitas & Pasangkan ke Node Control:**
  ```json
  {"cmd":"set_config","node_id":"Soga_VPD_1","node_num":1,"gh_id":"GH-001","target_ctrl":"Soga_Tank_Node"}
  ```
  > **Catatan:** Jika Anda memasang 2 sensor VPD di greenhouse yang sama, bedakan `node_id` dan `node_num`-nya (misal `Soga_VPD_1` dengan `node_num: 1`, dan `Soga_VPD_2` dengan `node_num: 2`), tetapi pastikan **`target_ctrl` sama** (`Soga_Tank_Node`). Node Control dan Dashboard Web akan otomatis menghitung rata-rata dari kedua sensor tersebut.

* **Ganti WiFi & Broker MQTT:**
  ```json
  {"cmd":"set_config","wifi_ssid":"WiFi_Kebun","wifi_pass":"rahasia123","mqtt_host":"broker.hivemq.com","mqtt_port":1883}
  ```

---

### 3.2 Node VMC (Kelembapan Tanah)

Node VMC membaca 1 s.d. 5 sensor tanah melalui papan akuisisi STM8 dan mengirim rata-ratanya ke Node Control.

* **Pilih Slot Probe Tanah yang Dipasang (`sensor_mask`):**
  Agar slot yang kosong (tidak dipasangi sensor) **tidak merusak nilai rata-rata kelembapan tanah**, pilih hanya nomor slot (`1` s.d. `5`) yang benar-benar terpasang kabel sensor menggunakan array `"probes"`:
  ```json
  {"cmd":"set_config","probes":[1]}
  ```
  Contoh jika memasang 3 sensor di slot 1, 2, dan 3:
  ```json
  {"cmd":"set_config","probes":[1,2,3]}
  ```

* **Ganti Identitas & Pasangkan ke Node Control:**
  ```json
  {"cmd":"set_config","node_id":"Soga_Soil_1","node_num":1,"gh_id":"GH-001","target_ctrl":"Soga_Tank_Node","probes":[1,2]}
  ```

---

### 3.3 Node Control (Otak Irigasi & Tandon)

Node Control terdiri dari **ESP32** (komunikasi WiFi/MQTT/ESP-NOW) dan **STM32F401** (otak kontrol irigasi, pompa, valve, ultrasonik, flow sensor, dan layar LCD).

* **Atur Identitas Node Control:**
  ```json
  {"cmd":"set_config","node_id":"Soga_Tank_Node","node_num":1,"gh_id":"GH-001"}
  ```
  > **Penting:** Nama `node_id` di sini harus sama persis dengan isi `target_ctrl` pada semua Node VPD dan Node VMC di greenhouse tersebut.

---

## 4. Panduan Kalibrasi Sensor (Tanpa Flash Ulang)

Semua hasil kalibrasi di bawah ini langsung disimpan ke memori permanen (**NVS** pada Node VMC, dan **Flash Sector 5** pada STM32 Node Control).

---

### 4.1 Kalibrasi Sensor Tanah (Node VMC)

#### Mengapa Perlu Dikalibrasi?
Papan STM8 pada Node VMC membaca tegangan sensor tanah sebagai **angka mentah ADC (`0` s.d. `1023`)**:
* Saat sensor **kering** (di udara bebas atau tanah kering kerontang), nilai ADC tinggi (sekitar `750` – `900`).
* Saat sensor **basah kuyup** (dicelup air atau tanah jenuh air), nilai ADC turun (sekitar `300` – `450`).

ESP32 kemudian menerjemahkan rentang `[ADC Kering .. ADC Basah]` tersebut menjadi **`0%` s.d. `100%`**. Karena tiap sensor dan jenis media tanam punya batas ADC yang sedikit berbeda, tersedia fitur kalibrasi langsung lewat JSON.

---

#### Cara 1: Kalibrasi Otomatis / Live Capture (Paling Mudah & Disarankan)

Gunakan cara ini saat Anda memegang fisik sensor tanah. Anda tidak perlu menghitung angka ADC sendiri—ESP32 akan otomatis merekam nilai pembacaan sensor saat itu juga.

**Langkah 1 — Pastikan STM8 Sudah Mengirim Data**
Colok USB ke `NodeVMC_ESP32` (atau pantau lewat MQTT), tunggu sekitar 5 detik hingga muncul log pembacaan sensor dari STM8, atau kirim perintah cek:
```json
{"cmd":"get_cal"}
```
Balasan dari node akan menampilkan nilai `last_raw` (pembacaan ADC mentah saat ini untuk probe 1–5):
```json
{"node_id":"Soga_Soil_1","cal_dry":[840,840,840,840,840],"cal_wet":[360,360,360,360,360],"last_raw":[815,822,0,0,0],"last_pct":[5,3,0,0,0]}
```

**Langkah 2 — Rekam Titik Kering (`0%` / `"dry"`)**
1. Lap bersih dan keringkan garpu/probe sensor tanah (biarkan di udara terbuka atau tancapkan ke sampel media tanam yang benar-benar kering).
2. Tunggu 5–10 detik agar pembacaan stabil.
3. Kirim perintah rekam titik kering:
   * **Untuk semua probe sekaligus (`probe: 0`):**
     ```json
     {"cmd":"cal_capture","probe":0,"point":"dry"}
     ```
   * **Atau khusus 1 probe saja (misal Probe 1):**
     ```json
     {"cmd":"cal_capture","probe":1,"point":"dry"}
     ```

**Langkah 3 — Rekam Titik Basah (`100%` / `"wet"`)**
1. Celupkan bagian bilah sensor ke dalam segelas air (jangan sampai modul elektroniknya ikut terendam) atau tancapkan ke media tanam yang baru saja disiram sampai jenuh.
2. Tunggu 5–10 detik agar pembacaan stabil.
3. Kirim perintah rekam titik basah:
   * **Untuk semua probe sekaligus (`probe: 0`):**
     ```json
     {"cmd":"cal_capture","probe":0,"point":"wet"}
     ```
   * **Atau khusus 1 probe saja (misal Probe 1):**
     ```json
     {"cmd":"cal_capture","probe":1,"point":"wet"}
     ```

**Selesai!** Nilai kalibrasi langsung tersimpan di NVS dan pembacaan persen (`0–100%`) langsung akurat.

---

#### Cara 2: Input Angka ADC Manual (`set_cal`)

Jika Anda sudah mengetahui angka ADC kering dan basah untuk sensor Anda, Anda bisa langsung memasukkannya tanpa harus mencelupkan sensor:

* **Atur manual untuk 1 probe tertentu (misal Probe 1: kering = `830`, basah = `370`):**
  ```json
  {"cmd":"set_cal","probe":1,"dry":830,"wet":370}
  ```
* **Atur manual untuk semua probe sekaligus (`probe: 0`):**
  ```json
  {"cmd":"set_cal","probe":0,"dry":830,"wet":370}
  ```

#### Reset Kalibrasi Tanah ke Bawaan Pabrik
Jika ingin mengembalikan seluruh probe ke nilai standar (`dry = 840`, `wet = 360`):
```json
{"cmd":"reset_cal"}
```

---

### 4.2 Kalibrasi Ultrasonik & Tandon (Node Control)

Sensor ultrasonik dipasang di atas tandon menghadap ke bawah. Node Control menghitung **Tinggi Air** dan **Volume Air (Liter)** menggunakan rumus:
$$\text{Tinggi Air (cm)} = \text{Tinggi Dasar Tandon (cm)} - \text{Jarak Bacaan Ultrasonik (cm)}$$
$$\text{Volume Air (Liter)} = \frac{\text{Tinggi Air (cm)} \times \text{Luas Alas Tandon (cm}^2\text{)}}{1000}$$

#### A. Mengatur Luas Alas Tandon (`tank_area`)
Ukur dimensi bagian dalam tandon Anda dalam satuan **cm**:
* **Tandon Kotak:** $\text{Panjang (cm)} \times \text{Lebar (cm)}$
* **Tandon Silinder/Bulat:** $3.1416 \times r \times r$ (di mana $r$ adalah jari-jari dalam cm)

Contoh: Tandon silinder berdiameter `80 cm` ($r = 40\text{ cm}$) memiliki luas alas $3.1416 \times 40 \times 40 = 5026.5\text{ cm}^2$. Simpan dengan perintah:
```json
{"cmd":"set_param","tank_area":5026.5,"save":1}
```

#### B. Kalibrasi Titik Dasar & Batas Habis Tandon (`cal_tank`)
1. **Saat tandon kosong** (atau ukur jarak dari sensor ke dasar tandon), rekam posisi dasar tandon:
   * **Otomatis dari bacaan ultrasonik saat ini:**
     ```json
     {"cmd":"cal_tank","action":"bottom"}
     ```
   * **Atau isi manual dengan meteran (misal tinggi sensor ke dasar tandon = `115 cm`):**
     ```json
     {"cmd":"set_param","tank_height":115.0,"save":1}
     ```
2. **Saat air berada di batas minimum aman pompa** (agar pompa tidak menghisap angin), rekam batas air habis:
   * **Otomatis dari posisi air saat ini:**
     ```json
     {"cmd":"cal_tank","action":"empty"}
     ```
   * **Atau isi manual jarak sensor ke batas air minimum (misal `105 cm`):**
     ```json
     {"cmd":"set_param","tank_empty":105.0,"save":1}
     ```

#### C. Koreksi Akurasi Jarak Ultrasonik (`cal_us`) — *Opsional*
Jika bacaan jarak ultrasonik meleset beberapa cm dibanding meteran asli:
* **Koreksi 1-Titik (Geser Offset):** Ukur jarak sensor ke permukaan air pakai meteran (misal `42.5 cm`), lalu kirim:
  ```json
  {"cmd":"cal_us","action":"point1","actual_cm":42.5}
  ```
* **Reset Koreksi Ultrasonik:**
  ```json
  {"cmd":"cal_us","action":"reset"}
  ```

---

### 4.3 Kalibrasi Flow Sensor (Node Control)

Node Control memiliki 3 jalur pembacaan Flow Sensor (`flow: 1`, `flow: 2`, `flow: 3`):
* **`flow: 1`** = Jalur Pengisian Air Baku (Inlet Tandon)
* **`flow: 2`** = Jalur Distribusi ke Lahan / Drip (Outflow Pompa Utama)
* **`flow: 3`** = Jalur Injeksi Nutrisi A / B

#### Langkah Praktis Kalibrasi Flow Sensor (Metode Gelas Ukur / Ember Takar)

1. **Mulai Penghitungan Pulsa** (contoh untuk `flow: 2` / Outflow):
   ```json
   {"cmd":"cal_flow","flow":2,"action":"start"}
   ```
2. **Alirkan Air & Tampung:** Nyalakan pompa/keran hingga air mengalir melewati flow sensor dan tampung ke dalam wadah takar/gelas ukur (minimal 1–2 Liter agar akurat), lalu matikan aliran.
3. **Masukkan Volume Asli yang Tertampung:** Misalnya air di wadah takar terukur **`1.45` Liter**, kirim perintah:
   ```json
   {"cmd":"cal_flow","flow":2,"action":"finish","liters":1.45}
   ```
   STM32 otomatis menghitung konstanta **Pulsa per Liter (PPL)** baru dan menyimpannya ke Flash secara permanen!

> **Cek jumlah pulsa saat air sedang mengalir (tanpa menghentikan kalibrasi):**
> ```json
> {"cmd":"cal_flow","flow":2,"action":"status"}
> ```

---

## 5. Perintah Harian & Parameter Irigasi (Node Control)

Semua perintah pada bab ini dikirim ke **Node Control** (via Serial USB `NodeControl_ESP32` atau MQTT `gh/<gh_id>/cmd/<node_id>`). Setiap kali Anda meminta atau mengubah parameter, STM32 akan membalas JSON lengkap di Serial dan topik MQTT `gh/<gh_id>/params/<node_id>`.

### 5.1 Perintah Operasional Harian

| Tujuan | Contoh JSON | Keterangan |
| :--- | :--- | :--- |
| **Siram Air Biasa** | `{"cmd":"siram"}` | Menjalankan siklus irigasi air biasa (tanpa nutrisi AB). |
| **Siram + Nutrisi AB** | `{"cmd":"siram_nutrisi"}` | Menjalankan siklus peracikan nutrisi A+B, pengadukan, lalu distribusi ke lahan. |
| **Mode Otomatis ON/OFF** | `{"cmd":"auto_mode","val":1}` | `1` = Mode AUTO (otomatis berdasarkan sensor VMC & VPD), `0` = Mode MANUAL. |
| **Target Air Baku (Liter)** | `{"cmd":"vol_air","val":20.0}` | Volume pengisian air baku ke tandon pencampur. |
| **Target Nutrisi A (Liter)** | `{"cmd":"vol_a","val":0.5}` | Volume takaran larutan stok pupuk A. |
| **Target Nutrisi B (Liter)** | `{"cmd":"vol_b","val":0.5}` | Volume takaran larutan stok pupuk B. |
| **Target Distribusi (Liter)** | `{"cmd":"vol_out","val":20.0}` | Volume air yang dipompa keluar ke pipa drip lahan setiap kali menyiram. |

---

### 5.2 Tuning Parameter Kontrol Otomatis

Untuk melihat seluruh nilai parameter yang aktif di STM32 saat ini, kirim:
```json
{"cmd":"get_params"}
```

Untuk mengubah satu atau beberapa parameter sekaligus **dan langsung menyimpannya ke Flash STM32 (`"save": 1`)**, gunakan perintah `set_param`.

#### Contoh Mengubah Beberapa Parameter Sekaligus:
```json
{"cmd":"set_param","deadband":2.0,"dwell_s":900,"nut_int_min":1440,"save":1}
```

#### Tabel Lengkap Parameter `set_param` pada STM32

| Nama Field JSON | Nilai Bawaan | Satuan | Fungsi & Penjelasan |
| :--- | :---: | :---: | :--- |
| **`sp_base`** | `65.0` | `%` | Target dasar kelembapan tanah (VMC) saat kondisi cuaca normal. |
| **`sp_gain`** | `8.0` | `%/kPa` | Kenaikan target kelembapan tanah otomatis saat udara panas/kering (VPD > 1.0 kPa). |
| **`sp_min`** | `60.0` | `%` | Batas minimum target kelembapan tanah. |
| **`sp_max`** | `80.0` | `%` | Batas maksimum target kelembapan tanah. |
| **`deadband`** | `3.0` | `%` | Toleransi jarak bawah sebelum menyiram. Contoh: jika target `65%` dan deadband `3%`, penyiraman otomatis baru menyala saat tanah turun di bawah **`62%`**. |
| **`dwell_s`** | `1200` | `detik` | **Waktu Tunggu Meresap** setelah selesai menyiram (`1200` detik = 20 menit). Mencegah pompa menyiram berulang kali sebelum air sempat meresap ke sensor tanah. |
| **`mix_s`** | `60` | `detik` | Durasi pompa sirkulasi mengaduk tandon setelah nutrisi A & B dimasukkan. |
| **`nut_int_min`** | `1440` | `menit` | **Jadwal Interval Nutrisi** dalam mode AUTO (`1440` menit = 24 jam sekali). Jika belum waktunya nutrisi tetapi tanah kering, sistem hanya menyiram air biasa. Isi `0` jika ingin selalu menyiram dengan nutrisi. |
| **`vmc_mode`** | `0` | `0 / 1` | Cara menggabungkan beberapa Node VMC: `0` = Rata-rata semua node tanah, `1` = Gunakan nilai terendah (paling kering / konservatif). |
| **`vmc_failsafe`** | `70.0` | `%` | Nilai kelembapan tanah darurat jika seluruh Node VMC mati/putus komunikasi (> 5 menit), agar sistem tidak menyiram terus-menerus tanpa henti. |
| **`fault_retry_s`** | `300` | `detik` | Jeda waktu tunggu (`300` detik = 5 menit) sebelum mencoba lagi jika terjadi error pompa/air habis. Isi `0` untuk mengunci sistem sampai ditekan manual. |
| **`auto_boot`** | `1` | `0 / 1` | Mode awal saat STM32 baru dinyalakan: `1` = Langsung AUTO, `0` = Mulai di MANUAL. |
| **`flow1_ppl`** | `450.0` | `pulsa/L` | Konstanta kalibrasi Flow Sensor 1 (Air Baku). |
| **`flow2_ppl`** | `450.0` | `pulsa/L` | Konstanta kalibrasi Flow Sensor 2 (Distribusi Lahan). |
| **`flow3_ppl`** | `450.0` | `pulsa/L` | Konstanta kalibrasi Flow Sensor 3 (Nutrisi A/B). |
| **`tank_height`** | `120.0` | `cm` | Jarak sensor ultrasonik ke dasar tandon. |
| **`tank_empty`** | `110.0` | `cm` | Jarak bacaan ultrasonik saat air di batas minimum aman pompa. |
| **`tank_area`** | `5000.0` | `cm²` | Luas penampang alas tandon. |

#### Perintah Manajemen Memori Flash STM32
* **Simpan perubahan saat ini ke Flash secara manual:**
  ```json
  {"cmd":"save_params"}
  ```
* **Kembalikan seluruh parameter & kalibrasi STM32 ke bawaan pabrik:**
  ```json
  {"cmd":"reset_params"}
  ```

---

## 6. Daftar Topik MQTT

Ganti `<gh_id>` dengan ID Greenhouse (contoh: `GH-001`) dan `<node_id>` dengan ID masing-masing node (contoh: `Soga_Tank_Node`, `Soga_Soil_1`, `Soga_VPD_1`):

| Arah | Topik MQTT | Isi Pesan |
| :--- | :--- | :--- |
| **Kirim Perintah (Anda $\rightarrow$ Node)** | `gh/<gh_id>/cmd/<node_id>` | Semua perintah JSON (`set_config`, `get_cal`, `cal_capture`, `set_param`, `siram`, dll.) |
| **Balasan Config ESP32 (Node $\rightarrow$ Anda)** | `gh/<gh_id>/config/<node_id>` | Balasan JSON dari `get_config`, `get_cal`, `cal_capture`, `set_cal` |
| **Balasan Parameter STM32 (Node $\rightarrow$ Anda)** | `gh/<gh_id>/params/<node_id>` | Balasan JSON dari `get_params`, `set_param`, `cal_flow`, `cal_tank`, `cal_us` |
| **Data Telemetry Reguler** | `gh/<gh_id>/telemetry` | Data sensor berkala untuk Dashboard SOGA-Monitoring |
| **Status Kesehatan Node** | `gh/<gh_id>/health` | Status RSSI WiFi, Uptime, dan Online/Offline (`LWT`) |

Ganti `<gh_id>` dengan ID Greenhouse (contoh: `GH-001`) dan `<node_id>` dengan ID masing-masing node (contoh: `Soga_Tank_Node`, `Soga_Soil_1`, `Soga_VPD_1`):

| Arah | Topik MQTT | Isi Pesan |
| :--- | :--- | :--- |
| **Kirim Perintah (Anda $\rightarrow$ Node)** | `gh/<gh_id>/cmd/<node_id>` | Semua perintah JSON (`set_config`, `get_cal`, `cal_capture`, `set_param`, `siram`, dll.) |
| **Balasan Config ESP32 (Node $\rightarrow$ Anda)** | `gh/<gh_id>/config/<node_id>` | Balasan JSON dari `get_config`, `get_cal`, `cal_capture`, `set_cal` |
| **Balasan Parameter STM32 (Node $\rightarrow$ Anda)** | `gh/<gh_id>/params/<node_id>` | Balasan JSON dari `get_params`, `set_param`, `cal_flow`, `cal_tank`, `cal_us` |
| **Data Telemetry Reguler** | `gh/<gh_id>/telemetry` | Data sensor berkala untuk Dashboard SOGA-Monitoring |
| **Status Kesehatan Node** | `gh/<gh_id>/health` | Status RSSI WiFi, Uptime, dan Online/Offline (`LWT`) |

