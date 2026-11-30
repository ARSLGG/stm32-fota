# stm32-fota

[English](README.md)

STM32 için bootloader ve uzaktan güncelleme (FOTA) kütüphanesi. Sahaya
kurulmuş bir kartın yeni yazılımı GSM/LTE, Wi-Fi ya da Ethernet
üzerinden alabilmesi için yazdım. Böylece kimsenin elinde programlayıcıyla
kartın başına gitmesi gerekmiyor. ST HAL üzerinde düz C99 ile yazıldı.
Bütün ayarlar tek bir başlık dosyasında duruyor; RTOS ya da TCP/IP yığını
gerekmiyor.

- Uygulama çalışmaya devam ederken imaj HTTP Range istekleriyle iniyor.
- Bağlantı koparsa ya da elektrik giderse kaldığı yerden devam ediyor.
  Bu hem indirme hem kurulum için geçerli.
- İndirme alanı dahili flash'ta ya da harici SPI NOR çipte olabilir
  (W25Qxx ve uyumluları, 512 Mbit'e kadar).
- İsteğe bağlı bir yedek alanı var. Yeni yazılım kendini hiç onaylamazsa
  bootloader eskisini geri koyuyor.
- İmajlar HMAC-SHA256 ile imzalanıyor. Kart kimliği ve sürüm, flash'a
  tek bayt yazılmadan önce kontrol ediliyor.

| Bağlantı | Modüller | Sürücü |
|---|---|---|
| 2G | SIMCom SIM800, SIM800L, SIM800C, SIM900 | `FOTA_NET_SIM800` |
| LTE | SIMCom SIM7600, SIM7000, A7600, A7670 | `FOTA_NET_SIM7600` |
| LTE, LTE-M, NB-IoT | Quectel EC21, EC25, EG91, EC200U, EC600, EC800, BG95, BG96, BG77 | `FOTA_NET_QUECTEL` |
| Wi-Fi | Espressif ESP-AT yazılımlı ESP32, ESP32-C3, ESP8266 | `FOTA_NET_ESPAT` |
| Ethernet | WIZnet W5500 (kendi DHCP ve DNS istemcisiyle) | `FOTA_NET_W5500` |
| diğerleri | kendi `send` / `recv` fonksiyonların (LwIP, başka bir modem) | `FOTA_NET_NONE` |

STM32 aileleri: F0, F1, F2, F3, F4, F7, G0, G4, H7, L0, L1, L4, WB.

## Durum

Sürüm 1.0.0. `tests/` klasöründe güncelleme yolunun tamamını çalıştıran
otomatik bir test takımı var:

- SIM800, SIM7600, Quectel ve ESP-AT sürücüleri ve iki alan türü (dahili
  flash ve W25Q)
- indirme ve kurulum sırasında elektrik kesintisi, kopan bağlantılar
- yanlış anahtar, başka karta ait imaj, geri alma

STM32CubeIDE örnek projeleri GNU Arm derleyicisiyle uyarısız derleniyor.
Hata bildirimlerine ve katkılara açığım.

## Parçalar nasıl birleşiyor

![Sistem genel görünümü](docs/img/system.tr.svg)

İndirmeyi uygulama yapıyor, kurulumu bootloader. Bootloader'ın ihtiyaç
duyduğu her şey (imaj kontrolü, boot kaydı, depolama, HAL portu) ortak
kod; ağ kısmı sadece uygulamaya derleniyor.

![Yazılım katmanları](docs/img/layers.tr.svg)

İmaj formatını ve her hata türünde ne olduğunu
[docs/how-it-works.tr.md](docs/how-it-works.tr.md) içinde anlattım.

## Örnekler

`examples/cubeide/` klasöründe hazır STM32CubeIDE projeleri var; her kart
için bir bootloader ve bir uygulama:

- STM32F407VG, SIM7600 ve W25Q ile
- STM32F411 "Black Pill", W5500 ile

Projeleri içe aktar, ikisini de yükle ve ilk güncellemeyi gönder. Adımlar
[examples/cubeide/README.tr.md](examples/cubeide/README.tr.md) içinde.

`examples/f103rc-esp-at` ve `examples/g474-quectel-w25q` klasörlerinde
diğer aileler için ayar dosyaları var.

## Hızlı başlangıç

1. `fota/fota_config_template.h` dosyasını projene `fota_config.h`
   adıyla kopyala ve doldur. Her şey bu tek dosyaya giriyor:
   - flash yerleşimi
   - modül ve pinler
   - APN ya da Wi-Fi bilgileri
   - güncelleme adresi ve anahtar

   Yaygın işlemciler için hazır yerleşimler
   [docs/memory-layout.tr.md](docs/memory-layout.tr.md) içinde. Her
   modülün pin tablosu [docs/wiring.tr.md](docs/wiring.tr.md) içinde.

2. Bir bootloader projesi oluştur. Gerekenler:
   - aynı MCU için bir CubeMX projesi
   - `fota/` klasörü
   - `-DFOTA_BOOTLOADER`
   - flash başlangıcı `FOTA_BOOT_ADDR`

   Sonra `main()` içinde:

   ```c
   HAL_Init();
   MX_GPIO_Init();
   MX_SPI1_Init();     /* sadece bir alan W25Q üzerindeyse */
   fota_boot();
   ```

3. Uygulamanda:
   - `fota/` ve `fota/net/` klasörlerini ekle
   - flash başlangıcını `FOTA_APP_ADDR` yap
   - `VECT_TAB_OFFSET` değerini ayarla (bkz.
     [docs/porting.tr.md](docs/porting.tr.md))

   Sonra:

   ```c
   #include "fota.h"

   int main(void)
   {
       /* CubeMX init ... */
       fota_init();
       if (fota_is_trial() && my_selftest_passed())
           fota_confirm();

       for (;;) {
           /* ... */
           if (time_to_check_for_updates()) {
               int r = fota_update(FOTA_UPDATE_URL, NULL);   /* güncelleme indiyse reset atar */
               if (r < 0)
                   printf("update: %s\r\n", fota_strerror(r));
           }
       }
   }
   ```

4. İmajı oluştur ve sunucuya koy. Anahtar, `FOTA_HMAC_KEY` içine
   yazdığın rastgele metin. Bir tane üretmek için:
   `python3 -c "import secrets; print(secrets.token_hex(32))"`.
   `fota_pack.py --config` anahtarı aynı dosyadan okuyor; böylece cihaz
   ve imaj farklı anahtar kullanamıyor. `fota_server.py` sadece masa
   başı denemeler için:

   ```
   python3 tools/fota_pack.py build/app.bin --config fota_config.h -o latest.fota
   python3 tools/fota_server.py --dir . --port 8080
   ```

   Gerçek sunucuda `latest.fota` dosyasını `FOTA_UPDATE_URL` içindeki
   yola yükle. Bundan sonra yeni bir sürüm çıkarmak dört adım:
   1. `FOTA_FW_VERSION` değerini artır
   2. derle
   3. paketle
   4. yükle

   Cihazların ne zaman kontrol ettiği ve sonucun nasıl okunacağı dahil
   bütün süreç [docs/updating.tr.md](docs/updating.tr.md) içinde.

## API

| Fonksiyon | |
|---|---|
| `fota_init()` | boot kaydını yükler; açılışta bir kez çağır |
| `fota_check(url, &info)` | başlığı çeker; `FOTA_UPDATE_AVAILABLE`, `FOTA_UP_TO_DATE` ya da hata döner |
| `fota_download(url, progress)` | indirir ve doğrular; yarım kalmış indirmeyi sürdürür |
| `fota_install()` | indirmeyi hazır olarak işaretler ve bootloader'a reset atar |
| `fota_update(url, progress)` | kontrol, indirme ve kurulum tek çağrıda |
| `fota_confirm()` | çalışan yazılım sağlam, deneme süresini bitirir |
| `fota_is_trial()` | yeni yazılım henüz onaylanmadıysa 1 |
| `fota_status()` / `fota_clear_status()` | `FOTA_STATUS_UPDATED`, `_ROLLED_BACK`, `_UNCONFIRMED` |
| `fota_running_version()` | çalışan derlemenin `FOTA_FW_VERSION` değeri |
| `fota_strerror(err)` | hata kodunun metni |
| `fota_boot()` | bootloader giriş noktası |

Bütün fonksiyonlar işleri bitene kadar bekler. `FOTA_OK` (0) ya da
pozitif bir değer başarı, negatif bir `FOTA_E_*` kodu hata demek.

## Ayarlar

Şu ayarlar zorunlu:

- `FOTA_HW_ID`, `FOTA_FW_VERSION`
- yerleşim: `FOTA_BOOT_*`, `FOTA_META_*`, `FOTA_APP_*`, `FOTA_RAM_*`,
  `FOTA_DL_*`
- seçtiğin modülün ayarları

Geri kalan her şeyin `fota/fota_defs.h` içinde bir varsayılanı var:

| Ayar | Varsayılan | |
|---|---|---|
| `FOTA_DL_STORAGE` | `FOTA_STORAGE_INTERNAL` | ya da `FOTA_STORAGE_W25Q` |
| `FOTA_BAK_SIZE` | 0 | yedek alanı, 0 = geri alma yok |
| `FOTA_W25Q_SIZE` | 0 | 0 = JEDEC kimliğinden okunur |
| `FOTA_HMAC_KEY` | tanımsız | tanımla; tanımsızsa imzasız imajlar da kabul edilir |
| `FOTA_MAX_TRIAL_BOOTS` | 3 | geri almadan önce izin verilen açılış sayısı |
| `FOTA_BOOT_IWDG` | 0 | uygulamaya geçmeden watchdog'u başlat |
| `FOTA_IWDG_TIMEOUT_MS` | 10000 | |
| `FOTA_BOOT_VERIFY_APP` | 0 | her açılışta uygulamanın CRC kontrolü |
| `FOTA_ALLOW_DOWNGRADE` | 0 | çalışandan farklı her sürümü kabul et |
| `FOTA_SAVE_STEP` | 16 KB | indirme ilerlemesinin kaydedilme aralığı |
| `FOTA_NET_RETRIES` | 5 | indirme başına yeniden bağlanma sayısı |
| `FOTA_HTTP_TIMEOUT_MS` | 30000 | bu süre veri gelmezse bağlantı kopmuş sayılır |
| `FOTA_AT_RX_SIZE` | 2048 | UART alma tamponu, ikinin kuvveti |
| `FOTA_UART_CALLBACKS` | 1 | HAL UART callback'lerini kendin tanımlıyorsan 0 |
| `FOTA_LOG(...)` | boş | örneğin `printf(__VA_ARGS__)` |

## Kaynak kullanımı

GCC 14 ile Cortex-M4 için `-Os` ile ölçtüm. Kod sütunu, linker
kullanılmayan fonksiyonları atmadan önceki üst sınır.

| Derleme | Kod | RAM |
|---|---|---|
| kütüphane, SIM7600 + W25Q | 13,7 KB | 4,7 KB (2 KB'ı UART tamponu) |
| kütüphane, W5500 | 12,8 KB | 3,4 KB |
| kütüphanenin bootloader kısmı | 5,7 KB | 0,5 KB |
| bootloader'ın tamamı, F407 örneği, HAL dahil | 12,0 KB | 2,1 KB |
| bootloader'ın tamamı, F411 örneği, HAL dahil | 8,7 KB | 2,0 KB |

Bootloader'ın RAM değerlerine linker script'inin ayırdığı 1,5 KB stack
ve heap dahil. İndirme sırasında çağıran görev 2-3 KB stack istiyor.

## Testler

```
cd tests
make            # bütün varyantları derler ve çalıştırır
make VERBOSE=1  # kütüphane loglarıyla
```

Bir C derleyicisi ve Python 3 yeterli; Linux ve macOS'ta çalışıyor.
Testlerin kapsadıkları:

- CRC-32, SHA-256 ve HMAC-SHA256, yayımlanmış test vektörleriyle
- boot kaydı: her yazmada elektrik kesintisi; en yeni geçerli kaydın
  seçilmesi
- her sürücü üzerinden (SIM800, SIM7600, Quectel, iki yanıt formatıyla
  ESP-AT) ve düz soketlerle tam güncelleme; indirme alanı hem dahili
  flash'ta hem W25Q'da
- yanlış anahtar, başka karta ait imaj, bozuk imaj, sunucuda olmayan
  dosya
- indirme ve kurulum boyunca dağılmış on iki noktada, ayrıca boot kaydı
  yazılırken birkaç yazmada bir elektrik kesintisi; her seferinde yeni
  bir açılış işi tamamlamak zorunda
- her 30 KB'ta bağlantıyı koparan bir sunucu
- kendini hiç onaylamayan bir yazılımın geri alınması
- bootloader (`-DFOTA_BOOTLOADER`) ve W5500 sürücüsünün
  `-Wall -Wextra -Werror` ile uyarısız derlenmesi

## Depo düzeni

```
fota/              kütüphane
  fota_config_template.h
  net/             AT motoru ve modül sürücüleri
  port/            STM32 HAL flash sürücüsü ve port
bootloader/        bootloader projesi için main.c
examples/cubeide/  STM32CubeIDE projeleri: F407 + SIM7600 + W25Q, F411 + W5500
examples/          F103 + ESP-AT ve G474 + Quectel + W25Q ayarları
tools/             fota_pack.py, fota_server.py
tests/             otomatik test takımı
docs/              rehberler, şemalar ve PDF kılavuz (İngilizce ve Türkçe)
```

## Lisans

MIT, bkz. [LICENSE](LICENSE).

Muharrem Arslan
