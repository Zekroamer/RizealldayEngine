# Changelog — Rizeallday Engine v2

## [Unreleased]

### Grafis & Shader
- Setiap mesh kini membawa **vertex tangent** (`VertexData::tangent`, dihitung saat impor Assimp via `aiProcess_CalcTangentSpace` dan untuk primitif bawaan): normal map dan Mesh Material graph memakai TBN per-vertex (ikut skinning tulang) dan jatuh kembali ke turunan layar bila mesh tidak punya UV/tangent.
- Pass opaque 3D kini mendukung **scene normal + ambient MRT** (`R8G8B8A8_UNORM` octahedral view-space normal/roughness/flag material + `R11G11B10_FLOAT` ambient/IBL) dan **tabel View Textures** (8 SRV berurutan per view untuk `Object3d` dan `PostProcess`); di build Release, target MRT hanya dibuat saat benar-benar dibaca sehingga tanpa biaya saat tidak dipakai.
- Toolbar Scene view (mode Edit, tidak disimpan) mendapat dropdown **View Mode** untuk debug: `Lit`, `Albedo`, `Normals`, `Roughness`, `Depth`, `Ambient`, dan `Unlit`.
- Mesh Material graph transparan (`Alpha Blend` / `Additive`) kini bisa membaca warna dan kedalaman scene solid di belakangnya lewat node baru **Scene Color**, **Scene Depth**, **Linear Scene Depth**, **Pixel Depth**, **Depth Fade**, dan **Screen UV** (salinan warna & kedalaman hanya dibuat bila ada objek transparan terlihat yang memakainya; graph opaque mendapat petunjuk di panel Detail).
- Screen graph (`.vfxscreen.json`) mendapat input dan node baru untuk efek pasca-proses bergaya kartun/manga/sketsa/lukisan/grading/transisi: **Scene Normal**, **Material Flags**, **Linear Depth**, **World Position**, **Camera Position**, **Camera Forward**, **Sun Direction**, **Sun Screen Position**, **Sun Visible**, **Previous Frame**, **Sobel Edge** (Depth/Normal/Color), **Kuwahara**, **Halftone**, **Hatching**, **LUT Sample** (strip 2D 16/32/64), **Hash / Dither** (Bayer 4x4 / Hash), **Luminance**, **Saturation**, dan **Posterize**. Salinan **Previous Frame** diambil sebelum UI agar teks/HUD tidak ikut buram, dan dapat ditahan untuk transisi lewat `CaptureScreen()` / `ReleaseCapturedScreen()` / `IsScreenCaptured()` di script (API v20) maupun event Timeline `"CaptureScreen"` / `"ReleaseCapturedScreen"`. Di build Release, G-buffer normal otomatis aktif bila ada screen graph yang membaca **Scene Normal** atau **Material Flags**.
- Mesh Material graph (`.vfxmesh.json`) mendapat node baru: **Vertex Color** (putih `1,1,1,1`), **Tangent** & **Bitangent** (ruang dunia dengan fallback turunan layar), **Camera Distance**, **Object Random** (0..1 deterministik per ID objek tanpa mengganggu instancing saat tidak dipakai), **Camera Occlusion Fade** (untuk tembok tembus pandang kamera top-down bersama **Dither Fade**), **Triplanar Sample**, **Foliage Wind** (ayunan 3 lapis batang/cabang/daun di vertex stage, bayangan & garis tepi ikut bergoyang sinkron di frame yang sama), dan **Gerstner Waves** (hingga 4 gelombang air lengkap dengan normal analitik).
- Komponen baru **Stylized Material** (kategori *Rendering*, `lightingType 7`) untuk shading cel anime bagian **Body**: pilihan key light **Scene Sun** / **Follow Camera** (`keyYaw`/`keyPitch`), ramp 3 tingkat analitik atau **Ramp Texture** opsional, bayangan jatuh yang mendorong `N·L` ke sisi bayangan tanpa menghitamkan warna, pita terminator hangat, rim siluet dengan alignment cahaya, ambien datar ringan, serta perataan kilau terlukis (**Flatten Highlights**). Menyimpan/memuat lengkap dengan GUID, undo, dan prefab override (tanpa perubahan versi Script API).
- **Stylized Material (Part = Face)** kini mendukung **Face SDF shadow**: proyeksi key light pada bidang horizontal basis kepala per draw (`faceRight`, `faceForward`, `flipForward`, serta dukungan `headBone` untuk mesh skinned), pencerminan UV sisi kiri/kanan + `SV_IsFrontFace`, `sdfBias` & `sdfSoftness`, dan otomatis jatuh kembali ke shading Body bila `sdfTexture` kosong atau basis degenerasi.
- **Stylized Material (Part = Hair)** kini mendukung pita kilau rambut **Kajiya-Kay** ("angel ring") dua lapis (utama + sekunder yang digeser sepanjang normal), pemilihan sumbu helai `Tangent` / `Bitangent`, peta geser opsional (`shiftTexture` di `t10`), `highlightMaskByLight`, dan aman dari NaN saat mesh tidak punya tangent/UV.
- **Stylized Material (Part = Eye)** kini mendukung refleksi **MatCap** berbasis normal ruang kamera (`Add` / `Multiply` via `matcapTexture` di `t10`), **parallax iris** di dalam lingkaran iris (`irisCenter`, `irisRadius`, `irisDepth`; dilewati aman bila mesh tanpa tangent), serta selalu memakai `litTint` yang hanya diredupkan lembut oleh `eyeShadowDim` saat terkena bayangan.
- Mesh Material graph mendapat 5 node baru kategori **Stylized** (**Key Light**, **Ramp**, **Face SDF**, **Kajiya-Kay**, **MatCap UV**) yang berbagi rumus HLSL tunggal (`Stylized.hlsli`) dengan komponen Stylized Material, plus template baru **Anime Skin** di menu *New Mesh Material*.
- **Stylized Material** kini mendukung **Contact Shadow** (`contactShadow`, `contactShadowCaster`, `contactLength`, `contactThickness`): prepass kedalaman khusus karakter per view (`R32_TYPELESS`, dilewati penuh bila tidak dipakai) plus raymarch 8 langkah ber-jitter (pixel + frame) di pixel shader menuju key light untuk bayangan jarak dekat yang terlalu halus bagi shadow map (poni di dahi, dagu di leher, kaki di lantai).
- Paket template siap pakai berbasis node graph (tanpa shader khusus tambahan): 5 template Mesh baru (**Water** dengan Gerstner Waves + Depth Fade dangkal/dalam + busa pantai + refraksi aman + Fresnel, **Foliage** dengan Foliage Wind *Masked* satu sisi, **Dither Wall** dengan Camera Occlusion Fade → Dither Fade, **Hologram / Force Field** aditif dengan Fresnel + garis potong + scanline, **Triplanar Terrain** dengan campuran tebing/rumput berdasarkan normal Y) dan 13 template Screen baru (**Ink Outline**, **Manga**, **Sketch**, **Painterly**, **Pixel Art**, **CRT**, **Cyber**, **Lens**, **Sun Glare**, **LUT Grade** dilengkapi tekstur LUT identitas bawaan `Resources/Texture/identity_lut_16.png`, **Burn Transition**, **Wipe Transition**, **Hit Invert**). Sampel **Effects** diperbarui dengan Water, Foliage, Ink Outline, dan Lens.
- **Hot reload shader kini mencakup setiap PSO di engine** (Object3d + MRT + Outline + Mesh Graph, ShadowMap + Character Depth Prepass, Skybox, PostProcess + Screen Effects/Graph, GpuParticles fixed & graph, TrailRenderer, DecalRenderer, UIRenderer, PrimitiveDrawer/Line, CircleShadow, dan EnvironmentProbe) lengkap dengan pelacakan `#include "..."` rekursif per file: mengubah `.hlsli` seperti `Stylized.hlsli`, `SceneGbuffer.hlsli`, `Post.hlsli`, atau `GraphCommon.hlsli` otomatis memuat ulang hanya pipeline dan cache graph yang memakainya, menjaga pipeline lama bila gagal dengan error `file:line` yang bisa diklik di Console, dan melepas PSO lama lewat `DeferRelease`.
- **Auto Exposure (Eye Adaptation)** di Post Processing (`autoExposure`, `exposureCompensation`, `minEV`, `maxEV`, `adaptSpeedUp`, `adaptSpeedDown`, `lowPercent`, `highPercent`, `centerWeight`): pass compute histogram log2 luminans 64 bin (berbobot pusat + jitter) dan pass adaptasi persentil per view (Scene view & Game view terpisah, berjalan pada waktu nyata sehingga tidak terhenti saat Hitstop, tanpa stall CPU). Tersedia tombol **Reset Exposure** di tab *Environment*, event Timeline `"ResetExposure"`, serta Script API v21 (`ScriptPostProcess` + `ResetExposure()` + `GetCurrentExposure()`).
- **Diffusion (Soft Anime Glow)** di Post Processing (`diffusion`, `diffusionThreshold`, `diffusionRadius`, `diffusionIntensity`) dan preset tampilan baru **Anime** di *Look Preset*: piramida blur lebar berambang rendah yang memakai ulang mip bloom `1..radius-1` plus 1 target setengah resolusi, lalu digabungkan di ruang *display-referred* dengan rumus `c + d / (1 + c)` sehingga cahaya meluber lembut ke area gelap tanpa membuat dinding putih silau berlebih (tanpa biaya/identik bit saat mati). Tersedia juga di Script API v22 (`ScriptPostProcess`).
- **SSAO khusus bagian ambien** (`aoOnlyAmbient`, aktif otomatis pada scene baru, mati pada scene lama agar tampilan lama/baseline tetap sama): `Post.Ssao.PS.hlsl` kini membaca normal ruang kamera dari G-buffer (`gViewNormals`) dengan fallback turunan kedalaman, dan `Post.Composite.PS.hlsl` mengurangi hanya komponen ambien/IBL (`color - ambient * (1 - ao)`) sehingga cahaya matahari langsung maupun objek bercahaya (emissive) di sudut tidak lagi menghitam. Komponen **Stylized Material** juga mendapat bidang `aoStrength` (default `0`, sehingga karakter anime tidak kotor oleh SSAO kecuali dinaikkan). Di build Release, G-buffer scene otomatis aktif bila SSAO khusus ambien dinyalakan.
- **Depth of Field (Kedalaman Bidang)** di Post Processing (`dof`, `focusDistance`, `focusRange`, `nearBlur`, `farBlur`, `focusObject` untuk fokus otomatis ke objek, `autoFocusSpeed`): pass setengah resolusi terpisah untuk bidang dekat dan jauh dengan kernel bokeh cakram 20 tap terputar per piksel (termasuk alpha *premultiplied* agar tepi objek tajam di rentang fokus bebas halo, sedangkan objek dekat meluber alami menutupi tepi latar belakang). Tampil di Scene view hanya saat *Post FX* aktif, ikut hot reload shader, dan dapat dikendalikan lewat Script API v23 (`SetFocus(distance)`, `SetFocusObject(id)`, `ScriptPostProcess`) maupun properti Timeline baru **Focus Distance**.
- **Screen-Space Reflections (SSR)** di Post Processing (`ssr`, `ssrMaxDistance`, `ssrThickness`, `ssrRoughnessCutoff`, `ssrIntensity`; default mati): raymarch linier 28 langkah + penyempurnaan biner 4 langkah di ruang kamera setengah resolusi memakai G-buffer normal/roughness, kedalaman, dan warna adegan, dengan pudar halus di tepi layar, jarak maksimum, kekasaran tinggi, dan permukaan belakang, lalu jatuh kembali ke *environment probe* saat sinar meleset. Hanya memantul pada material yang menandai flag `receivesSsr` (PBR licin atau Mesh Material graph yang menyalakan opsi baru **Screen Reflections** di node *Mesh Output*, termasuk template **Water**). Di build Release, G-buffer scene otomatis aktif bila SSR dinyalakan, dan semua shader SSR ikut hot reload.
- **Procedural Sky, Time of Day & Aerial Perspective / Height Fog** (mode langit baru **Procedural** di tab *Environment*): atmosfer fisik bergaya Hillaire dengan 4 LUT compute (Transmittance `256×64` & Multi-Scattering `32×32` yang hanya dibangun ulang saat parameter berubah, Sky-View `192×108` per frame, serta Aerial Perspective + Height Fog froxel 3D `32×32×32` per view yang menggantikan kabut jarak datar saat mode Procedural aktif). Mendukung siang, senja, dan malam (cakram matahari, airglow, bidang bintang prosedural berkelip + tekstur bintang opsional, serta cakram bulan berfase), opsi **Sun Follows Time** untuk memutar directional light utama sesuai jam & garis lintang, pembaruan ulang *Environment Probe* otomatis setiap langkah `0.05` jam, properti Timeline baru **Time Of Day**, Script API v24 (`SetTimeOfDay(hours)` / `GetTimeOfDay()`), serta hot reload seluruh shader atmosfer. Scene Cubemap/Gradient lama tetap identik bit tanpa biaya tambahan.
- **Lit Decals tanpa peregangan** (`Decal` mendapat `decalLit`, `angleFade`, `normalMap`, dan `roughness`): decal kini membaca normal permukaan dari Scene G-buffer (`Decal.PS.hlsl` & `Object3d.PS.hlsl` berbagi fungsi pencahayaan + bayangan + clustered lights + IBL tunggal di `LightingCommon.hlsli`) sehingga jejak kaki atau retakan ikut gelap di dalam bayangan dan memudar halus pada permukaan curam (> `angleFade`, default `60°`) tanpa melar di dinding vertikal. Normal map opsional pada decal memiringkan normal permukaan sebelum pencahayaan; mode unlit/emissive (`decalLit` mati atau `additive` aktif) tetap tersedia untuk lingkaran sihir, dan scene lama tanpa kunci `decalLit` otomatis dimuat sebagai unlit. Di build Release, G-buffer scene otomatis aktif bila ada objek dengan komponen `Decal`.
- **Bayangan Spot & Point Light + Cascade Blend**: lampu **Spot** (hingga **4 terdekat** per tampilan ke dalam atlas perspektif `2048×2048` isi `2×2` tile `1024²`) dan lampu **Point** (**1 terdekat** per tampilan ke dalam cube shadow map `512² × 6` dengan perbandingan kedalaman sumbu dominan + 9-tap PCF) kini dapat mencetak bayangan lengkap dengan slope-scaled bias & normal bias per lampu (otomatis dilewati tanpa biaya saat mati). Batas kaskade bayangan matahari juga kini menyatu halus di ~10% ujung setiap kaskade sehingga garis perpindahan kaskade hilang. Inspector *Light* untuk Spot/Point mendapat centang **Cast Shadows** (`lightLocalCastShadow`, default mati agar scene lama tetap identik), `Shadow Bias`, dan `Shadow Strength`, serta `ScriptLightData::castShadows` tersedia di Script API v25.
- **Screen-Space Subsurface Scattering (SSS)** untuk kulit, lilin, daun, dan jeli: objek memilih ikut lewat `subsurface` (`0..1`) dan `subsurfaceColor` pada **PBR Material** dan **Stylized Material**, atau opsi **Subsurface** & **Subsurface Color** pada node **Mesh Output** di Mesh Material graph (`kMaterialFlagSkinSss`). Pass blur terpisah 2 arah (`Post.Sss.PS.hlsl`, 11 tap horizontal lalu vertikal, radius ruang dunia yang diskalakan oleh kedalaman, peluruhan Gaussian per kanal warna sehingga merah menyebar paling jauh di tepi bayangan, serta penolakan sampel berdasarkan kedalaman & flag SSS) hanya berjalan ketika ada objek SSS di scene (0 ms dan identik bit untuk objek tanpa flag). Di build Release, G-buffer scene otomatis aktif bila ada material SSS, dan shader `Post.Sss.PS.hlsl` ikut hot reload.
- **Shell Layers di Mesh Material Graph** untuk bulu, lumut, karpet rumput, dan sapuan kuas: node **Mesh Output** kini memiliki pengaturan **Shells** (`0 = mati`, `1..16` lapisan), **Shell Length** (jarak dorongan ruang dunia sepanjang normal hasil skinning), dan **Shell Shadows** (`Off` = hanya lapisan dasar mencetak bayangan, `On` = seluruh lapisan mencetak bayangan), serta 2 node input baru **Shell Layer** (`0..1`, `0` = dasar) dan **Shell Index** (`0..layers-1`) di tahap pixel & vertex. Digambar dalam satu draw call ber-instancing (`SV_InstanceID`), mendukung mesh skinned & skala 0.01x Mixamo, identik saat `Shells = 0`, dan dilengkapi 2 template siap pakai baru (**Fur** dan **Grass Carpet**) di menu *New Mesh Material* (termasuk pratinjau langsung di Material Graph).
- **Volumetric Fog + Light Shafts & Fog Volume** (`volumetricFog` di tab *Environment*, default mati agar scene lama identik bit & tanpa biaya VRAM/GPU): modul baru `render/VolumetricFog` berbasis grid froxel compute `160×90×64` (irisan kedalaman eksponensial hingga `volumetricDistance`), pass injeksi (`VolumetricFog.Inject.CS.hlsl`: kabut tinggi global + hingga 32 kotak komponen data **Fog Volume** baru dengan `color`/`density`/`edgeFade` + cahaya matahari berbayangan kaskade + lampu lokal terklaster & bayangan lokal dengan fase Henyey-Greenstein `volumetricAnisotropy` + reproyeksi temporal ber-jitter memakai matriks *view-projection* frame sebelumnya), pass integrasi analitik depan-ke-belakang (`VolumetricFog.Integrate.CS.hlsl`), dan komposit di `Post.Composite.PS.hlsl` (`t6`). Seluruh shader ikut hot reload, disimpan di JSON scene, dan berjalan sekitar `~0.32 ms` total frame GPU pada GTX 1650 Ti (jauh di bawah target 1,5 ms).
- **Motion Vectors MRT, Temporal Anti-Aliasing (TAA), & Camera Motion Blur**: pass opaque 3D kini menulis kecepatan layar per piksel (`DXGI_FORMAT_R16G16_FLOAT` pada `SV_TARGET3`, dipublikasikan di `ViewTextures` slot 6) dengan pelacakan matriks *world* dan *bone palette* frame sebelumnya (`b5`) per tampilan untuk objek statis, bergerak, ber-instancing, maupun berskinning (langit memakai reproyeksi analitik kamera). Tab *Environment* kini menyediakan pilihan **Anti-Aliasing** (`None` / `FXAA` / `TAA`, default tetap `FXAA` dan kompatibel mundur dengan `fxaa` JSON lama) serta **Motion Blur** (`motionBlur`, `motionBlurStrength`, `motionBlurMaxPx`). Saat **TAA** aktif, proyeksi di-jitter memakai urutan Halton(2, 3) 8 sampel (grid editor, gizmo, dan UI tetap tidak ber-jitter), diselesaikan di ruang HDR sebelum bloom lewat `Post.Taa.PS.hlsl` (Catmull-Rom 5-tap, YCoCg variance clipping, kompresi firefly HDR, reset otomatis saat camera cut / load scene / resize), dan **Motion Blur** (`Post.MotionBlur.PS.hlsl`) mengaburkan 11 tap depth-aware sepanjang vektor kecepatan yang dibatasi `maxPx`. Di build Release, G-buffer scene otomatis aktif saat TAA atau Motion Blur dinyalakan; keduanya ikut hot reload dan berjalan `< 0.05 ms` masing-masing pada GTX 1650 Ti (0 ms & identik bit saat mati).

### Navigasi: Recast & Detour
- `FindPath` memakai navigation mesh dari **Recast & Detour** (open source, lisensi zlib, submodule `externals/recastnavigation`) menggantikan grid lama.
- Membaca semua collider Static: kotak yang diputar, bola, kapsul, Mesh Collider, dan terrain.
- Jembatan dan atap yang cukup tinggi tidak lagi menutup jalan di bawahnya. Atasnya juga bisa dilewati.
- Lubang dan jurang tidak lagi dianggap lantai. Jalur tidak memotong sudut tembok.
- API script tidak berubah. Titik jalur kini ada di permukaan lantai.
- Toggle **Nav** di Scene view menampilkan navmesh (biru) dan ikut berubah saat level diedit.

### UI Game
- Komponen baru **UI Scroll View** (GameObject > UI > Scroll View): anak-anaknya hanya tampil di dalam kotaknya dan bisa digulir dengan roda mouse. Tombol yang dipilih dengan panah/pad otomatis digulir sampai terlihat. Script bisa mengubah `scroll` lewat `SetComponentField`.
- Panah, d-pad, dan stik kiri memindahkan tombol terpilih ke tombol terdekat ke arah itu, setelah script memanggil `SelectUIButton`. Sebelum itu panah tetap milik game.
- Layar yang lebih sempit dari 16:9 (4:3, layar dibagi dua) tidak lagi memotong UI: seluruh area 1280x720 diperkecil sampai muat.
- Huruf baru (misalnya kanji) tidak lagi membuat game berhenti sebentar: hanya baris yang berubah yang dikirim ke GPU. Kalau atlas huruf penuh, atlas dimulai ulang di frame berikutnya, jadi karakter tidak lagi menjadi kotak selamanya.
- Kotak dan teks UI digambar dalam satu draw call.

### Performa & memori
- Game hasil export menyimpan shader yang sudah dikompilasi di `shaders/cache`: mulai sekitar 1,1 detik, sebelumnya 2,1 detik. Run pertama tetap mengompilasi. Shader atau file include yang berubah dikompilasi ulang sendiri.
- Game hasil export tidak lagi membuat render target khusus editor (Scene view, Game view, preview model).
- Satu `Object3d` per objek untuk semua view (sebelumnya dua + satu transform bayangan). Mesh statis tidak lagi menyimpan bone palette 8 KB.
- Mesh Collider dengan mesh yang sama memakai satu shape Jolt bersama.
- Memahat terrain mengubah vertex langsung, 30 kali per detik. Sebelumnya file `.obj` ditulis ulang tiap 0,15 detik.
- Audio lebih dari 10 detik (musik) di-stream dari file, tidak lagi didekode penuh ke RAM saat dimuat. Loop dan pitch tetap jalan.
- GPU Particles hanya menggambar partikel yang hidup (daftar dibuat di GPU, lalu `ExecuteIndirect`). Waktu GPU per frame: sampel tornado 2,32 → 1,56 ms, sampel effects 2,70 → 2,43 ms. Paling terasa untuk partikel model.
- Export game mengompres gambar 256 px ke atas menjadi BC7 lengkap dengan mipmap (folder `Cooked`): memori tekstur sekitar 4 kali lebih kecil dan mipmap tidak dibuat lagi saat game mulai. Gambar kecil dan normal map tetap seperti biasa.

## [2.14.0] — 2026-11-21

### Fitur Baru: Effect Studio
- **Window > Effect Studio** menggantikan Effect Editor dan jendela Effect Graph: Node Tree di kiri, Viewer di tengah, tab parameter di kanan, Timeline di bawah. Panduan lengkap dalam bahasa Jepang: `EFFECT_STUDIO_JA.md`.
- **Efek = aset**: **New Effect** membuat `Assets/Effects/<nama>.prefab.json` dan membukanya sendiri (Prefab Mode), scene tidak berubah. Template: Blank, Hit Spark, Explosion, Magic Aura, Slash Trail, Tornado, Firework.
- **Node Tree**: induk-anak, lipat, drag untuk ganti induk, rename, Add Child / Duplicate / Delete. Jenis node: Sprite, Model, Ribbon, Mesh, Decal, Empty.
- **Tab parameter**: Common, Spawn, Position, Rotation, Scale, Color, Render, Advanced. Min/max = Fixed / Random, ukuran = Fixed / Curve, warna = Fixed / Gradient.
- **Timeline**: play/stop, lane per node (geser dan ubah panjang), playhead, mode Frames (60 fps, snap ke frame), kurva node terpilih di kanan.
- **Partikel model**: setiap partikel menggambar mesh 3D yang berputar, dengan cahaya.
- **Spawn dari induk**: partikel anak lahir dari partikel induk yang masih hidup (jejak percikan, ledakan kembang api), dengan warisan kecepatan, ukuran, rotasi, dan ikut induk.
- **Mesh Material graph** (`.vfxmesh.json`): permukaan objek 3D (Dissolve, Glass, Fresnel, vertex offset, VAT). Script: `PlayVat` / `StopVat` / `SeekVat` / `SetVatSpeed` (API v18).
- Node **Custom Code** (HLSL langsung) dan **Shader Function** (fungsi dari `Assets/Shaders/*.hlsl`), dengan tab kode di Studio (nomor baris, baris error merah, Ctrl+S membangun ulang graph).
- Komponen **Effect Player** dan `PlayEffect("nama", posisi)` di script.

### Catatan
- Script API naik ke v18: DLL script dibangun ulang otomatis saat project dibuka.

## [2.13.2] — 2026-11-18

### Perbaikan
- **Kotak Box Collider di Scene view kini ikut berputar bersama objek.** Sebelumnya kotak hijau selalu digambar lurus searah sumbu dunia, walaupun objeknya berputar. Collision di physics sudah memakai kotak yang berputar sejak awal, jadi yang salah hanya gambarnya.

## [2.13.1] — 2026-11-16

### Perbaikan
- **Script baru kembali memicu tawaran Reload di Visual Studio.** Sejak project script memakai wildcard (`Scripts\*.cpp`), membuat script lewat editor tidak lagi mengubah `GameScripts.vcxproj`, sehingga VS tidak tahu ada file baru: file itu terbuka tanpa autocomplete (*Miscellaneous Files*). Sekarang editor memperbarui waktu simpan file project (isinya tetap sama, jadi git tidak melihat perubahan), dan VS menawarkan **Reload**.

## [2.13.0] — 2026-11-16

### Kerja tim: merge scene
- **Scene dan prefab disimpan dalam format yang ramah git.** Objek ditulis berurutan menurut ID, dan urutan di Hierarchy disimpan per objek (urutan saudara). Dua orang yang menambah objek atau mengubah objek yang bersebelahan kini biasanya bisa di-merge langsung, juga lewat tombol merge di GitHub web. Menyimpan scene tanpa perubahan menghasilkan file yang sama persis. Scene lama ditulis ulang satu kali saat pertama disimpan (Console mengingatkan untuk meng-commit perubahan itu sendiri).
- Hierarchy: klik kanan > **Move Up** / **Move Down** untuk mengubah urutan. Hanya objek yang dipindah yang berubah di file.
- **Merge driver.** Saat project dibuka, editor otomatis menambahkan `*.scene.json` / `*.prefab.json` ke `.gitattributes` dan mendaftarkan dirinya di git config lokal (Console menampilkan "[Git] Scene merge driver set up"). Saat pull di Visual Studio (atau git di PC), scene dan prefab digabung per objek dan per field, Mapchip per petak, pengaturan scene per pengaturan. Objek yang dihapus satu pihak tapi diubah pihak lain tetap disimpan, dan anak dari objek yang dihapus dipindah ke root.
- **Window > Merge Conflicts.** Kalau dua orang mengubah field yang sama dengan nilai berbeda, scene sementara memakai nilai sendiri dan konfliknya dicatat di `<file>.merge.json` (di-gitignore). Saat scene dibuka, window ini menampilkan konflik per objek (klik nama objek untuk memilihnya; objek yang konflik ditandai kuning **(!)** di Hierarchy). Pilih **Mine** atau **Theirs** per field: nilainya langsung terlihat di scene sebagai preview, jadi bisa dicampur (misalnya posisi milikku, warna milik mereka). **Apply choices** menerapkan semuanya sebagai satu langkah undo; menutup window tanpa Apply mengembalikan nilai milikku dan konfliknya tetap tersimpan. Selama masih ada yang belum diputuskan, menu bar menampilkan tulisan kuning. Layar konflik Visual Studio tidak lagi muncul untuk scene.
- File yang tidak bisa dibaca atau versi formatnya lebih baru tidak disentuh merge driver, jadi git memakai penanganan konflik biasa.
- Window Merge Conflicts terbuka di branch tempat merge dilakukan, juga kalau semua nilai milikku yang dipakai (file scene tidak berubah, hanya laporannya yang muncul). Laporan menyimpan versi scene tempat ia dibuat, jadi tidak muncul di branch lain.
- Merge driver juga dipasang kalau repo git dibuat setelah project dibuka (misalnya "Create Git Repository" di Visual Studio).

### Kerja tim: pull dengan editor tetap terbuka
- Scene yang terbuka (dan prefab di Prefab Mode) dimuat ulang otomatis kalau berubah karena pull, dengan kamera dan seleksi tetap. Kalau ada perubahan yang belum disimpan, editor menggabungkannya dengan versi hasil pull (konflik masuk ke Merge Conflicts). Pull saat Play diterapkan setelah Stop.
- **Save tidak pernah menimpa** file yang berubah di disk sejak dibaca: editor merge dulu, baru menulis.
- Tile set dan Timeline ikut dimuat ulang setelah pull. Kalau ada editan lokal yang belum disimpan, versi hasil pull yang dipakai dan editan sendiri disimpan di `Library/Conflicts`.
- Selama git bekerja (`.git/index.lock` ada), editor tidak membuat `.meta`, tidak mengubah `.gitignore`/`.vcxproj`, dan menunda reload. Pull tidak lagi gagal karena "untracked file would be overwritten".

### Fitur Baru: pindah branch dari editor
- Tombol **Branch: <nama>** di kanan menu bar: daftar branch lokal dan branch yang hanya ada di server, klik untuk pindah. **New Branch...** membuat branch baru dari branch sekarang.
- Perubahan yang belum disimpan: pilih **Save and switch** / **Switch without saving** / **Cancel**. Setelah pindah, scene, asset dan script dimuat ulang.
- Kalau git menolak karena ada perubahan yang belum di-commit, **Keep my changes aside and switch** menyimpannya sementara (git stash). Saat kembali ke branch itu, editor menawarkan **Restore my changes**.
- Pindah branch di Visual Studio juga langsung terlihat di tombol ini. Commit, pull dan push tetap lewat Visual Studio.

### Fitur Baru: UI game di scene
- **GameObject > UI**: Canvas, Panel, Image, Text, Progress Bar, Button. Elemen UI adalah objek scene biasa, jadi ikut undo, prefab, merge, save/load dan export.
- Komponen **Canvas** (area referensi 1280x720, diskalakan menurut tinggi window, jadi tidak melar di layar 16:10 atau 21:9) dan **UI Rect** (anchor, pivot, offset, ukuran). Elemen digambar di Game view (Edit dan Play) dan di game hasil export, di atas tampilan 3D dan di bawah UI dari kode.
- **UI Text** (sampai 255 byte, ukuran, warna, perataan, huruf Jepang), **UI Image** (texture + warna), **UI Progress Bar** (nilai 0..1, warna isi dan latar), **UI Button** (label, warna normal/hover/ditekan, ukuran label).
- Script API v17: `SetUIText`, `SetUIVisible`, `SetUIProgress`, `SetUIColor`, `SetUIImage` dan `SelectUIButton` mencari elemen lewat nama. Klik tombol (mouse, atau Enter/Space/pad A pada tombol yang dipilih) memanggil `OnUIButton(name)` di semua script. Fungsi UI lama (`UIText`, `UIButton`, ...) tetap bekerja.
- Window **UI Editor** untuk mengatur layout canvas.

### Panduan
- `GUIDE_JA.md` bab 4 menjelaskan pull/push di Visual Studio dengan editor terbuka, Window > Merge Conflicts, larangan "Keep Current" / "Take Incoming" untuk scene dan prefab, dan cara menyelesaikan pull request yang tidak bisa di-merge di GitHub web (merge `origin/master` ke branch di Visual Studio). `README_TEAM.md` diperbarui.

## [2.12.0] — 2026-11-12

### Kerja tim dengan GitHub
- **Project dari engine yang lebih baru kini hanya-baca.** Editor versi lama yang membuka project versi lebih baru tidak lagi menyimpan scene, prefab, aset maupun pengaturan project. Sebelumnya data yang belum dikenalnya (misalnya lapisan Mapchip) diam-diam hilang. Menu bar menampilkan tulisan merah **READ-ONLY** dengan cara memperbaikinya.
- **Script tanpa konflik merge.** `GameScripts.vcxproj` sekarang memakai `Scripts\*.cpp` dan `Scripts\*.h`, jadi script baru tidak lagi mengubah file project, dan dua orang yang menambah script tidak bentrok. Project lama diubah otomatis satu kali (Console mengingatkan untuk commit perubahan itu).
- **`.meta` sama di semua PC.** GUID baru (aset tanpa `.meta`, atau GUID kembar) sekarang dihitung dari path file, jadi setiap editor menulis `.meta` yang sama dan `git status` tidak lagi menunjukkan `.meta` yang terus berubah.
- **Semua file bersama disimpan lewat file sementara.** Ini termasuk Material/Particle Graph, Animator, Timeline, `input.json`, terrain, material dan `project.json`, jadi crash atau disk penuh tidak meninggalkan file setengah jadi yang bisa ter-commit. File yang ditandai read-only di Windows tetap tidak ditimpa.
- File `*.tmp` sisa crash tidak lagi diberi `.meta`. `.gitignore` project baru (dan project lama, saat dibuka) mengabaikan `*.tmp`.
- Membuka scene yang memakai prefab yang belum di-commit atau belum di-pull sekarang menampilkan peringatan di Console.
- ID objek baru dimulai dari angka acak setiap kali scene dibuka, jadi dua orang yang menambah objek di scene yang sama tidak mendapat ID yang sama setelah merge.
- Saat editor menaikkan `engineVersion` di `project.json`, Console mengingatkan bahwa semua anggota tim perlu versi engine itu.

## [2.11.1] — 2026-11-12

### Perbaikan
- Setelah `git pull`, editor sekarang build ulang script project secara otomatis saat project dibuka, kalau ada file `.cpp`/`.h` di `GameScripts/Scripts` yang lebih baru dari `GameScripts.dll`. Sebelumnya teman satu tim tetap memakai DLL lama, sehingga script baru (misalnya `BossScript`) tidak terdaftar sampai mereka menekan Build Scripts sendiri.
- Mengganti nama atau memindahkan scene startup (lewat Hierarchy > Rename Scene atau panel Project) sekarang juga memperbarui `startupScene` di `ProjectSettings/project.json`. Kalau startup scene tidak ditemukan saat project dibuka, Console menampilkan peringatan dan cara memperbaikinya.

## [2.11.0] — 2026-11-12

### Mapchip: membuat level lebih mudah
- Ukuran grid (**Columns / Rows**, sampai 256x256) dan **Tile Size** bisa diatur di Inspector. Petak yang masih muat tetap ada, petak baru kosong.
- **Layout**:
  - **Tampak samping (X / Y)** untuk platformer.
  - **Tampak atas (X / Z)**: level diletakkan di lantai, cocok untuk game 3D tampak atas.
- Grid bisa di-scroll dan di-zoom. Mengecat cukup dengan drag: klik kiri untuk kuas, klik kanan untuk menghapus. Satu goresan menjadi satu langkah undo.
- **Auto Build** membuat ulang level setiap selesai mengecat. Kalau tidak aktif, muncul peringatan saat grid sudah berubah sejak Build terakhir.
- **Lapisan (sumbu ketiga):** grid bisa punya sampai 64 lapisan (**Columns / Rows / Layers**).
  - Pada Tampak samping, lapisan berikutnya ada di belakang (+Z). Pada Tampak atas, lapisan berikutnya satu lantai lebih tinggi (+Y).
  - Slider **Edit Layer** memilih lapisan yang dicat, dan lapisan sebelumnya tampil samar di grid sebagai panduan.
  - Ada tombol **Copy Layer to Next** dan **Clear Layer**.
  - CSV menyimpan lapisan berurutan, dipisah satu baris kosong. CSV lama tetap terbaca sebagai satu lapisan.
  - Muncul peringatan kalau petak terisi lebih dari 20.000, karena setiap petak menjadi satu objek.
- **Save Mapchip CSV** sekarang ditulis lewat file sementara, jadi file lama tidak rusak kalau penulisan gagal.
- **Load Mapchip CSV** sekarang menandai scene belum tersimpan dan bisa di-undo. Sebelumnya grid yang dimuat bisa hilang saat editor ditutup tanpa peringatan.

### Perbaikan
- Menutup objek yang punya anak di **Hierarchy** (klik panah) sekarang benar-benar menyembunyikan anak-anaknya. Sebelumnya anak-anaknya muncul lagi sebagai objek root.

### Panduan
- `GUIDE_JA.md` punya bab baru: **9. マップチップでレベルを作る** (cara membuat level dengan Mapchip, tile set, lapisan, model lewat prefab, tag untuk script) dan **10. 最近の主な新機能** (ringkasan fitur baru dan letak menunya). `README_TEAM.md` juga menyebut cara membuat level.

## [2.10.0] — 2026-11-10

### Fitur Baru: Tile Set untuk Mapchip
- Jenis petak Mapchip sekarang bisa diatur sendiri lewat **Window > Tile Set Editor** (atau **Edit Tile Set...** di Inspector). Petak bisa ditambah, diganti nama, diganti warna dan dihapus, maksimal 63 jenis. Tile set disimpan sebagai aset `*.tileset.json` dan bisa dipakai bersama oleh semua level.
- Setiap jenis petak bisa memakai **prefab**, yang dibuat dengan ukuran aslinya oleh **Build Level Objects**. Petak tanpa prefab memakai bentuk cadangan: Block (kubus padat), Trigger (kubus yang bisa dilewati) atau Marker (objek kosong). Tag objek bisa diatur dan defaultnya nama petak.
- Nomor petak tidak pernah berubah, dan nomor yang sudah dihapus tidak dipakai ulang, jadi CSV dan scene lama tetap berarti sama. Menghapus petak yang masih dipakai akan meminta konfirmasi lebih dulu, lalu petaknya menjadi Empty.
- Scene lama tanpa tile set tetap memakai petak bawaan: 1 Wall, 2 Spike, 3 Spawn, 4 Goal.

### Perbaikan
- Checkbox **Is Trigger** di Sphere Collider sekarang benar-benar membuat objek menjadi trigger (physics dan NavGrid). Satu objek adalah satu body physics: kalau Box dan Sphere aktif dan hanya satu yang trigger, seluruh objek menjadi trigger dan Console menampilkan peringatan. Box Collider yang dimatikan atau dihapus tidak lagi membuat objek menjadi trigger.
- **Paste Component Values** menyalin semua nilai: Sphere memakai Is Trigger miliknya sendiri, Box ikut Provides Contacts, Camera ikut Enabled, Light ikut tipe, arah, decay, falloff dan semua pengaturan shadow, Audio Source ikut Pitch dan Bus.
- Copy/Paste dari header **Audio Source** di Inspector sekarang berfungsi (sebelumnya tidak pernah tersalin).
- Copy/Paste untuk **Mesh Filter & Renderer** dan **Mapchip** dinonaktifkan (abu-abu), karena belum ada yang bisa ditempel dan klik Paste sebelumnya hanya menambah langkah undo kosong.
- Menyimpan scene, prefab dan save data sekarang ditulis ke file sementara dulu, lalu menggantikan file lama. Kalau penulisan gagal (disk penuh, file read-only atau dipakai program lain, crash), file lama tetap utuh, scene tetap ditandai belum tersimpan, dan salinan auto-save tidak dihapus.
- Save data tidak lagi membuat game crash kalau teks yang disimpan berisi huruf Jepang yang terpotong (misalnya hasil `LoadText` ke buffer kecil).
- Kalau slot texture GPU hampir habis, texture baru memakai texture putih dan sisa slot disimpan untuk render target, jadi resize window tidak lagi crash.
- File debug script (PDB) yang terbaru tidak lagi dihapus saat editor dibuka, jadi breakpoint di script tetap bisa dipakai tanpa build ulang.
- **Mapchip Level Editor**:
  - Tombol baru **Build Level Objects** membuat satu objek anak per petak: Wall = kubus statis, Spike = kubus trigger, Spawn/Goal = penanda kosong. Nama petak menjadi tag. Membuat ulang menggantikan hasil sebelumnya dalam satu langkah undo. Ini menggantikan checkbox "Render 3D Blocks in Viewport" yang tidak berfungsi.
  - File CSV sekarang bisa dipilih, dengan default `Assets/Levels/<nama scene>.csv` di dalam project, jadi ikut di-export. Kalau gagal menyimpan atau membuka, ada pesan di Console.
  - CSV yang barisnya tidak sama panjang tidak lagi membuat editor crash. Baris pendek diisi petak Empty.
  - New Scene dan scene yang disimpan tanpa data mapchip tidak lagi mewarisi grid dari scene sebelumnya.
- Dialog **Unsaved Changes** saat menutup editor sekarang menampilkan file di `Assets` yang dibuat di sesi ini (scene, prefab, graph, terrain, dll.), karena file itu sudah tersimpan di disk sejak dibuat. File yang dicentang dipindah ke Recycle Bin saat memilih **Don't Save**. Defaultnya tidak ada yang dicentang. File yang hanya dipindah atau diganti nama tidak ikut terdaftar. Don't Save juga menghapus salinan auto-save scene, jadi perubahan yang dibuang tidak ditawarkan lagi saat editor dibuka.

## [2.9.1] — 2026-11-09

### Perbaikan
- Window graph (Material/Particle Graph) ikut pindah saat file atau foldernya di-rename/dipindah di panel Project, dan berhenti menulis file yang sudah dihapus.
- Angka yang masih diketik di window graph sekarang tersimpan saat graph lain dibuka, saat Close ditekan, atau saat window ditutup.
- Kalau file graph tidak bisa ditulis (read-only atau dipakai program lain), muncul label merah **Not saved**. Editan tidak hilang: Close dan membuka graph lain ditolak, dan editan tersimpan begitu file bisa ditulis lagi.
- Pipeline GPU lama dari material/particle graph dilepas setelah graph diubah (sebelumnya menumpuk sampai editor ditutup).
- Effect Editor selalu mengedit layer yang dipilih; petunjuk preview menjadi "Press Play above to see the effect here."

## [2.9.0] — 2026-11-08

### Fitur Baru: Material Graph dan Particle Graph
- **Material Graph (runtime)**: GPU Particles mendapat field **Material** yang menunjuk file `.vfxmat.json`. Graph node menentukan warna dan opacity setiap piksel partikel. Node yang tersedia: Color/Float/Vector3/Time, math (Add, Multiply, Lerp, Step, Smoothstep, Remap, dll.), Particle Color/Age/Random, Texture Sample (sampai 4 tekstur), Panner, Rotator, Flipbook, Polar Coordinates, Noise, Radial Gradient, Dissolve. Material yang rusak menampilkan pesan dan partikel tetap tergambar seperti biasa. Window editor graph-nya menyusul di fase berikutnya.
- **Window Material Graph** (*Window > Material Graph*, tombol **Edit Material / New Material...** di Inspector GPU Particles, atau double-click file `[MAT]` di panel Project): palet node yang bisa dicari, canvas, dan panel detail dengan penjelasan setiap node. Tarik dari pin ke pin untuk menyambung (pin berwarna per tipe, pin yang cocok disorot, alasan penolakan ditampilkan). Lepas kabel di tempat kosong untuk memilih node yang langsung tersambung. Undo/Redo, Duplicate (Ctrl+D), Fit (F). Perubahan tersimpan otomatis, jadi partikel di Scene view langsung berubah. Template: Soft Glow, Scrolling Fire, Dissolve, Flipbook Smoke, Energy Ring. Semua nama node dan petunjuk tersedia dalam bahasa Jepang dan Indonesia.
- Material Graph juga bisa dipakai **Trail** (field Material + tombol Edit/New Material di Inspector Trail).
- Panel **preview** di window Material Graph: material langsung terlihat pada beberapa partikel.
- Tekstur yang dipilih di node material tetap ditemukan setelah file tekstur dipindah atau di-rename.
- **Particle Graph (runtime)**: GPU Particles mendapat field **Graph** (`.vfxparticle.json`) yang menentukan sendiri bagaimana partikel lahir dan bergerak. Spawn: Sphere/Box/Ring Shape, Cone Direction, Random Range, Emitter. Update: Gravity, Drag, Wind, Vortex, Curl Noise, Point Attractor, Floor Collision, Kill. **Curve** dan **Gradient** (sampai 8 key) untuk ukuran dan warna sepanjang umur partikel. Material Graph tetap bisa dipakai bersamaan.
- **Parameter efek**: graph bisa punya sampai 8 parameter (angka, vektor, warna). Nilainya bisa diubah per objek di Inspector (dengan tombol Reset) dan dari script dengan `SetEffectParameter("Spin", 6.0f)`. `kScriptApiVersion` naik ke 16, jadi script project perlu di-build ulang.
- Template particle graph di Inspector (**New Particle Graph...**): Fountain, Magic Swirl, Burst, Rising Embers. Window graph yang sama juga mengedit particle graph (judulnya berubah menjadi **Particle Graph**): palet node partikel, daftar **Parameters** (tambah, rename yang ikut mengubah node, tipe, nilai bawaan), editor key **Curve** (titik bisa diseret) dan **Gradient**, preview partikel langsung. Buka lewat **Edit Graph** di Inspector, double-click file `[PFX]` di panel Project, atau dari window graph.

- **Panel preview di Effect Editor**: efek yang sedang di-preview tampil sendiri (tanpa objek lain) di dalam window. Seret untuk memutar kamera, roda mouse untuk zoom. Efek baru dari template langsung diputar.

### Perubahan (tanpa duplikasi antara Effect Editor dan Inspector)
- Kurva **Size over Lifetime** (key bisa diseret) dan gradien **Color over Lifetime** pindah ke Inspector GPU Particles, menggantikan baris angka Size/Color Start/Middle/End.
- Effect Editor hanya berisi timing, timeline, preview dan Preview Motion. Layer yang memakai particle graph menampilkan penjelasan dan tombol **Edit Graph**.
- Selama field **Graph** terisi, Inspector GPU Particles menyembunyikan field yang tidak dipakai graph (Life, Speed, Shape, Gravity, Floor, Intensity, ...). Nilainya tetap tersimpan.
- Checkbox **Post FX** cukup ada di toolbar Scene (dihapus dari Effect Editor).
- Menu *Window > Material Graph* menjadi *Window > Effect Graph* (window yang sama untuk material dan particle graph).
- Effect Editor mengikuti layer yang dipilih di Hierarchy.

### Pengujian rilis
- Smoke test export baru (`Tools/SmokeTestExport.ps1 -Sample effects`): project dengan satu material graph dan satu particle graph di-export lalu dijalankan. Game gagal (`--smoke-frames`) kalau ada graph yang hilang atau tidak ter-compile. Berjalan di CI dan di `MakeRelease.ps1` (memakai editor dan runtime dari paket rilis itu sendiri).

### Perbaikan
- Preview Effect Editor langsung berhenti selama window Material Graph tertutup.
- Tombol Delete, Ctrl+Z dan Ctrl+D di window Material Graph / Animator tidak lagi ikut menghapus atau mengubah objek yang dipilih di scene.

## [2.8.1] — 2026-11-07

### Perbaikan
- Scene dengan siklus parent (file rusak) tidak lagi membuat editor hang saat ada efek atau partikel.
- `SetParticlesEmitting(false)` dan field `emitting` sekarang bisa menghentikan layer efek yang sedang berjalan.
- Timeline Effect Editor memakai aturan layer yang sama dengan runtime, jadi panjang lane sesuai.
- GPU Particles: objek yang kembali dari pool memakai buffer GPU yang sama (tidak membuat buffer baru setiap spawn), dan partikel lamanya tidak muncul lagi.

## [2.8.0] — 2026-11-07

### Fitur Baru
- **Look Preset** di panel Post Processing: Clean Default, Vivid Action, Cinematic Warm, Neon Glow, Dark Moody. Bayangan, ambient occlusion, dan kabut tidak ikut berubah.
- **Post FX di Scene view** (toolbar viewport atau "Preview in Scene View"): bloom, grading, dan efek layar game terlihat saat merancang. Default mati karena menambah satu pass post-process.
- **Screen Effects studio**: coba shader `ScreenEffect.*.PS.hlsl` beserta parameternya tanpa menulis script.
- **Effect Editor** (*Window > Effect Editor*, atau *GameObject > Visual Effects > Effect*): efek berlapis berbasis prefab. Root efek memakai komponen baru **Effect Timing** (start delay, duration, loop, despawn saat selesai, impact pulse per layer), dan setiap anak dengan GPU Particles atau Trail menjadi satu layer.
  - Transport Play/Pause/Restart/Stop dengan kecepatan 0,1–2x, lane waktu per layer, kurva *Size over Lifetime* yang bisa diseret, dan gradien *Color over Lifetime*.
  - **Preview Motion** (Circle, Figure Eight, Line) hanya menggerakkan tampilan di Edit, sehingga Trail bisa dilihat tanpa Play. Posisi yang disimpan tidak berubah.
  - Template: Hit Spark, Explosion, Magic Aura, Slash Trail. **Save as Prefab**, lalu `InstantiatePrefab` dari script akan memutar efek dari awal setiap kali di-spawn (termasuk dari pool).
  - Di Edit, efek hanya bergerak saat di-preview; efek lain diam.
- Script: `TriggerImpactPulse(bloom, blur, seconds, shake)` dan `SetLookPreset("Dark Moody")`. `kScriptApiVersion` naik ke 15, jadi script project perlu di-build ulang.
- **Impact Pulse**: kilatan bloom, radial blur, dan guncangan kamera yang memudar sendiri, bisa diuji di Edit mode lewat tombol **Test Impact Pulse**. Engine memakai slot efek layar 4; script tetap memakai slot 0..3.

## [2.7.0] — 2026-11-07

### Perubahan
- **Particle System (CPU) digabung ke GPU Particles.** Hanya ada satu komponen partikel. Scene dan prefab lama otomatis dimuat sebagai GPU Particles dengan nilai terdekat; opsi "Attach To" lama menjadi parent di Hierarchy.
- GPU Particles mendapat **Upright Billboard** (partikel berdiri di sumbu Y, untuk api dan rumput) dan **Spawn Burst** (prefab menyemburkan partikel saat di-spawn atau diambil dari pool).
- `EmitParticles()` dan `SetParticlesEmitting()` sekarang bekerja pada GPU Particles. Script tidak perlu diubah.

## [2.6.0] — 2026-11-07

### Fitur Baru
- **Bentuk emitter GPU Particles**: Titik, Bola, Kotak, Kerucut, dan Cincin, ikut rotasi dan skala objek, dengan gizmo oranye di Scene view untuk objek terpilih.
- **Arah Radial**: partikel menjauh dari pusat bentuk, untuk ledakan dan gelombang kejut.
- **Partikel memanjang (stretched billboard)**: `stretchFactor` membuat percikan dan hujan berbentuk goresan searah gerak. Preset Sparks kini memakainya.
- Preset baru: **Shockwave Ring**, **Explosion**, **Portal**. Scene lama tetap terlihat sama (titik, arah, tanpa regangan).

## [2.5.3] — 2026-11-07

### Perbaikan
- Mengganti nama scene di Hierarchy lalu Ctrl+S tidak lagi mengembalikan nama lama: file scene (beserta `.meta`) ikut diganti namanya. Kotak nama langsung bisa diketik (huruf tidak lagi memicu shortcut tool), dan double-click tidak lagi menutup daftar objek.

## [2.5.2] — 2026-11-06

### Perbaikan
- Setelah update engine, script tidak lagi ditolak dengan "built against a different engine version". Editor sekarang otomatis menjalankan **Rebuild** penuh satu kali bila DLL ditolak karena versi API berbeda. Export game selalu memakai Rebuild. Penyebabnya: header SDK hasil update membawa tanggal lama, jadi build incremental memakai ulang file `.obj` dari versi sebelumnya.

## [2.5.1] — 2026-11-06

### Perbaikan
- Build script tidak lagi tertahan di "Status: Compiling..." selamanya. Penyebabnya: program bantu Visual Studio (`mspdbsrv.exe`, `vctip.exe`) masih hidup setelah build selesai dan memegang output build. Akibatnya script baru tidak pernah di-load dan player tidak bergerak. Editor sekarang berhenti membaca output begitu MSBuild selesai (juga untuk export game dan git).

### Perbaikan
- Paste Component pada Camera kini ikut menyalin Orthographic dan Size; gizmo kamera orthographic digambar sebagai kotak seukuran area yang terlihat.

## [2.5.0] — 2026-11-05

### Fitur Baru
- **Kamera orthographic**: komponen Camera punya centang *Orthographic* + *Size* (setengah tinggi area yang terlihat). Cocok untuk tampilan isometric. Script: `ScriptCameraData::orthoSize`. API script naik ke versi 14, jadi rebuild script project setelah update.

## [2.4.3] — 2026-11-04

### Perbaikan
- `SetRotation`, `SetPosition`, dan `SetScale` tidak lagi menimpa perubahan `self->translation` / `rotation` / `scale` yang dibuat script di frame yang sama (player bisa berputar tapi tidak berpindah). Rebuild script project setelah update.

## [2.4.2] — 2026-11-04

### Perbaikan
- Update engine tidak lagi gagal di tengah jalan saat `engine.json` sedang dibaca program lain (antivirus, indexer): tiap file ditunggu sebentar, lalu ditimpa langsung bila tidak bisa diganti nama. Pesan error kini menyebut bila sebagian update sudah terpasang.

## [2.4.1] — 2026-11-04

### Fitur Baru
- **Warna material dari file model**: model low-poly tanpa tekstur (glTF, FBX, OBJ) kini tampil dengan warna tiap bagiannya. Material Color di Inspector tetap dikalikan ke semuanya, jadi mudah dipakai untuk mewarnai varian (mis. zombie kehijauan).

### Catatan
- Karakter FBX hasil ekspor Blender dengan skala unit cm/m yang tidak konsisten bisa tampil pecah. Pakai versi glTF-nya (FBX dari Mixamo aman).

## [2.4.0] — 2026-11-04


### Perbaikan
- Menyeret sumbu Z gizmo tidak lagi melempar objek jauh; Ctrl+Z / Delete saat mengetik di field tidak lagi mengubah scene; Ctrl+Shift+Z tidak lagi menjalankan Undo dan Redo sekaligus.
- Duplicate (dan Ctrl+D yang sebelumnya tidak berfungsi) kini menyalin seluruh hierarki dan semua objek yang terpilih; sebelumnya anak-anak objek hilang dari salinan.
- Joint di dalam prefab tetap tersambung pada setiap instance; mengganti nama file prefab tidak lagi memutus link.
- Rotasi di Timeline berputar lewat jalur terpendek; event pada detik 0 kini terpanggil.
- Geseran beberapa objek sekaligus mengikuti arah dunia walau parent-nya berputar.
- Pilihan Auto Save diingat setelah editor ditutup.
- Ragdoll yang jatuh jauh tidak lagi menghilang dari layar.
- Gizmo rotasi dan skala kini berlaku untuk semua objek yang terpilih.
- Label field komponen tampil rapi dan ikut bahasa editor; bahasa Indonesia kini selengkap bahasa Jepang.
- Generate Terrain kadang menampilkan mesh lama; undo setelah Generate kini kembali ke terrain sebelumnya.
- Riwayat undo scene tidak lagi hilang setelah membuka Prefab Mode.
- Override prefab kini per field: mengubah `lifetime` sebuah Trail atau satu sumbu skala hanya mengunci field itu, field lain tetap mengikuti prefab.

### Fitur Baru
- **Blend tree 2D** di Animator: isi Parameter Y (mis. moveX / moveY) dan posisi tiap klip untuk gerakan delapan arah.
- **Gizmo rotasi ala Blender**: cincin per sumbu; saat diseret tampil juring arah putaran, panah, dan sudut dalam derajat.
- **Gizmo**: mode Local/World, Snap (atau tahan Ctrl), F untuk fokus kamera ke objek terpilih.
- **Override prefab**: garis biru di Inspector untuk field yang di-override, klik kanan > Revert Override.
- **Timeline**: nilai key bisa diketik langsung.
- **Prefab tertaut**: instance mengingat prefab-nya. Inspector punya Apply (simpan ke prefab, perbarui semua instance), Revert, dan Unlink; membuka scene mengambil perubahan prefab terbaru. Posisi, rotasi, dan parent tiap instance tetap. Perubahan yang dibuat pada satu instance menjadi override: tetap saat prefab berubah, terdaftar di Inspector, dan bisa di-Revert satu per satu. Id objek anak tetap sama setelah sinkron, jadi referensi script ke anak tidak putus.
- **Multi-select**: Ctrl+klik di Hierarchy; Delete menghapus semua, gizmo pindah menggeser semua.
- **Editor dalam bahasa Jepang lengkap**: semua panel Inspector, modal, dan pesan status kini ikut Options > Language.
- **Auto-save**: scene yang belum disimpan disalin tiap 2 menit ke `Library/AutoSave`; saat scene dibuka setelah editor tertutup tiba-tiba, editor menawarkan memulihkannya.
- **Decal**: komponen `Decal` mengecat tekstur ke permukaan di dalam kotak objek, misalnya tanda serangan di lantai.
- **Timeline**: komponen `Timeline` dan Window > Timeline untuk adegan dan gerakan berskrip: key posisi, rotasi, skala, serta event untuk script.
- **Kabut**: di Lighting & Environment, berdasarkan jarak dan ketinggian. Script: `fogEnabled`, `fogColor`, `fogDensity`, `fogHeight`, `fogHeightFalloff` di `ScriptPostProcess`.
- **Terrain**: komponen `Terrain` membuat mesh dan Mesh Collider dari noise atau gambar heightmap.
- **Trail**: komponen `Trail`, ekor pita yang selalu menghadap kamera, untuk tebasan, dash, dan peluru.
- **Partikel GPU**: komponen `GPU Particles` untuk ribuan partikel lewat compute shader, dengan preset Fire, Sparks, Smoke, Magic, dan Snow serta pratinjau langsung di Scene view.
- **Audio 3D**: suara mengikuti posisi dan arah kamera game (kiri/kanan) serta mengecil dengan jarak. Bisa lewat komponen Audio Source (`3D Sound`, `Min/Max Distance`) atau script (`PlayAudioAt`, `PlayAudioOn`).
- **Doppler dan dinding pada audio 3D**: suara yang mendekat terdengar lebih tinggi, yang menjauh lebih rendah; suara di balik collider Static terdengar lebih pelan dan teredam.
- **Partikel GPU**: tabrakan dengan lantai (`Collide With Floor`, `Floor Height`, `Bounce`), gradasi 3 titik warna/ukuran (`Use Middle Key`), dan emitter digambar dari jauh ke dekat.
- **Trail dengan tekstur**: field `Texture` di komponen Trail.
- **Prefab Mode**: buka prefab sendirian (tombol Open di Inspector atau klik kanan file prefab), simpan dengan Ctrl+S, lalu Back to Scene.
- **Prefab variant**: Create Variant membuat prefab baru yang mengikuti prefab asalnya dan menyimpan perbedaannya sendiri.
- **Nested prefab**: prefab di dalam prefab lain tetap mengikuti perubahan prefab dalamnya.
- **Pahat terrain**: centang Sculpt di komponen Terrain, lalu seret di Scene view (Raise, Lower, Smooth, Flatten). Lingkaran kuas tampil di permukaan; Ctrl+Z membatalkan satu goresan.
- **Decal tidak lagi mengecat karakter**: objek ber-Rigidbody dan model beranimasi tidak terkena tanda di lantai.
- **Bus audio, pitch, dan batas suara**: bus Effects/Music/Voice/UI dengan `SetBusVolume`, `SetAudioPitch`, maksimal 64 suara (12 per klip); musik tidak pernah tergantikan.
- **Audio Source dari script**: `PlayAudioSource`, `StopAudioSource`. Play On Awake kini juga berlaku untuk objek yang muncul saat Play (spawn, pool, `LoadScene`).
- **Komponen dari script**: `HasComponent`, `AddComponent`, `RemoveComponent`, dan `GetComponentFloat/Int/Bool/Vector3` beserta `Set...`-nya untuk data component.
- **Kamera first/third person**: `GetMouseDelta`, `GetMouseWheel`, `SetCursorLocked`.
- **Proyeksi**: `ScreenPointToRay` dan `WorldToCanvas` untuk memilih objek 3D dan UI yang mengikuti objek.
- **`PrewarmPrefab(nama, jumlah)`**: mengisi pool lebih awal agar spawn pertama tidak tersendat.
- **Crash di script tidak lagi menutup editor**: Play berhenti, scene dipulihkan, DLL dimuat ulang, dan Console menunjukkan class serta objeknya. Game Release tetap membuat crash dump.
- **Samples > Third Person Demo**.
- **Post-processing per scene** (Lighting & Environment): tone mapping ACES, bloom, exposure, kontras, saturasi, tint, vignette, letterbox, FXAA. Scene baru aktif; scene lama tetap tampil seperti semula sampai diaktifkan.
- **Efek layar dari script**: `SetScreenEffect` menjalankan shader buatan sendiri di atas gambar HDR dan bisa membaca depth. Bawaan: `ScreenEffect.Slash` dan `ScreenEffect.RadialBlur`. Ubah tampilan saat bermain dengan `Get/SetPostProcess`.
- **Fisika Jolt** menggantikan solver lama: benda bisa berputar dan bertumpuk stabil, collider kotak mengikuti rotasi objek, dan Sphere Collider kini ikut menahan benda.
- **Komponen baru**: Capsule Collider, Mesh Collider (segitiga model; tidak pernah disimulasikan), Joint (Fixed, Point, Hinge, Distance).
- **Rigidbody**: Friction, Freeze Rotation, Continuous Collision (peluru cepat tidak menembus dinding tipis). Gerakan Rigidbody kini halus di monitor di atas 60 Hz.
- **`Raycast` dan `OverlapSphere`** kini mengikuti rotasi, kapsul, dan mesh.

- **PBR**: komponen **PBR Material** (metallic, roughness, emissive, normal map, peta occlusion/roughness/metallic). Peta yang dibawa model dipakai otomatis. **Save As Material Asset** membuat `.material.json` yang bisa dipakai bersama banyak objek.
- **Cahaya dari langit (IBL)**: material PBR memantulkan skybox, termasuk mode gradient dan warna polos. **Environment Intensity** ada di Lighting & Environment.
- **Bayangan cascade**: bayangan tajam di dekat kamera sampai **Shadow Distance**. Scene baru memakai 3 cascade; scene lama tetap satu shadow map (Shadow Cascades 0) sampai diubah.
- **Lampu tanpa batas 3**: sampai 1024 point dan spot light, dengan cluster agar setiap piksel hanya menghitung lampu terdekat (maksimum 64 per cluster).
- **Ambient Occlusion** di Post Processing: aktif di scene baru.
- **Instancing otomatis**: mesh statis dengan model dan material yang sama digambar dalam satu draw call, termasuk di shadow pass.

- **`MoveCharacter` memakai Jolt**: kini mengenal kotak yang diputar, kapsul, dan mesh collider.
- **Blend tree** di Animator: satu state mencampur beberapa klip menurut parameter float, dengan fase yang sama agar langkah kaki tetap selaras.
- **Layer animasi**: `PlayAnimationLayer` memainkan klip di atas state machine, bisa dibatasi ke satu tulang dan turunannya (menebas sambil berlari).
- **Attach ke tulang**: `AttachToBone` dan komponen Bone Attachment. `GetBonePosition` membaca posisi tulang.
- **Root motion**: opsi `rootMotion` di Animator; gerakan klip menggerakkan objek lewat collider-nya.
- **IK**: `SetBoneIK` menaruh kaki atau tangan tepat di sasaran.
- **Ragdoll**: `SetRagdoll` menyerahkan rangka ke fisika.

### Perubahan Perilaku
- `MoveCharacter` melihat objek lain pada posisi awal frame, jadi dua karakter yang bergerak di frame yang sama bisa sedikit tumpang tindih sesaat.
- Project lama perlu Build Scripts ulang (`kScriptApiVersion` 11).
- Scene lama dengan lebih dari 3 point light atau 3 spot light kini menampilkan semuanya.
- Scene lama tetap tanpa gesekan dan rotasi fisika (Friction 0, Freeze Rotation aktif) sampai diubah. Objek baru: Friction 0.5, boleh berputar.
- Collider tanpa Rigidbody yang digerakkan script melaporkan kontak barunya satu step fisika kemudian (1/60 detik).
- Dua objek yang sama-sama bertanda Static tidak lagi saling melaporkan tabrakan.
- `Raycast` dan `OverlapSphere` melihat posisi objek sejak awal frame; gerakan yang dibuat script lain di frame yang sama baru terlihat di frame berikutnya.
- `FindPath` masih memakai kotak tegak dan belum mengenal kapsul, mesh collider, atau kotak yang diputar (Fase 8).

### Perbaikan
- Ambient occlusion tidak lagi membuat garis horizontal di lantai datar.
- Membuat ulang sampel kini memperbarui skripnya di project; versi lama disimpan sebagai `.old`.
- Hot reload shader tidak lagi menghapus PSO yang mungkin masih dipakai GPU (bisa membuat driver crash).

### Performa
- Editor saat Play jauh lebih ringan: kode editor kini dikompilasi dengan optimasi, dan mesh statis tidak lagi menyalin palette tulang (benchmark 25 ms → 17 ms).

## [2.3.0] — 2026-10-31

### Fitur Baru
- **Export game sungguhan**: **File > Build & Export Game...** kini memakai runtime Release (folder `Runtime/` di paket engine), tanpa UI editor.
- **Script di-compile saat export**: konfigurasi Release yang teroptimasi. Kalau script gagal di-compile, export berhenti dengan error di Console.
- **Hanya menyalin yang perlu**: dari `Resources/` hanya file yang dipakai (ukuran contoh turun ke ±22 MB).

### Perbaikan
- Game hasil export kini membaca `ProjectSettings/input.json`, sebelumnya selalu memakai tombol default.
- Game hasil export di dalam folder project kini memuat `GameScripts.dll` miliknya sendiri.
- Folder export default kini `<Project>/Build`, bukan di dalam folder engine yang diganti saat update.

### Catatan
- Script yang menyusun path `Resources/...` saat runtime tidak terdeteksi exporter. Letakkan aset di `Assets/`.

---

## [2.2.0] — 2026-10-30

### Fitur Baru
- **Character Controller**: Fungsi `MoveCharacter(motion, stepHeight)` untuk pergerakan karakter yang halus tanpa menembus dinding (AABB anti-tunneling), dilengkapi pijakan undakan (step up) dan pergeseran dinding (wall slide).
- **Sistem Navigasi & A* Pathfinding**: Penentuan jalur otomatis `FindPath` dan `RebuildNavigation` berbasis grid dari collider objek berlabel Static, dengan penghalusan jalur garis lurus (line-of-sight smoothing).
- **State Machine AI**: Helper `StateMachine` di `ScriptTimers.h` untuk mempermudah logika Finite State Machine musuh/karakter.
- **Objek Persisten Antar-Scene**: Fungsi `KeepAcrossScenes()` untuk mempertahankan objek (seperti Player atau GameManager) saat berpindah scene dengan `LoadScene()`.
- **Hot-Reload Shader**: Perubahan pada shader `Object3d` HLSL dimuat ulang secara otomatis (≤0.5 detik) tanpa perlu me-restart editor.
- **Toon Shading**: Model pencahayaan kartun (*Reflection Model: 5: Toon*) dengan pembagian bayangan bergradasi tegas dan sorotan spekular tajam.
- **Mesh Outline**: Efek garis tepi (outline) per mesh renderer berbasis *inverted hull* (`outlineWidth` dan `outlineColor`).
- **Panduan Pengembang Lengkap**: Penambahan `GUIDE_JA.md` (panduan alur kerja untuk tim dalam bahasa Jepang) dan `SCRIPTING_GUIDE.md` (referensi lengkap API C++ scripting).

---

## [2.1.0] — 2026-10-29

### Fitur Baru
- **GameScripts Mandiri Per-Project**: Setiap project game memiliki folder `GameScripts` dan solution sendiri sehingga tidak lagi bercampur dengan repositori engine.
- **Template Project Bersih**: Opsi pembuatan project baru dengan struktur folder rapi, `.gitignore`, `.gitattributes`, dan integrasi inisialisasi Git repository.
- **Updater Engine Terintegrasi**: Fitur **Help > Install Engine Update...** serta drag & drop file zip engine langsung ke dalam editor untuk memperbarui instalasi engine secara otomatis.
- **Game Feel Toolkit**: Efek guncangan kamera `ShakeCamera(strength, duration)` dan penghentian waktu benturan `Hitstop(duration)`.
- **Sistem Timer Script**: Helper `Cooldown` dan `TimerQueue` (`After`, `Every`) berbasis waktu permainan.
- **Input Actions**: Pemetaan input aksi (`ProjectSettings/input.json`) dengan dialog konfigurasi di **Options > Input Actions** untuk keyboard, mouse, dan gamepad XInput.
- **Fixed Timestep Physics**: Pembaruan simulasi fisika dengan langkah tetap 60 Hz untuk konsistensi di berbagai framerate.
