# Checklist Pengujian Khusus Dokumen C501 — TOMI

## 1. Tujuan dan batasan

Dokumen ini mengatur pengumpulan bukti pengujian yang digunakan dalam C501 TOMI. Pengujian pengembangan tambahan yang tidak mendukung pembahasan C501 ditunda.

Kondisi aktual:s

- Instalasi berada di greenhouse.
- Terdapat sekitar 15 polybag kosong; jumlah tepat dicatat saat pengujian.
- Belum terdapat media tanam dan tanaman.
- Waktu pengujian lapangan tersedia dua hari.
- Pengujian website dan pengolahan data dilakukan dari rumah apabila memungkinkan.

Konsekuensi terhadap laporan:

- Pengujian membuktikan fungsi dan kinerja teknis yang benar-benar diukur.
- Pengujian tidak membuktikan keberhasilan budidaya, penghematan air/nutrisi, hasil panen, atau penurunan blossom-end rot.
- Akurasi kelembapan media/VWC dan kemampuan resapan belum dievaluasi.
- Pengujian input kelembapan melalui simulasi harus disebut sebagai simulasi.
- Dwell yang diuji merupakan waktu tunggu program, bukan waktu resapan media.
- Air yang digunakan pada jalur nutrisi hanya membuktikan kinerja jalur dengan air, bukan akurasi penakaran konsentrat nutrisi.

Daftar ini merupakan rencana pengumpulan bukti untuk dokumen, bukan ketentuan tambahan dari kampus.

## 2. Cara menggunakan checklist

Setiap paket pengujian dinyatakan selesai ketika:

- [ ] Skenario dan konfigurasi pengujian dicatat.
- [ ] Data mentah disimpan.
- [ ] Tabel hasil dibuat.
- [ ] Gambar atau grafik yang diperlukan tersedia.
- [ ] Hasil dibandingkan dengan spesifikasi yang sesuai.
- [ ] Pembahasan dan keterbatasan ditulis.
- [ ] Status pengujian diperbarui.

Gunakan status:

- Belum dilakukan.
- Sedang dilakukan.
- Selesai — memenuhi kriteria.
- Selesai — tidak memenuhi kriteria.
- Selesai — hasil terukur, kriteria penerimaan belum ditetapkan.
- Tidak dievaluasi — disertai alasan.

Jangan menyamakan “pengujian selesai” dengan “spesifikasi terpenuhi”.

Jumlah sampel dan pengulangan dalam checklist ini merupakan usulan praktis untuk waktu yang tersedia, bukan jaminan kecukupan statistik atau ketentuan template.

## 3. Ringkasan paket pengujian

| ID  | Paket                                | Lokasi                                                     | Penggunaan dalam C501                                |
| --- | ------------------------------------ | ---------------------------------------------------------- | ---------------------------------------------------- |
| C01 | Suhu, RH, dan perhitungan VPD        | Rumah untuk perhitungan; greenhouse untuk sensor terpasang | Bab 5: hasil sensor dan perhitungan                  |
| C02 | Logika otomatis, manual, dan dwell   | Rumah untuk simulasi; greenhouse untuk aktuasi nyata       | Bab 5: hasil pengendalian                            |
| C03 | Penakaran dan distribusi outlet      | Greenhouse                                                 | Bab 5: hasil dosis dan distribusi                    |
| C04 | Estimasi volume tangki               | Greenhouse                                                 | Bab 5: hasil estimasi tangki                         |
| C05 | Urutan proses, jadwal, dan integrasi | Greenhouse                                                 | Bab 5: hasil integrasi                               |
| C06 | Website, monitoring, dan perintah    | Rumah; hybrid untuk efek fisik                             | Bab 4: implementasi UI; Bab 5: hasil perangkat lunak |
| C07 | Komunikasi dan waktu respons         | Rumah jika log cukup; greenhouse untuk kejadian fisik      | Bab 5: hasil komunikasi                              |
| C08 | Gangguan yang relevan                | Rumah, greenhouse, atau hybrid sesuai skenario             | Bab 5: respons gangguan dan pemulihan                |

Hybrid berarti penguji mengakses sistem melalui internet sementara anggota tim di greenhouse mengamati perangkat.

Nomor subbab final mengikuti dokumen C501. Nama pembahasan di atas merupakan penempatan berdasarkan materi, bukan penomoran baru yang menggantikan template.

## 4. Informasi yang dicatat pada semua pengujian

| Informasi                       | Isian |
| ------------------------------- | ----- |
| Tanggal dan waktu               | [...] |
| Penguji                         | [...] |
| Lokasi                          | [...] |
| Versi firmware/commit           | [...] |
| Versi software/commit           | [...] |
| Identitas greenhouse dan node   | [...] |
| Konfigurasi aktif               | [...] |
| Jenis koneksi internet          | [...] |
| Alat pembanding dan resolusinya | [...] |
| Kondisi instalasi               | [...] |
| Folder bukti                    | [...] |

Simpan konfigurasi aktif sebelum pengujian. Jika konfigurasi berubah, catat waktu dan perubahan tersebut.

## 5. C01 — Suhu, RH, dan VPD

### Tujuan

Mengukur kesesuaian pembacaan suhu dan RH terhadap alat pembanding serta memeriksa perhitungan VPD.

Keterkaitan spesifikasi: S03 dan S04. Perhitungan VPD dilaporkan sebagai pemeriksaan perhitungan turunan.

### Lokasi

- Rumah: pemeriksaan formula menggunakan data yang sama dengan firmware.
- Greenhouse: perbandingan sensor terpasang dengan alat pembanding.
- Jika sensor dibawa ke rumah, hasilnya disebut pengujian meja, bukan kondisi greenhouse.

### Peralatan

- Sensor TOMI terpasang.
- Termometer/higrometer pembanding.
- Pencatat waktu dan log.
- Kamera untuk dokumentasi posisi alat.

### Langkah

1. Catat identitas dan resolusi alat pembanding.
2. Tempatkan sensor dan pembanding berdekatan pada kondisi paparan yang sebanding.
3. Tunggu pembacaan stabil.
4. Ambil sekitar 30 pasangan pembacaan sebagai pengambilan awal.
5. Catat waktu, suhu, dan RH dari kedua alat.
6. Jika memungkinkan, ulangi pada kondisi lingkungan berbeda.
7. Hitung ulang VPD memakai suhu dan RH yang sama dengan masukan firmware.
8. Bandingkan VPD hasil hitung dengan keluaran firmware.

### Data mentah

| No. | Waktu | T pembanding (°C) | T TOMI (°C) | RH pembanding (%) | RH TOMI (%) | VPD firmware (kPa) | VPD hitung (kPa) |
| --- | ----- | ----------------- | ----------- | ----------------- | ----------- | ------------------ | ---------------- |

MAE = jumlah nilai absolut selisih / jumlah pasangan pengukuran.

Untuk RH, selisih pembacaan dinyatakan dalam poin persentase RH. Jangan mencampurkannya dengan galat relatif dalam persen.

### Yang ditampilkan dalam C501

- [ ] Foto posisi sensor dan alat pembanding.
- [ ] Tabel ringkasan jumlah sampel, rentang kondisi, MAE, dan galat maksimum.
- [ ] Grafik waktu terhadap suhu TOMI dan pembanding.
- [ ] Grafik waktu terhadap RH TOMI dan pembanding.
- [ ] Tabel ringkas pemeriksaan VPD.
- [ ] Pembahasan kesesuaian, kemungkinan sumber selisih, dan keterbatasan pembanding.

Placeholder:

[GAMBAR C01-1: Foto posisi sensor TOMI dan alat pembanding. Beri label masing-masing perangkat serta jelaskan kondisi pemasangannya.]

[GAMBAR C01-2: Grafik dua panel. Panel pertama membandingkan suhu; panel kedua membandingkan RH. Sumbu horizontal adalah waktu.]

### Batas klaim

Jika alat pembanding tidak tersedia, laporkan keberhasilan pembacaan dan pemeriksaan formula saja. Akurasi sensor belum dievaluasi.

## 6. C02 — Logika otomatis, manual, dan dwell

### Tujuan

Memeriksa apakah keputusan pengendalian mengikuti konfigurasi dan logika implementasi.

Keterkaitan spesifikasi: S08.

### Lokasi

- Rumah: simulasi input dan pemeriksaan keputusan.
- Greenhouse: konfirmasi bahwa keputusan menghasilkan aksi fisik yang sesuai.

### Skenario minimum

| Skenario | Masukan/kondisi                             | Hasil harapan                                      |
| -------- | ------------------------------------------- | -------------------------------------------------- |
| C02-01   | PV di bawah ambang aktif                    | Sesuai aturan firmware                             |
| C02-02   | PV tepat pada ambang                        | Sesuai operator pembanding firmware                |
| C02-03   | PV di atas ambang                           | Sesuai aturan firmware                             |
| C02-04   | PV rendah, otomatis dinonaktifkan           | Tidak memulai proses otomatis                      |
| C02-05   | Dwell masih aktif                           | Sesuai aturan penahanan proses                     |
| C02-06   | Dwell berakhir                              | Evaluasi berikutnya sesuai implementasi            |
| C02-07   | Perintah manual pada mode yang diizinkan    | Aksi sesuai perintah dan interlock                 |
| C02-08   | Input kelembapan tidak valid/tidak tersedia | Sesuai mekanisme penanganan yang diimplementasikan |

Hasil harapan harus ditulis sebelum pengujian berdasarkan konfigurasi dan kode aktif.

### Langkah

1. Rekam setpoint, ambang, mode, dan durasi dwell.
2. Jalankan skenario dengan input terkontrol.
3. Catat asal input: sensor nyata atau injeksi/simulasi.
4. Catat keputusan, perubahan state, dan waktu kejadian.
5. Konfirmasi subset skenario pada perangkat terpasang.
6. Cocokkan keputusan program dengan keadaan pompa/katup yang diamati.

### Data mentah

| Skenario | Sumber input | PV  | Setpoint/ambang | Mode | Status dwell | Harapan | Hasil program | Aksi fisik | Status |
| -------- | ------------ | --- | --------------- | ---- | ------------ | ------- | ------------- | ---------- | ------ |

### Yang ditampilkan dalam C501

- [ ] Tabel hasil skenario.
- [ ] Grafik/timeline input, ambang, state, dan aktuasi.
- [ ] Cuplikan log pemicu dan penahanan proses.
- [ ] Penjelasan perbedaan simulasi dan pengujian fisik.
- [ ] Pembahasan kasus gagal jika ditemukan.

Placeholder:

[GAMBAR C02-1: Timeline bersama yang memperlihatkan PV, ambang, waktu dwell, dan status aktuator. Tandai input simulasi secara eksplisit.]

### Batas klaim

Hasil ini tidak membuktikan akurasi VWC, kecukupan air tanaman, atau keberhasilan resapan.

## 7. C03 — Penakaran dan distribusi outlet

### Tujuan

Mengukur volume keluaran terhadap target serta mencatat distribusi air pada outlet terpasang.

Keterkaitan spesifikasi: S06. Data outlet mendukung pembahasan realisasi distribusi.

### Lokasi

Greenhouse. Analisis dilakukan dari rumah.

### Peralatan

- Wadah ukur dengan resolusi diketahui.
- Wadah penampung untuk seluruh outlet yang diuji.
- Label outlet.
- Stopwatch atau log durasi.
- Kamera.

### Langkah penakaran

1. Catat jalur dan jenis cairan.
2. Catat konfigurasi kalibrasi aktif.
3. Pilih dua target volume yang mewakili penggunaan aktual.
4. Jalankan masing-masing target sekitar tiga kali per jalur utama.
5. Tampung keluaran dan tunggu aliran sisa berhenti dengan prosedur konsisten.
6. Ukur volume aktual menggunakan alat pembanding.
7. Simpan pulsa, target, volume aktual, dan durasi.
8. Pisahkan data untuk mengubah kalibrasi dari data validasi setelah kalibrasi.

### Data penakaran

| Jalur | Cairan | Target (mL) | Ulangan | Pulsa | Aktual (mL) | Selisih (mL) | Galat absolut (%) | Durasi (s) |
| ----- | ------ | ----------- | ------- | ----- | ----------- | ------------ | ----------------- | ---------- |

Selisih = volume aktual − volume target.

Galat absolut (%) = 100 × |volume aktual − volume target| / volume target.

Gunakan rumus persentase hanya untuk target lebih besar dari nol.

### Langkah distribusi

1. Hitung jumlah outlet yang benar-benar terpasang.
2. Beri label dan catat posisinya.
3. Tempatkan wadah pada setiap outlet.
4. Jalankan satu siklus distribusi pada kondisi yang sama.
5. Ukur volume masing-masing outlet.
6. Ulangi sampai tiga siklus jika waktu memungkinkan.
7. Catat kebocoran, outlet tersumbat, dan kondisi lain.

### Data distribusi

| Outlet | Posisi | Volume siklus 1 (mL) | Siklus 2 (mL) | Siklus 3 (mL) | Rata-rata (mL) | Catatan |
| ------ | ------ | -------------------- | ------------- | ------------- | -------------- | ------- |

### Yang ditampilkan dalam C501

- [ ] Foto penampungan volume dan label outlet.
- [ ] Tabel hasil dosis dan ringkasan galat.
- [ ] Grafik target versus volume aktual.
- [ ] Tabel atau grafik volume setiap outlet.
- [ ] Pembahasan pengulangan, kelebihan/kekurangan dosis, dan variasi outlet.

Placeholder:

[GAMBAR C03-1: Foto wadah ukur dan konfigurasi penampungan.]

[GAMBAR C03-2: Grafik target versus aktual, dengan identitas jalur dan ulangan.]

[GAMBAR C03-3: Diagram posisi outlet dan grafik volume setiap outlet pada siklus yang sama.]

### Batas klaim

- Angka dosis pada antarmuka tidak menggantikan pengukuran volume aktual.
- Air pada jalur A/B harus dilaporkan sebagai air.
- Distribusi pada polybag kosong tidak membuktikan distribusi kelembapan media.
- Jika toleransi dosis belum ditetapkan dalam spesifikasi, laporkan galat terukur tanpa membuat batas kelulusan setelah melihat hasil.

## 8. C04 — Estimasi volume tangki

### Tujuan

Membandingkan estimasi volume tangki dengan volume referensi.

Keterkaitan spesifikasi: S07.

### Lokasi

Greenhouse.

### Langkah

1. Catat bentuk, dimensi tangki, dan posisi sensor.
2. Tentukan volume referensi menggunakan penambahan air terukur.
3. Ambil sekitar lima tingkat volume dalam rentang operasi yang aman.
4. Tunggu permukaan cukup stabil sebelum mencatat.
5. Simpan jarak sensor dan estimasi volume.
6. Jika waktu tersedia, ulangi pada proses pengurangan volume.
7. Catat kondisi permukaan dan aliran saat pembacaan.

### Data mentah

| Kondisi | Volume referensi (L) | Jarak sensor | Estimasi volume (L) | Selisih (L) | Catatan permukaan |
| ------- | -------------------- | ------------ | ------------------- | ----------- | ----------------- |

Tambahkan prediksi berbasis aliran atau keluaran filter hanya jika benar-benar tersedia pada implementasi dan log.

### Yang ditampilkan dalam C501

- [ ] Gambar penampang tangki beserta dimensi dan posisi sensor.
- [ ] Tabel volume referensi dan estimasi.
- [ ] Grafik referensi versus estimasi.
- [ ] Ringkasan galat.
- [ ] Pembahasan pengaruh geometri, posisi sensor, dan permukaan air.

Placeholder:

[GAMBAR C04-1: Penampang tangki aktual dengan dimensi, titik sensor, acuan jarak, dan rentang pengukuran.]

[GAMBAR C04-2: Grafik volume referensi versus estimasi, dilengkapi garis kesesuaian ideal.]

## 9. C05 — Urutan proses, jadwal, dan integrasi

### Tujuan

Membuktikan urutan kerja sistem dan penyelesaian siklus pada instalasi aktual.

Keterkaitan spesifikasi: S08 dan S12 sesuai cakupan implementasi.

### Lokasi

Greenhouse.

### Skenario

- Awal proses dengan tangki kosong pada kondisi operasi yang diizinkan.
- Awal proses dengan sisa cairan.
- Pemicu jadwal.
- Satu siklus lengkap dari pemicu sampai selesai.

Gunakan skenario yang memang diterapkan dalam firmware. Gabungkan pengambilan data dengan C03 agar tidak mengulang kegiatan tanpa kebutuhan.

### Langkah

1. Catat kondisi awal dan parameter aktif.
2. Mulai pencatatan log sebelum pemicu.
3. Rekam perpindahan state.
4. Catat pompa, katup, pengaduk, dan volume yang relevan.
5. Cocokkan log dengan pengamatan fisik.
6. Catat penyelesaian atau kegagalan siklus.
7. Jalankan sesi terintegrasi sesuai waktu tersedia, misalnya sekitar dua jam.
8. Laporkan durasi aktual, jumlah siklus, dan seluruh intervensi.

### Data mentah

| Waktu | State | Pompa | Katup aktif | Pengaduk | Pulsa/volume | Kejadian/intervensi |
| ----- | ----- | ----- | ----------- | -------- | ------------ | ------------------- |

### Yang ditampilkan dalam C501

- [ ] Foto instalasi aktual termasuk kondisi polybag kosong.
- [ ] Tabel urutan harapan versus urutan aktual.
- [ ] Timeline aktuator.
- [ ] Ringkasan durasi pengamatan dan jumlah siklus selesai/gagal.
- [ ] Pembahasan integrasi dan intervensi yang diperlukan.

Placeholder:

[GAMBAR C05-1: Foto keseluruhan instalasi dengan label komponen utama.]

[GAMBAR C05-2: Timeline state, pompa, katup, dan pengaduk selama satu siklus.]

### Batas klaim

Keberhasilan sesi dua jam tidak membuktikan keandalan berhari-hari. Jumlah node dan durasi yang dilaporkan harus sesuai pengujian aktual.

## 10. C06 — Website, monitoring, dan perintah

### Tujuan

Menguji fungsi website yang dibahas dalam C501 dan keterhubungannya dengan sistem.

Keterkaitan spesifikasi: S10 dan S13 sesuai fitur yang dipertahankan dalam dokumen.

### Lokasi

Rumah:

- Login valid dan tidak valid.
- Pemilihan greenhouse/node.
- Pembacaan monitoring.
- Riwayat dan rentang waktu.
- Pengujian pembatasan akses menggunakan akun uji milik tim.
- Tampilan konfigurasi dan audit jika termasuk cakupan.

Hybrid/greenhouse:

- Perintah yang memengaruhi pompa/katup.
- Konfirmasi perubahan mode fisik.
- Konfirmasi penyelesaian perintah.

### Langkah

1. Tentukan daftar fitur yang benar-benar dijelaskan dalam C501.
2. Tulis masukan dan hasil harapan.
3. Jalankan fitur melalui akun uji yang sesuai.
4. Bandingkan satu set data sumber dengan nilai di website.
5. Uji pembatasan akses pada antarmuka dan API yang relevan.
6. Untuk perintah fisik, koordinasikan dengan pengamat di greenhouse.
7. Rekam pengiriman, penerimaan, aksi, dan status selesai.

### Data mentah

| Fitur | Akun/peran | Masukan | Harapan | Hasil aktual | ID bukti | Status |
| ----- | ---------- | ------- | ------- | ------------ | -------- | ------ |

### Yang ditampilkan dalam C501

- [ ] Tabel pengujian fungsi.
- [ ] Sekitar 3–4 tangkapan layar yang mewakili monitoring, riwayat, kontrol, dan fitur lain yang dibahas.
- [ ] Contoh kesesuaian nilai sumber dengan website.
- [ ] Jejak satu perintah lengkap sampai hasil akhirnya.
- [ ] Pembahasan fitur yang berhasil, gagal, dan tidak diuji.

Placeholder:

[GAMBAR C06-1: Monitoring greenhouse/node yang diuji; tampilkan waktu data.]

[GAMBAR C06-2: Riwayat pada rentang waktu pengujian.]

[GAMBAR C06-3: Perintah dan status hasilnya. Hubungkan dengan ID log serta bukti pengamatan fisik.]

### Batas klaim

Respons API berhasil atau indikator “terkirim” tidak otomatis membuktikan aktuator sudah bekerja. Bedakan diterima, dijalankan, dan selesai.

## 11. C07 — Komunikasi dan waktu respons

### Tujuan

Mengukur penerimaan pesan dan waktu respons yang relevan terhadap spesifikasi komunikasi.

Keterkaitan spesifikasi: S01, S05, dan S09.

### Lokasi

- Rumah: pengolahan dan analisis log.
- Greenhouse: pencatatan kejadian perangkat.
- Pengambilan data dapat berjalan bersamaan dengan C01 atau C05.

### Langkah

1. Tetapkan awal dan akhir periode pengamatan.
2. Gunakan identitas pesan yang dapat membedakan pesan unik dan duplikat.
3. Jika nomor urut berulang setelah restart, sertakan identitas sesi/boot.
4. Rekam jumlah pesan unik yang dikirim dan diterima.
5. Definisikan titik awal dan akhir pengukuran waktu.
6. Periksa kesesuaian jam sebelum menghitung selisih antarperangkat.
7. Catat jaringan dan gangguan selama pengamatan.

### Data mentah penerimaan

| Sesi | Awal | Akhir | Pesan unik dikirim | Pesan unik diterima | Duplikat | Tidak diterima |
| ---- | ---- | ----- | ------------------ | ------------------- | -------- | -------------- |

Rasio penerimaan (%) = 100 × pesan unik diterima yang cocok dengan pengiriman / pesan unik dikirim.

Gunakan pasangan pesan dan periode yang sama. Tentukan perlakuan pesan terlambat sebelum menghitung hasil.

### Data waktu respons

| ID kejadian | Jenis metrik | Titik awal | Titik akhir | Durasi | Sumber waktu | Valid untuk dihitung? |
| ----------- | ------------ | ---------- | ----------- | ------ | ------------ | --------------------- |

### Yang ditampilkan dalam C501

- [ ] Tabel penerimaan pesan.
- [ ] Definisi setiap metrik waktu.
- [ ] Jumlah sampel, median/rata-rata yang dipilih, dan maksimum.
- [ ] Grafik waktu respons jika sampel memadai.
- [ ] Pembahasan kondisi jaringan dan keterbatasan pencatatan.

### Batas klaim

- S01 untuk proses lokal tidak disamakan dengan S09 sensor-ke-browser.
- Jam yang tidak selaras tidak boleh langsung dikurangkan untuk menghitung latensi lintas perangkat.
- Jika waktu lintas perangkat tidak valid, laporkan durasi tahap yang dapat diukur secara sah.
- Tidak perlu melakukan uji beban banyak greenhouse jika tidak digunakan dalam klaim C501.

## 12. C08 — Gangguan dan pemulihan yang relevan

### Tujuan

Menguji penanganan gangguan yang benar-benar dibahas dalam C501.

Keterkaitan spesifikasi: S11.

### Pilihan skenario

| Gangguan                             | Lokasi/metode                               | Bukti                                          |
| ------------------------------------ | ------------------------------------------- | ---------------------------------------------- |
| Browser kehilangan koneksi           | Rumah                                       | Tampilan status dan pemulihan                  |
| Node/broker terputus lalu tersambung | Greenhouse/hybrid                           | Log putus, kondisi sistem, dan sambung kembali |
| Input kelembapan tidak tersedia      | Simulasi yang diberi label                  | Keputusan dan status sistem                    |
| Pulsa aliran tidak muncul            | Simulasi aman jika mekanisme ini diterapkan | Respons timeout/interlock                      |

Tidak perlu menjalankan semua skenario bila fiturnya tidak ada atau tidak dibahas dalam dokumen.

### Langkah

1. Catat kondisi awal dan respons harapan.
2. Terapkan gangguan dengan metode yang terkontrol.
3. Rekam respons program dan keadaan aktuator yang relevan.
4. Pulihkan kondisi.
5. Catat waktu dan tindakan yang diperlukan untuk pulih.
6. Simpan log sebelum, selama, dan sesudah gangguan.

Jangan membuat kondisi pompa berjalan kering untuk memancing gangguan.

### Data mentah

| Skenario | Kondisi awal | Metode gangguan | Harapan | Respons aktual | Cara pemulihan | Waktu pulih | Status |
| -------- | ------------ | --------------- | ------- | -------------- | -------------- | ----------- | ------ |

### Yang ditampilkan dalam C501

- [ ] Tabel skenario dan respons.
- [ ] Cuplikan log sebelum–selama–sesudah gangguan.
- [ ] Pembahasan keberhasilan pemulihan dan keterbatasannya.

## 13. Rencana dua hari

### Sebelum berangkat — rumah

- [ ] Siapkan tabel data untuk C01–C08.
- [ ] Siapkan alat pembanding dan wadah ukur.
- [ ] Siapkan label outlet.
- [ ] Pastikan log menyimpan waktu, ID perangkat, state, dan identitas pesan.
- [ ] Rekam versi firmware/software dan konfigurasi.
- [ ] Kerjakan simulasi C02.
- [ ] Kerjakan bagian website C06 yang tidak memerlukan aksi fisik.
- [ ] Periksa kapasitas penyimpanan dan baterai kamera.
- [ ] Tentukan kriteria penerimaan dari spesifikasi sebelum mengambil hasil.

### Hari pertama — greenhouse

Pagi:

- [ ] Foto instalasi dan kondisi polybag.
- [ ] Catat jumlah node dan outlet aktual.
- [ ] Mulai C01 dan pencatatan komunikasi C07.
- [ ] Kerjakan penakaran C03.

Siang/sore:

- [ ] Kerjakan distribusi outlet C03.
- [ ] Kerjakan estimasi tangki C04.
- [ ] Rekam urutan proses C05.
- [ ] Periksa kualitas data sebelum selesai.
- [ ] Salin cadangan data hari pertama.

### Hari kedua — greenhouse

Pagi:

- [ ] Konfirmasi aktuasi nyata C02.
- [ ] Uji perintah website C06 dengan pengamat lokal.
- [ ] Jalankan gangguan relevan C08.

Siang/sore:

- [ ] Jalankan sesi integrasi C05 sambil merekam C07.
- [ ] Ulangi data yang belum lengkap atau tidak dapat digunakan.
- [ ] Simpan hasil gagal beserta konteksnya.
- [ ] Periksa foto, log, dan satuan data.
- [ ] Buat cadangan sebelum meninggalkan greenhouse.

### Setelah pengujian — rumah

- [ ] Rapikan data tanpa menghapus hasil gagal.
- [ ] Hitung metrik.
- [ ] Buat tabel dan grafik.
- [ ] Tambahkan caption dan ID bukti.
- [ ] Tulis pembahasan serta keterbatasan.
- [ ] Perbarui status setiap spesifikasi.
- [ ] Selaraskan Bab 4–6 dengan hasil aktual.

## 14. Pemetaan spesifikasi dan status akhir

| Spesifikasi | Paket bukti               | Catatan                                                       |
| ----------- | ------------------------- | ------------------------------------------------------------- |
| S01         | C07                       | Pisahkan waktu proses lokal dari latensi menyeluruh           |
| S02         | Tidak dievaluasi sekarang | Tidak ada media; akurasi VWC tidak dibuktikan                 |
| S03         | C01                       | Akurasi suhu membutuhkan pembanding                           |
| S04         | C01                       | Tetapkan kriteria RH yang konsisten sebelum penilaian         |
| S05         | C07                       | Tetapkan target penerimaan pesan yang konsisten               |
| S06         | C03                       | Toleransi dosis harus memiliki dasar sebelum menyatakan lulus |
| S07         | C04                       | Laporkan galat tangki dan kriteria jika tersedia              |
| S08         | C02, C05                  | Keputusan dan urutan proses sesuai implementasi               |
| S09         | C07                       | Definisi latensi dan validitas jam wajib dijelaskan           |
| S10         | C06                       | Bedakan perintah diterima, dieksekusi, dan selesai            |
| S11         | C08                       | Hanya skenario gangguan yang benar-benar diuji                |
| S12         | C05                       | Cantumkan jumlah node dan lama pengamatan aktual              |
| S13         | C06                       | Batasi kesimpulan pada akses/fitur yang diuji                 |

Jika terdapat perbedaan target antara C251 dan draft C501, selaraskan dengan sumber spesifikasi yang dipakai sebelum pengujian. Jangan memilih batas hanya agar hasil terlihat memenuhi.

## 15. Bukti lain untuk C501 tanpa pengujian tambahan

### Bab 4 — implementasi

- [ ] Foto perangkat dan instalasi aktual.
- [ ] Skematik dan PCB jika tersedia.
- [ ] Daftar komponen/BOM.
- [ ] Pemetaan pin dan konfigurasi aktif.
- [ ] Diagram arsitektur perangkat dan komunikasi.
- [ ] Diagram alur berdasarkan implementasi.
- [ ] ERD jika relevan dengan perangkat lunak.
- [ ] Tangkapan layar fitur yang benar-benar tersedia.

Jika aset belum tersedia, gunakan placeholder yang menjelaskan isi gambar yang perlu dibuat. Gambar desain harus dibedakan dari foto realisasi.

### Bab 5 — hasil dan perbaikan

- [ ] Hasil C01–C08 yang dilakukan.
- [ ] Tabel keterlacakan spesifikasi terhadap hasil.
- [ ] Masalah yang benar-benar ditemukan.
- [ ] Perubahan yang benar-benar dilakukan.
- [ ] Bukti pengujian ulang setelah perubahan.
- [ ] Daftar pengujian yang tidak dilakukan beserta alasannya.

### Bab 6 — pembahasan sesuai cakupan draft

- [ ] Biaya aktual berdasarkan catatan pembelian.
- [ ] Pisahkan biaya aktual dan estimasi.
- [ ] Dampak lingkungan/sosial ditulis sesuai bukti.
- [ ] Potensi manfaat yang belum diukur disebut sebagai potensi.
- [ ] Kesimpulan tidak melampaui hasil pengujian.

## 16. Pengujian yang ditunda

| Pengujian                               | Alasan                                    | Perlakuan dalam C501           |
| --------------------------------------- | ----------------------------------------- | ------------------------------ |
| Akurasi VWC pada media                  | Tidak ada media tanam                     | S02 tidak dievaluasi           |
| Resapan dan distribusi kelembapan media | Polybag kosong                            | Tidak diklaim                  |
| Penentuan dwell agronomis               | Tidak ada pengukuran resapan              | Hanya timer program yang diuji |
| Penghematan air budidaya                | Tidak ada tanaman dan pembanding budidaya | Tidak diklaim sebagai hasil    |
| Penghematan nutrisi                     | Belum ada pembandingan yang sesuai        | Tidak diklaim sebagai hasil    |
| Pertumbuhan/hasil panen                 | Tidak ada tanaman                         | Pengembangan berikutnya        |
| Penurunan blossom-end rot               | Tidak ada data tanaman                    | Pengembangan berikutnya        |
| Keandalan jangka panjang                | Waktu pengamatan terbatas                 | Laporkan durasi aktual         |
| Uji skala banyak greenhouse             | Di luar bukti instalasi saat ini          | Tidak digunakan sebagai klaim  |

Jika pengujian yang ditunda merupakan target awal, pertahankan jejak target tersebut dan jelaskan keterbatasannya. Jangan menghapusnya seolah target sudah terpenuhi.

## 17. Register progres

| ID  | Belum | Dilakukan | Data siap | Tabel siap | Gambar siap | Pembahasan siap | Status spesifikasi |
| --- | ----- | --------- | --------- | ---------- | ----------- | --------------- | ------------------ |
| C01 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C02 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C03 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C04 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C05 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C06 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C07 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |
| C08 | [ ]   | [ ]       | [ ]       | [ ]        | [ ]         | [ ]             | [...]              |

## 18. Penamaan dan penyimpanan bukti

Gunakan nama yang dapat ditelusuri, misalnya:

C03_2026-XX-XX_jalur-air_target-500mL_ulangan-01.csv
C03_2026-XX-XX_distribusi-outlet_siklus-01.jpg
C06_2026-XX-XX_perintah-ID123_status-selesai.png

Setiap bukti sebaiknya mencantumkan:

- ID paket pengujian.
- Tanggal.
- Identitas perangkat atau jalur.
- Nomor skenario/ulangan.
- Satuan.
- Versi atau konfigurasi yang relevan.

Simpan data mentah terpisah dari hasil olahan. Jangan menimpa log asli setelah koreksi.

## 19. Format pembahasan hasil

Gunakan urutan berikut pada setiap subbab pengujian:

1. Tujuan dan spesifikasi yang diperiksa.
2. Peralatan, konfigurasi, dan kondisi pengujian.
3. Prosedur serta jumlah sampel/pengulangan.
4. Tabel dan gambar hasil.
5. Perbandingan terhadap kriteria.
6. Penjelasan keberhasilan atau kegagalan.
7. Keterbatasan dan cakupan kesimpulan.

Contoh kerangka:

“Pengujian [...] dilakukan untuk mengevaluasi [...]. Pengujian menggunakan [...] pada kondisi [...], dengan [...] pengulangan. Hasil pada Tabel [...] menunjukkan [...]. Dibandingkan dengan kriteria [...], hasil tersebut [...]. Selisih/kegagalan yang ditemukan [...]. Hasil ini terbatas pada [...] dan belum digunakan untuk menyimpulkan [...].”

Isi seluruh bagian kurung berdasarkan hasil aktual. Dokumen checklist ini tidak memuat hasil pengujian yang sudah terjadi.
