# STM32CubeIDE örnekleri

[English](README.md)

İki hazır kart, her birinde iki proje var: bir bootloader ve bir uygulama.
İki proje aynı klasördeki `fota_config.h` dosyasını kullanıyor;
kütüphaneyi deponun kökündeki `fota/` klasöründen bağlantı olarak alıyor.
HAL sürücüleri projelerin içinde, ek bir indirme gerekmiyor.

| Klasör | Kart | Bağlantı | İndirme alanı | Yedek |
|---|---|---|---|---|
| `f407-sim7600-w25q` | STM32F407VG (Discovery ya da benzeri) | SIM7600 LTE, USART2 | W25Q, 1 MB | W25Q, 1 MB |
| `f411-w5500` | STM32F411CEU6 "Black Pill" | W5500 Ethernet, SPI2, DHCP | dahili flash, 256 KB | yok |

Pin bağlantıları her klasördeki `fota_config.h` dosyasının başında ve
[docs/wiring.tr.md](../../docs/wiring.tr.md) içinde. Uygulamalar logları
USART1 üzerinden (PA9, 115200 8N1) basıyor.

## Projeleri açmak

1. STM32CubeIDE: *File > Import > General > Existing Projects into
   Workspace*.
2. *Select root directory* olarak bu klasörü (`examples/cubeide`) seç.
   Dört proje listelenir.
3. **"Copy projects into workspace" kutusunu boş bırak.** Projeler
   kütüphaneye göreli yolla bağlı; kopyalanırlarsa `fota/` klasörünü
   bulamazlar.
4. *Finish*.

## IDE olmadan derlemek

`./build.sh`, PATH'teki `arm-none-eabi-gcc` ile dört projeyi derler ve
uygulamaları `.fota` dosyasına paketler. Çıktılar her projenin içindeki
`cli-build/` klasörüne gider.

## İlk yükleme

1. `fota_config.h` içinde kendi ayarlarını yap:
   - `FOTA_UPDATE_URL`
   - `FOTA_HMAC_KEY` (örnekteki demo anahtarı değiştir)
   - SIM7600 için `FOTA_MODEM_APN`
2. Bootloader projesini derle ve yükle (`f407_boot` ya da `f411_boot`).
3. Uygulama projesini derle ve yükle (`f407_app` ya da `f411_app`). Debug
   ayarıyla *Run* demek yeterli. Bootloader açılışta uygulamaya geçer.
4. USART1'de şu satırı görmelisin: `f407_app 1.0.0`. Hemen ardından ilk
   güncelleme kontrolü yapılır.

## Güncelleme göndermek

1. `fota_config.h` içinde `FOTA_FW_VERSION` değerini artır, örneğin
   `FOTA_VERSION(1, 1, 0)`.
2. Uygulama projesini derle. Derleme sonunda `Debug/` klasöründe şu
   dosyalar oluşur:
   - `f407_app.bin`
   - imzalı güncelleme dosyası `f407_app.fota`

   Bu adım için bilgisayarda `python3` olmalı; Windows'ta derleme
   sonrası adımdaki `python3` yazısını `python` yap. Ayarı şurada:
   *Properties > C/C++ Build > Settings > Build Steps*.
3. `.fota` dosyasını `FOTA_UPDATE_URL` adresine yükle. Masada denemek
   için:

   ```
   python3 tools/fota_server.py --dir examples/cubeide/f411-w5500/f411_app/Debug --port 8080
   ```

4. Kart bir sonraki kontrolde (açılışta ya da saatte bir) yeni sürümü
   indirir, reset atar ve `f407_app 1.1.0` yazarak açılır.

Bütün süreç ve hata kodları [docs/updating.tr.md](../../docs/updating.tr.md)
içinde.

## Notlar

- **Bootloader derlemesi.** Bootloader projelerinde `FOTA_BOOTLOADER`
  sembolü tanımlı ve iki derleme ayarında da (Debug ve Release) `-Os`
  kullanılıyor. Boyutlar 16 KB'lık alana rahat sığıyor: F407'de yaklaşık
  12 KB, F411'de yaklaşık 9 KB.
- **Saat.** Uygulamalar dahili HSI osilatöründen PLL ile çalışıyor (F407
  168 MHz, F411 100 MHz). Bu yüzden kristali farklı kartlarda da açılır.
  USB kullanacaksan HSE'ye geç.
- **Vektör tablosu.** Uygulamaların `system_stm32f4xx.c` dosyasında
  `USER_VECT_TAB_ADDRESS` açık ve `VECT_TAB_OFFSET` 0x10000. Linker
  script'leri de `FLASH` bölgesini `FOTA_APP_ADDR` adresinden başlatıyor.
- **Watchdog.** `f411_app`'te watchdog açık (`FOTA_BOOT_IWDG 1`). Uygulama
  IWDG'yi ana döngüde, `fota_port_idle()`, `fota_port_delay()` ve
  ilerleme callback'inde besliyor.
- **Kodu yeniden üretmek.** .ioc dosyasını açıp *Generate Code* dersen
  kullanıcı kodu korunur. Linker script'indeki `FLASH` satırını ve
  `system_stm32f4xx.c` ayarını bir kez kontrol et.
