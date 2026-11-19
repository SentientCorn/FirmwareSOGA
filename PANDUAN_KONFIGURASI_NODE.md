# Panduan Konfigurasi & Kalibrasi Node SOGA

Panduan ini disusun sebagai **buku saku praktis** untuk mengatur identitas node, WiFi, MQTT, serta melakukan **kalibrasi sensor (tanah, ultrasonik, tandon, flow)** dan **tuning irigasi secara langsung (runtime)** tanpa perlu kompilasi atau flash ulang firmware.

---

## Daftar Isi

1. [Cheat Sheet (Copy-Paste Cepat)](#1-cheat-sheet-copy-paste-cepat)
2. [Arsitektur Komunikasi & Cara Mengirim Perintah](#2-arsitektur-komunikasi--cara-mengirim-perintah)
3. [Pengaturan Identitas & WiFi Tiap Node](#3-pengaturan-identitas--wifi-tiap-node)
   - [3.1 Node VPD (Suhu & Kelembapan Udara)](#31-node-vpd-suhu--kelembapan-udara)
   - [3.2 Node VMC (Kelembapan Tanah)](#32-node-vmc-kelembapan-tanah)
   - [3.3 Node Control (Otak Irigasi & Tandon)](#33-node-control-otak-irigasi--tandon)
4. [Panduan Kalibrasi Sensor (Tanpa Flash Ulang)](#4-panduan-kalibrasi-sensor-tanpa-flash-ulang)
   - [4.1 Kalibrasi Sensor Tanah (Node VMC)](#41-kalibrasi-sensor-tanah-node-vmc)
   - [4.2 Kalibrasi Ultrasonik & Tandon (Node Control)](#42-kalibrasi-ultrasonik--tandon-node-control)
   - [4.3 Pengaturan Laju Alir Valve/Pompa & Lahan (Node Control)](#43-pengaturan-laju-alir-valvepompa--lahan-node-control)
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

### Kalibrasi Cepat Tandon & Laju Alir (`NodeControl_STM32`)
* **Simpan jarak dasar tandon (saat tandon kosong):**
  ```json
  {"cmd":"cal_tank","action":"bottom"}
  ```
* **Simpan batas air minimum aman pompa:**
  ```json
  {"cmd":"cal_tank","action":"empty"}
  ```
* **Atur debit Nutrisi A & B (misal `0.015` L/detik = 15 mL/detik) & kebutuhan air lahan (`0.5` L/%):**
  ```json
  {"cmd":"set_param","rate_a":0.015,"rate_b":0.015,"l_per_pct":0.5,"save":1}
  ```

### Kontrol Irigasi Cepat (`NodeControl_STM32`)
* **Siram Air Biasa (Manual):** `{"cmd":"siram"}`
* **Siram + Racik Nutrisi AB (Manual):** `{"cmd":"siram_nutrisi"}`
* **Aktifkan Mode Otomatis:** `{"cmd":"auto_mode","val":1}`
* **Matikan Mode Otomatis (Manual):** `{"cmd":"auto_mode","val":0}`

---

## 2. Arsitektur Komunikasi & Cara Mengirim Perintah

Sistem SOGA Farm kini menggunakan arsitektur **Local-First Star Gateway (Opsi 1)**:
* **`NodeVPD` & `NodeVMC` (Node Sensor Lahan)** **tidak perlu lagi koneksi ke Wi-Fi Router maupun Broker MQTT**. Sensor berkomunikasi langsung secara lokal ke **`NodeControl`** melalui protokol **ESP-NOW Broadcast + Auto-Channel Lock** (`17 dBm`, bisa dinaikkan ke `19.5 dBm` via makro `WIFI_TX_POWER_LEVEL` atau dikunci ke `802.11b Long-Range` dengan `WIFI_FORCE_11B_LONGRANGE = 1` di `config.h`).
* **Report-by-Exception (Hemat Trafik & Anti Self-Heating):**
  * **Node VPD (`DHT22`)**: Sampling setiap **20 detik**, kirim data tiap **60 detik** atau instan jika VPD berubah $\ge \mathbf{0.15\text{ kPa}}$.
  * **Node VMC (`STM8` + `ESP32`)**: STM8 sampling ADC setiap **10 detik**, ESP32 kirim data tiap **3 menit (180 detik)** atau instan jika rata-rata kelembapan tanah berubah $\ge \mathbf{1.5\%}$.
* **`NodeControl_ESP32` (Central Hub)** satu-satunya perangkat yang menghubungkan greenhouse ke **Wi-Fi Router & Broker MQTT**, sekaligus mem-forward perintah kalibrasi/konfigurasi dari MQTT ke node sensor melalui ESP-NOW.

Anda bebas memilih salah satu dari 3 jalur berikut untuk mengatur node:

| Metode | Kapan Digunakan? | Cara Pakai |
| :--- | :--- | :--- |
| **1. USB Serial** | Saat setup awal di meja kerja atau kalibrasi langsung di dekat alat. | Colok kabel USB ke ESP32 $\rightarrow$ Buka Serial Monitor (**Baudrate `115200`**, akhiran **Newline / NL & CR**) $\rightarrow$ Paste JSON lalu tekan Enter. |
| **2. MQTT Remote** | Saat `NodeControl` sudah terhubung ke Wi-Fi & Broker. | Publish JSON ke topik `gh/<gh_id>/config/<node_id>` (otomatis diteruskan via ESP-NOW jika ditujukan ke `NodeVPD` / `NodeVMC`), atau `gh/<gh_id>/command/water/<node_num>` untuk perintah irigasi/tuning STM32. |
| **3. WiFi Portal** | Saat ingin mengubah Wi-Fi/ID menggunakan HP tanpa laptop. | Kirim `{"cmd":"start_portal"}` di Serial $\rightarrow$ konek ke WiFi AP **`SOGA-CFG-<NodeID>`** $\rightarrow$ buka **`http://192.168.4.1`**. |

---

## 3. Pengaturan Identitas & WiFi Tiap Node

Setiap node menyimpan pengaturannya secara permanen di memori internal (**NVS ESP32**), sehingga **tidak hilang meskipun listrik mati**.

### 3.1 Node VPD (Suhu & Kelembapan Udara)

Node VPD mengirimkan telemetri langsung ke `NodeControl` via **ESP-NOW** (cukup atur identitas & pasangan kontrolernya—tidak perlu isi SSID/password Wi-Fi di Node VPD).

* **Ganti Identitas & Pasangkan ke Node Control:**
  ```json
  {"cmd":"set_config","node_id":"Soga_VPD_1","node_num":1,"gh_id":"GH-001","target_ctrl":"Soga_Tank_Node"}
  ```
  > **Catatan:** Jika Anda memasang 2 sensor VPD di greenhouse yang sama, bedakan `node_id` dan `node_num`-nya (misal `Soga_VPD_1` dengan `node_num: 1`, dan `Soga_VPD_2` dengan `node_num: 2`), tetapi pastikan **`target_ctrl` sama** (`Soga_Tank_Node`). Node Control dan Dashboard Web akan otomatis menghitung rata-rata dari kedua sensor tersebut.

---

### 3.2 Node VMC (Kelembapan Tanah)

Node VMC membaca 1 s.d. 5 sensor tanah melalui papan akuisisi STM8 dan mengirim rata-ratanya via **ESP-NOW** ke `NodeControl`.

* **Pilih Slot Probe Tanah yang Dipasang (`active_probes` / `probes`):**
  Agar slot yang kosong (tidak dipasangi sensor) **tidak merusak nilai rata-rata kelembapan tanah**, tandai slot (`1..5`) yang benar-benar terpasang sensor (`1` = aktif, `0` = kosong):
  ```json
  {"cmd":"set_config","active_probes":[1,0,0,0,0]}
  ```
  Contoh jika memasang 3 sensor di slot 1, 2, dan 3:
  ```json
  {"cmd":"set_config","active_probes":[1,1,1,0,0]}
  ```

* **Ganti Identitas & Pasangkan ke Node Control:**
  ```json
  {"cmd":"set_config","node_id":"Soga_VMC_1","node_num":3,"vmc_slot":1,"gh_id":"GH-001","target_ctrl":"Soga_Tank_Node","active_probes":[1,1,0,0,0]}
  ```

---

### 3.3 Node Control (Central Hub, WiFi/MQTT Gateway & Otak Irigasi)

Node Control terdiri dari **ESP32** (Central Hub ESP-NOW + Gateway Wi-Fi/MQTT) dan **STM32F401** (otak kontrol irigasi, pompa, valve, ultrasonik, flow sensor, dan layar LCD). Saat router mati, ESP32 otomatis **parkir di Channel 1** dengan jeda reconnect **15 detik** agar tetap menerima data sensor lokal secara *real-time*.

* **Atur Identitas, Wi-Fi & Broker MQTT (Cukup di Node Control Saja):**
  ```json
  {"cmd":"set_config","node_id":"Soga_Tank_Node","node_num":2,"gh_id":"GH-001","ssid":"WiFi_Kebun","pass":"rahasia123","mqtt_host":"10.21.27.83","mqtt_port":1883}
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
     {"cmd":"set_param","tank_h":115.0,"save":1}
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

### 4.3 Pengaturan Laju Alir Valve/Pompa & Lahan (Node Control)

Pengisian air baku dan distribusi irigasi diukur menggunakan **perubahan volume ultrasonik (`US1`)**, sedangkan injeksi **Nutrisi A & B** (dan cadangan jika ultrasonik bermasalah) menggunakan **laju alir waktu (Liter/detik)**.

#### A. Mengukur & Mengatur Laju Alir Nutrisi A/B (`rate_a`, `rate_b`) & Air/Outflow (`rate_air`, `rate_out`)
1. Buka jalur valve secara manual selama tepat **10 detik** dan tampung cairan ke gelas ukur.
2. Bagi volume yang tertampung (dalam Liter) dengan **10 detik**.
   * Contoh: tertampung `150 mL` (`0.15 Liter`) dalam `10 detik` $\rightarrow$ $\frac{0.15}{10} = \mathbf{0.015\text{ L/detik}}$.
3. Simpan nilai laju alir tersebut ke Flash STM32:
   ```json
   {"cmd":"set_param","rate_a":0.015,"rate_b":0.015,"rate_air":0.050,"rate_out":0.080,"save":1}
   ```

#### B. Mengatur Takaran Proporsional per Kelembapan Tanah (`l_per_pct`)
* Isi `l_per_pct` dengan estimasi kebutuhan air (Liter) untuk menaikkan **$1\%$ kelembapan tanah** di seluruh greenhouse. Sistem otomatis menyesuaikan volume air (dibatasi `0.5 L` s.d. `vol_air`) dan terus mempelajari nilai nyatanya setiap selesai masa resapan:
  ```json
  {"cmd":"set_param","l_per_pct":0.50,"save":1}
  ```
* Jika ingin menonaktifkan perhitungan dinamis dan selalu memakai volume tetap `vol_out`, isi `"l_per_pct":0`:
  ```json
  {"cmd":"set_param","l_per_pct":0,"vol_out":1.5,"save":1}
  ```

---

## 5. Perintah Harian & Parameter Irigasi (Node Control)

Semua perintah pada bab ini dikirim ke **Node Control** (via Serial USB `NodeControl_ESP32` atau MQTT `gh/<gh_id>/command/water/<node_num>`). Setiap kali Anda meminta atau mengubah parameter, STM32 akan membalas JSON lengkap di Serial dan topik MQTT `gh/<gh_id>/params/<node_id>`.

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
| **`fault_retry_s`** | `60` | `detik` | Jeda waktu tunggu sebelum mencoba lagi jika terjadi error/tandon kosong. |
| **`timeout_s`** | `180` | `detik` | Batas waktu maksimal penakaran berbasis ultrasonik sebelum dianggap gagal. |
| **`auto_boot`** | `0` | `0 / 1` | Mode awal saat STM32 baru dinyalakan: `1` = Langsung AUTO, `0` = Mulai di MANUAL. |
| **`rate_air`** | `0.050` | `L/dtk` | Debit cadangan pengisian Air Baku (jika sensor ultrasonik tidak terbaca). |
| **`rate_a`** | `0.015` | `L/dtk` | Debit laju alir penakaran Nutrisi A (`15 mL/dtk = 0.015 L/dtk`). |
| **`rate_b`** | `0.015` | `L/dtk` | Debit laju alir penakaran Nutrisi B (`15 mL/dtk = 0.015 L/dtk`). |
| **`rate_out`** | `0.080` | `L/dtk` | Debit cadangan pompa irigasi keluar (jika sensor ultrasonik tidak terbaca). |
| **`tank_h`** | `30.0` | `cm` | Jarak sensor ultrasonik ke dasar tandon. |
| **`tank_empty`** | `27.0` | `cm` | Jarak bacaan ultrasonik saat air di batas minimum aman pompa. |
| **`tank_area`** | `706.86` | `cm²` | Luas penampang alas tandon. |
| **`l_per_pct`** | `0.50` | `L/%` | Kebutuhan air (Liter) per $1\%$ defisit kelembapan tanah (diperbarui adaptif oleh EMA; isi `0` untuk memakai `vol_out` tetap). |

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

Ganti `<gh_id>` dengan ID Greenhouse (contoh: `GH-001`), `<node_id>` dengan ID node (contoh: `Soga_Tank_Node`, `Soga_VMC_1`, `Soga_VPD_1`), dan `<node_num>` dengan nomor urut node (`1`, `2`, `3`, dst.):

| Arah | Topik MQTT | Isi Pesan |
| :--- | :--- | :--- |
| **Perintah Irigasi & Tuning STM32 (Anda $\rightarrow$ Hub)** | `gh/<gh_id>/command/water/<node_num>` | Perintah JSON untuk STM32 (`siram`, `siram_nutrisi`, `set_param`, `get_params`, `cal_tank`, `cal_us`, dll.) |
| **Konfigurasi & Kalibrasi Node (Anda $\rightarrow$ Hub/Sensor)** | `gh/<gh_id>/config/<node_id>` | Perintah `set_config`, `cal_capture`, `set_cal`, `get_cal`, dll. (otomatis diteruskan via ESP-NOW jika ditujukan ke node sensor) |
| **Balasan Parameter STM32 (Hub $\rightarrow$ Anda)** | `gh/<gh_id>/params/<node_id>` | Balasan JSON dari `get_params`, `set_param`, `cal_tank`, `cal_us` |
| **ACK Eksekusi Irigasi (Hub $\rightarrow$ Server)** | `gh/<gh_id>/command/water/<node_num>/ack` | Konfirmasi mulai/selesai siram dari STM32 |
| **Telemetri Reguler (Sensor via Hub / Hub $\rightarrow$ Server)** | `gh/<gh_id>/node/<node_num>/telemetry` | Data telemetri VPD, VMC (di-relay Hub via ESP-NOW), dan status tandon/kontroler untuk Dashboard SOGA-Monitoring |

