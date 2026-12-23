<p align="center"><img src="assets/banner.png" alt="Kuro Dock: dock Kuro Scenes, tombol Kuro Bar dan layar darurat" width="100%"></p>

<h1 align="center">Kuro Dock</h1>

<p align="center"><b>Plugin OBS: Scene Organizer · Search · Notes · Toolbar · Emergency Button</b></p>

<p align="center">
  <a href="https://kurohiko.id">kurohiko.id</a> ·
  <a href="https://ko-fi.com/kurohikoid">Dukung via Ko-fi</a> ·
  <a href="https://saweria.co/Kurohiko">Donasi via Saweria</a> ·
  <a href="https://kurohikotopup.com">Top up game di KurohikoTopUp</a>
</p>

<p align="center"><a href="README.md">English</a> · <b>Bahasa Indonesia</b></p>

---

**Seluruh stream kamu dalam satu dock.**

Aku Kurohiko. Scene collection-ku makin lama makin banyak, dan daftar scene OBS jadi panjang banget buat di-scroll pas lagi live. Kuro Dock solusinya: tab dan favorit untuk scene yang sering dipakai, pencarian yang bisa nemuin source apa pun, tombol yang langsung nampilin layar "be right back" yang tenang kalau ada masalah, dan tombol kembali ke scene sebelumnya.

*Kuro* artinya hitam dalam bahasa Jepang.

## Fitur

**Kuro Scenes**
- Cari scene dan source. Ketik jenis source (misalnya `browser`) untuk menemukan semua source jenis itu.
- Klik kanan source di hasil pencarian untuk pindah ke scene yang memakainya, atau tampilkan/sembunyikan per scene.
- ★ Favorit, dan tab buatan sendiri dengan grup. Tab bisa dilepas jadi dock sendiri lalu digabung lagi.
- Warna scene berupa garis di kiri, drag and drop, hapus scene dari tab Semua (dengan konfirmasi).
- Klik kanan untuk menambah, mengganti nama atau menduplikat scene, atau membuka filternya. Scene yang ditambah dari ★ atau tab buatan sendiri langsung masuk ke sana.

**Kuro Bar**
- **Emergency**: mengganti Program ke layar "be right back" yang berulang dengan musik, dan bisa membisukan semua audio lain. Pindah scene atau tekan lagi untuk mengembalikan semuanya.
- **Refresh**: memuat ulang semua browser source.
- **Kembali**: balik ke scene sebelumnya (bolak-balik antara dua scene terakhir, atau mundur terus lewat riwayat).
- **1–4**: simpan dan pulihkan layout jendela.

**Kuro Notes**: catatan dalam tab, tersimpan otomatis.

Dua tampilan: tema Kuro, atau mengikuti tema OBS kamu. Tersedia dalam bahasa Inggris dan Bahasa Indonesia.

## Instalasi (Windows)

Butuh OBS Studio 31 atau lebih baru, 64-bit.

1. Unduh `KuroDock-Setup-<versi>.exe` dari [Releases](https://github.com/Kurohiko-id/Kurodock/releases/latest) lalu jalankan. Installer otomatis menemukan folder OBS; untuk OBS portable, pilih foldernya lewat **Browse**.
2. Buka OBS, lalu tampilkan Kuro Scenes, Kuro Bar dan Kuro Notes dari menu **Docks**.

Windows mungkin menampilkan "Windows protected your PC" karena installer belum ditandatangani (code signing). Klik **More info**, lalu **Run anyway**.

Tidak mau pakai installer? Unduh `kurodock-<versi>-windows-x64.zip`, tutup OBS, lalu ekstrak ke folder OBS (yang berisi `bin`, `data` dan `obs-plugins`). Versi installer bisa dihapus lewat Windows Settings > Apps.

Pengaturan: klik kanan dock Kuro mana saja lalu pilih **Pengaturan Kuro…**. Di pengaturan juga ada cek update.

## Build

Butuh CMake 3.28+ dan Visual Studio 2026 (untuk Visual Studio 2022, ganti generator di `CMakePresets.json` jadi `Visual Studio 17 2022`).

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

Hasil plugin ada di `build_x64/rundir/RelWithDebInfo/`.

## Lisensi

GPL-2.0. Lihat [LICENSE](LICENSE). Layar darurat dan musik di `data/emergency` adalah karya orisinal dengan lisensi yang sama. Font Inter di `data/fonts` berlisensi SIL Open Font License ([OFL.txt](data/fonts/OFL.txt)).
