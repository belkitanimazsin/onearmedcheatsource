<div align="center">

<h1>One-Armed Robber — Internal Cheat (GXD CHEATS v3.0)</h1>

<p>
  <strong>One-Armed Robber</strong> (<code>OAR-Win64-Shipping.exe</code>) için C++ ile geliştirilmiş,
  <strong>DirectX 11 (ImGui)</strong> arayüzüne ve <strong>UE4</strong> bellek/pattern tarama altyapısına sahip internal mod &amp; enjektör projesi.
</p>

<p>
  <img src="https://img.shields.io/badge/Target-One--Armed%20Robber%20(UE4%20x64)-blue?style=for-the-badge" alt="Target" />
  <img src="https://img.shields.io/badge/Renderer-DirectX%2011%20%2B%20ImGui-informational?style=for-the-badge" alt="Renderer" />
  <img src="https://img.shields.io/badge/Injection-LoadLibraryW%20%2B%20CreateRemoteThread-orange?style=for-the-badge" alt="Injection" />
  <img src="https://img.shields.io/badge/Platform-Windows%20x64-lightgrey?style=for-the-badge" alt="Platform" />
</p>

</div>

<hr />

<h2>📑 İçindekiler</h2>
<ul>
  <li><a href="#mimari-ve-inject-yontemi">Mimari ve Inject Yöntemi</a></li>
  <li><a href="#kontroller">Kontroller</a></li>
  <li><a href="#ozellikler">Özellikler</a></li>
  <li><a href="#proje-yapisi">Proje Yapısı</a></li>
  <li><a href="#derleme-ve-kullanim">Derleme ve Kullanım</a></li>
</ul>

<hr />

<h2 id="mimari-ve-inject-yontemi">💉 Mimari ve Inject Yöntemi</h2>

<table>
  <thead>
    <tr>
      <th>Katman</th>
      <th>Dosya</th>
      <th>Kullanılan Yöntem / Detay</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>DLL Enjektör</strong></td>
      <td><code>injector/main.cpp</code></td>
      <td>
        <ul>
          <li><code>CreateToolhelp32Snapshot</code> ile <code>OAR-Win64-Shipping.exe</code> sürecini otomatik bekler ve PID yakalar.</li>
          <li><code>OARInternal.dll</code> modülünün zaten enjekte edilip edilmediğini kontrol eder.</li>
          <li><code>EnumWindows</code> ile görünür oyun penceresinin ve <code>d3d11.dll</code> modülünün yüklenmesini bekler (ek olarak swapchain için 1500 ms gecikme).</li>
          <li><strong>Classic LoadLibraryW Injection:</strong> <code>OpenProcess</code> &rarr; <code>VirtualAllocEx</code> &rarr; <code>WriteProcessMemory</code> &rarr; <code>CreateRemoteThread(LoadLibraryW)</code> akışıyla <code>OARInternal.dll</code> yükler.</li>
        </ul>
      </td>
    </tr>
    <tr>
      <td><strong>D3D11 &amp; Input Hook</strong></td>
      <td><code>internal/d3d11_hook.cpp</code></td>
      <td>
        <ul>
          <li>Geçici bir dummy pencere (<code>OARDummyWnd</code>) ve <code>D3D11CreateDeviceAndSwapChain</code> üzerinden gerçek <code>IDXGISwapChain</code> VTable adresini çıkarır.</li>
          <li><code>VirtualProtect</code> ile VTable <strong>Present (index 8)</strong> ve <strong>ResizeBuffers (index 13)</strong> fonksiyonlarını hooklar.</li>
          <li><code>SetWindowLongPtrW(GWLP_WNDPROC)</code> ile oyun penceresinin <code>WndProc</code> döngüsünü yakalar; menü açıkken fare/klavye girdilerini oyuna geçirmez.</li>
        </ul>
      </td>
    </tr>
    <tr>
      <td><strong>UE4 Bellek &amp; Offsetler</strong></td>
      <td><code>internal/ue4.cpp</code><br /><code>internal/memory.cpp</code></td>
      <td>
        <ul>
          <li>AOB (Array of Bytes) pattern taraması ve <code>ResolveRip</code> ile <code>GWorld</code>, <code>FNamePool</code> ve <code>GObjects</code> adreslerini dinamik olarak çözer.</li>
          <li><code>ResolveDynamicOffsets()</code> ile sınıf/özellik offsetlerini çalışma zamanında alır.</li>
        </ul>
      </td>
    </tr>
    <tr>
      <td><strong>Arayüz (GUI)</strong></td>
      <td><code>internal/gxd_gui.hpp</code><br /><code>internal/esp.cpp</code></td>
      <td>
        <ul>
          <li><strong>GXD CHEATS v3.0</strong> özel Dear ImGui teması (Dark / Light tema + özelleştirilebilir Accent Color).</li>
        </ul>
      </td>
    </tr>
  </tbody>
</table>

<hr />

<h2 id="kontroller">⌨️ Kontroller</h2>

<table>
  <thead>
    <tr>
      <th>Tuş</th>
      <th>İşlev</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><kbd>INSERT</kbd></td>
      <td><strong>GXD Menüsünü</strong> açar / kapatır.</td>
    </tr>
    <tr>
      <td><kbd>END</kbd></td>
      <td>D3D11 &amp; WndProc hooklarını temizler ve <code>OARInternal.dll</code> modülünü oyundan güvenli şekilde kaldırır (Unload).</td>
    </tr>
  </tbody>
</table>

<hr />

<h2 id="ozellikler">🚀 Özellikler</h2>

<details open>
  <summary><strong>[A] Aimbot — Combat</strong></summary>
  <table>
    <thead>
      <tr>
        <th>Grup</th>
        <th>Özellik</th>
        <th>Açıklama / Değer Aralığı</th>
      </tr>
    </thead>
    <tbody>
      <tr>
        <td rowspan="7"><strong>Aimbot &amp; Silent</strong></td>
        <td><code>Enable Aimbot</code></td>
        <td>Hedef kilitleme sistemini aktif eder.</td>
      </tr>
      <tr>
        <td><code>Silent Aim</code></td>
        <td>Kamerayı çevirmeden mermileri hedefe yönlendirir.</td>
      </tr>
      <tr>
        <td><code>Autoshot</code></td>
        <td>Hedef yakalandığında otomatik ateş eder.</td>
      </tr>
      <tr>
        <td><code>Wall Shot</code></td>
        <td>Duvar arkasından noktasal hasar uygular (<code>Wall Damage</code>: 25 – 1000).</td>
      </tr>
      <tr>
        <td><code>Show FOV Circle</code></td>
        <td>Ekranda nişan alma dairesini gösterir.</td>
      </tr>
      <tr>
        <td><code>Aimbot FOV</code></td>
        <td>Nişan alma yarıçapı (20 – 600 px).</td>
      </tr>
      <tr>
        <td><code>Smoothness</code></td>
        <td>Nişan yumuşatma değeri (1.0 – 20.0).</td>
      </tr>
      <tr>
        <td rowspan="4"><strong>Target &amp; Anti-Aim</strong></td>
        <td><code>Target</code></td>
        <td><code>Guards / Police</code>, <code>Hostages / Civilians</code>, <code>All</code></td>
      </tr>
      <tr>
        <td><code>Bone</code></td>
        <td><code>Head</code>, <code>Chest</code></td>
      </tr>
      <tr>
        <td><code>Aim Key</code></td>
        <td><code>Left Alt</code>, <code>Left Shift</code>, <code>Mouse5 (Side)</code>, <code>Right Mouse (RMB)</code>, <code>Always On</code></td>
      </tr>
      <tr>
        <td><code>Anti-Aim</code></td>
        <td><code>Off</code>, <code>Spinbot</code> (<code>Spin Speed</code>: 180 – 2000 deg/s), <code>Manual AA</code> (<code>Yaw Offset</code>: -180 – 180 deg)</td>
      </tr>
    </tbody>
  </table>
</details>

<details open>
  <summary><strong>[V] ESP &amp; Chams — Visuals</strong></summary>
  <table>
    <thead>
      <tr>
        <th>Alt Sekme</th>
        <th>Grup</th>
        <th>Özellikler</th>
      </tr>
    </thead>
    <tbody>
      <tr>
        <td rowspan="2"><strong>Filters</strong></td>
        <td><code>Entities &amp; Security</code></td>
        <td>
          <code>Guards / Police / SWAT</code> &bull;
          <code>Hostages / Civilians</code> &bull;
          <code>Security Cameras</code> &bull;
          <code>Money / Gold / Loot</code>
        </td>
      </tr>
      <tr>
        <td><code>Developer</code></td>
        <td><code>Show Debug Class Names</code> (yakındaki aktörlerin UE4 sınıf adlarını gösterir)</td>
      </tr>
      <tr>
        <td rowspan="2"><strong>ESP Options</strong></td>
        <td><code>ESP Elements</code></td>
        <td>
          <code>2D Box</code> &bull;
          <code>Skeleton ESP</code> &bull;
          <code>HP Bar</code> &bull;
          <code>Weapon Name</code> &bull;
          <code>Distance</code> &bull;
          <code>Snaplines</code>
        </td>
      </tr>
      <tr>
        <td><code>Range</code></td>
        <td><code>Max Distance</code> (20 – 300 m)</td>
      </tr>
      <tr>
        <td rowspan="2"><strong>Chams &amp; Sky</strong></td>
        <td><code>Chams</code></td>
        <td>
          <code>Character CustomDepth</code> &bull;
          <code>Stencil ID</code> (1 – 10) &bull;
          <code>Weapon Chams</code> &bull;
          <code>Weapon RGB Chams</code>
        </td>
      </tr>
      <tr>
        <td><code>Skybox</code></td>
        <td>
          <code>Skybox Color</code> &bull;
          <code>Skybox RGB</code> &bull;
          <code>Sky Color</code> (RGB seçici)
        </td>
      </tr>
    </tbody>
  </table>
</details>

<details open>
  <summary><strong>[M] Money &amp; Loot — World, Movement &amp; Player</strong></summary>
  <table>
    <thead>
      <tr>
        <th>Grup</th>
        <th>Özellik</th>
        <th>Açıklama / Değer Aralığı</th>
      </tr>
    </thead>
    <tbody>
      <tr>
        <td rowspan="3"><strong>Get Money / Pull Loot</strong></td>
        <td><code>Drop Distance</code></td>
        <td>Çekilen ganimetlerin oyuncunun önüne bırakılacağı mesafe (80 – 300 u).</td>
      </tr>
      <tr>
        <td><code>Get Money (Pull Cash)</code></td>
        <td>Haritadaki nakit/para nesnelerini oyuncunun önüne çeker.</td>
      </tr>
      <tr>
        <td><code>Get All Loot</code></td>
        <td>Tüm ganimet (para, altın, loot) nesnelerini oyuncunun önüne çeker.</td>
      </tr>
      <tr>
        <td rowspan="9"><strong>Movement &amp; Player</strong></td>
        <td><code>Airbrake (Fly)</code></td>
        <td>Serbest uçuş modu (<code>Fly Speed</code>: 400 – 5000).</td>
      </tr>
      <tr>
        <td><code>Rage Bunny Hop</code></td>
        <td><kbd>Space</kbd> basılı tutulduğunda yüksek hızda bhop (<code>Bhop Speed</code>: 600 – 3500).</td>
      </tr>
      <tr>
        <td><code>Freecam</code></td>
        <td>Serbest kamera, <code>TP on Freecam Close</code> ve <code>Freecam Speed</code> (400 – 6000).</td>
      </tr>
      <tr>
        <td><code>FOV Changer</code></td>
        <td>Kamera görüş açısını değiştirir (<code>FOV</code>: 60 – 150).</td>
      </tr>
      <tr>
        <td><code>Third Person</code></td>
        <td>Üçüncü şahıs kamera görünümü.</td>
      </tr>
      <tr>
        <td><code>Disable Security</code></td>
        <td>Güvenlik sistemlerini devre dışı bırakır.</td>
      </tr>
      <tr>
        <td><code>Godmode</code></td>
        <td>Ölümsüzlük modu.</td>
      </tr>
      <tr>
        <td><code>Heal (Full HP)</code></td>
        <td>Tek tıkla canı tamamen doldurur.</td>
      </tr>
    </tbody>
  </table>
</details>

<details open>
  <summary><strong>[W] Weapons — Silah Modları &amp; Model Swapper</strong></summary>
  <table>
    <thead>
      <tr>
        <th>Grup</th>
        <th>Özellikler</th>
      </tr>
    </thead>
    <tbody>
      <tr>
        <td><strong>Weapon Mods</strong></td>
        <td>
          <code>Infinite Ammo</code> &bull;
          <code>No Recoil</code> &bull;
          <code>No Spread</code> &bull;
          <code>Full Auto</code> &bull;
          <code>Rapid Fire</code> (<code>Fire Delay</code>: 0.08 – 0.25 s) &bull;
          <code>Custom Damage</code> (<code>Damage</code>: 50 – 5000)
        </td>
      </tr>
      <tr>
        <td><strong>Model Swapper</strong></td>
        <td>
          <code>Scan Models</code> (yüklü silah mesh'lerini tarar ve elde tutulan silah özetini gösterir) &bull;
          <code>Apply Selected</code> (seçilen silah modelini uygular)
        </td>
      </tr>
    </tbody>
  </table>
</details>

<details open>
  <summary><strong>[S] Settings — Tema &amp; Config Sistemi</strong></summary>
  <ul>
    <li><strong>GXD Theme:</strong> <code>Dark Theme</code> (Koyu / Açık tema), <code>Show Watermark</code>, <code>Accent Color</code> (özel vurgu rengi).</li>
    <li><strong>Configs:</strong> <code>C:\OAR_Configs</code> dizini altında <code>.cfg</code> profilleri için <code>Save</code>, <code>Load</code>, <code>Del</code> ve <code>Ref</code> (yenile) desteği.</li>
  </ul>
</details>

<hr />

<h2 id="proje-yapisi">📁 Proje Yapısı</h2>

<pre><code>OneArmedSource/
├── build.bat                  # MSVC x64 + CMake Release derleme betiği
├── injector/
│   └── main.cpp               # LoadLibraryW + CreateRemoteThread enjektörü
└── internal/
    ├── dllmain.cpp            # DLL giriş noktası ve END tuşu ile güvenli unload
    ├── d3d11_hook.cpp / .hpp  # IDXGISwapChain Present/ResizeBuffers &amp; WndProc hook
    ├── esp.cpp / .hpp         # ESP, Aimbot, Menü sekme mantığı ve Config yönetimi
    ├── gxd_gui.hpp            # GXD CHEATS v3.0 ImGui tema ve bileşenleri
    ├── memory.cpp / .hpp      # AOB pattern tarama ve RIP-relative çözümleme
    ├── renderer.cpp / .hpp    # D3D11 çizim yardımcıları
    ├── ue4.cpp / .hpp         # UE4 GWorld/FNamePool/GObjects ve oyun içi modlar
    └── imgui/                 # Dear ImGui çekirdek &amp; DX11/Win32 backend dosyaları
</code></pre>

<hr />

<h2 id="derleme-ve-kullanim">🛠️ Derleme ve Kullanım</h2>

<ol>
  <li>
    <strong>Derleme:</strong> Visual Studio (MSVC x64) ve CMake kurulu ortamda kök dizindeki <code>build.bat</code> dosyasını çalıştırın:
    <pre><code>build.bat</code></pre>
    Başarılı derleme sonrası çıktılar <code>build\Release\OARInjector.exe</code> ve <code>build\Release\OARInternal.dll</code> olarak oluşur.
  </li>
  <li>
    <strong>Çalıştırma:</strong> <code>OARInjector.exe</code> ve <code>OARInternal.dll</code> dosyalarının aynı klasörde olduğundan emin olun ve <code>OARInjector.exe</code>'yi <strong>Yönetici olarak</strong> çalıştırın.
  </li>
  <li>
    <strong>Oyunu Başlatma:</strong> Steam üzerinden <strong>One-Armed Robber</strong>'ı başlatın. Enjektör oyunu, pencereyi ve <code>d3d11.dll</code> yüklemesini algılayıp DLL'i otomatik olarak enjekte edecektir.
  </li>
  <li>
    <strong>Menü:</strong> Oyun içinde <kbd>INSERT</kbd> ile menüyü açabilir, <kbd>END</kbd> ile hileyi güvenle kapatabilirsiniz.
  </li>
</ol>
