# Proje kurulumu

[English](porting.md)

Aynı kart için bootloader'ı ve uygulamayı iki ayrı CubeMX / STM32CubeIDE
projesi olarak tutuyorum. Bootloader bir kez yüklenir, güncellenen
uygulamadır. İki proje de `fota/` klasörünü ve aynı `fota_config.h`
dosyasını kullanır.

## 1. Yerleşimi seç

`fota/fota_config_template.h` dosyasını iki projenin de erişebileceği bir
klasöre kopyala ve adını `fota_config.h` yap. Önce yerleşimi doldur. Hazır
yerleşimler [memory-layout.tr.md](memory-layout.tr.md) içinde.

## 2. Bootloader projesi

1. MCU'n için yeni bir CubeMX projesi aç. Sadece şunları etkinleştir:
   - her zamanki gibi SYS debug (SWD)
   - W25Q çipinin SPI'ı ve CS GPIO'su; sadece bir alan W25Q üzerindeyse
   - `FOTA_LOG` çıktısı istersen bir UART

   Başka bir şey açma. Saat ayarı reset varsayılanında (HSI) kalabilir.
2. `fota/` ve `fota/port/` kaynaklarını derlemeye ekle. STM32CubeIDE'de
   klasörü projeye sürükle, sonra *Properties > C/C++ General > Paths
   and Symbols* ekranını aç:
   - Includes: `fota` klasörü ve `fota_config.h` dosyasının olduğu klasör
   - Symbols: `FOTA_BOOTLOADER`
3. Linker script'inde (`STM32xxxx_FLASH.ld`) `FLASH` bölgesini
   `FOTA_BOOT_ADDR` / `FOTA_BOOT_SIZE` yap.
4. `main.c` içinde, çevre birimlerinin init'inden sonra `fota_boot()`
   çağır. Örnek: `bootloader/boot_main.c`.
5. `-Os` ile derle. `arm-none-eabi-size` çıktısındaki boyutun
   `FOTA_BOOT_SIZE` içine sığdığını kontrol et.
6. Debugger ya da STM32CubeProgrammer ile bir kez yükle.

`FOTA_BOOTLOADER` tanımlıyken güncelleyici, HTTP istemcisi ve ağ
sürücüleri boş dosya olarak derlenir. Bu sayede bootloader, modem
kullanan bir uygulamayla aynı ayar dosyasını paylaşabilir.

## 3. Uygulama projesi

1. Normal CubeMX projen. Buna ağ modülünün UART'ını ya da SPI'ını ve
   [wiring.tr.md](wiring.tr.md) içindeki kontrol pinlerini ekle. UART
   modüllerinde USART global kesmesini aç.
2. `fota/`, `fota/port/` ve `fota/net/` klasörlerini derlemeye ekle.
   Include yolları bootloader'dakiyle aynı olsun; `FOTA_BOOTLOADER`
   sembolünü bu projede tanımlama.
3. Linker script'inde `FLASH` bölgesini `FOTA_APP_ADDR` / `FOTA_APP_SIZE`
   yap.
4. Vektör tablosu ofseti. Bootloader atlamadan önce `SCB->VTOR` değerini
   ayarlıyor, ama bazı HAL sürümlerinde `SystemInit()` bu değeri yeniden
   yazıyor. `Core/Src/system_stm32xxxx.c` dosyasını aç ve aynı değeri
   ver:

   ```c
   #define USER_VECT_TAB_ADDRESS
   #define VECT_TAB_OFFSET  0x00010000U   /* FOTA_APP_ADDR - 0x08000000 */
   ```

   Eski F1/F4 HAL dosyalarında `USER_VECT_TAB_ADDRESS` yok; sadece
   `VECT_TAB_OFFSET` değerini ayarla. `FOTA_APP_ADDR`, vektör tablosu
   boyutunun ikinin kuvvetine yuvarlanmış haline hizalı olmalı: çoğu
   parçada 0x200, H7'de 0x400, L0'da 0x100. 2 KB'lık sayfalar ve bütün
   sektörler zaten hizalı. L0 ve L1'de 256 baytlık bir sınırda başlayan
   adres seç.
5. Açılışta bir kez `fota_init()` çağır. Yeni yazılım çalıştığını
   gösterince bir kez `fota_confirm()` çağır. Güncelleme kontrol etmek
   istediğin her an `fota_update()` çağır. Örnek:
   `examples/app_example.c`.
6. Derle, sonra güncelleme imajını üret:

   ```
   arm-none-eabi-objcopy -O binary app.elf app.bin   # CubeIDE: Properties > C/C++ Build > Settings > MCU Post build outputs > Convert to binary
   python3 tools/fota_pack.py app.bin --config fota_config.h
   ```

   `fota_pack.py` sürümü, kart kimliğini ve yükleme adresini, `fota.c`
   dosyasının binary içine koyduğu `fota_app_info` bloğundan okur.

İlk uygulamayı diğer her derleme gibi debugger ile yükleyebilirsin.
Bootloader'ın bunun için bir başlığa ihtiyacı yok; stack pointer'ı ve
reset vektörünü kontrol edip atlar.

`FOTA_BOOT_VERIFY_APP 1` her açılışta uygulamanın CRC kontrolünü ekler.
Karşılaştırdığı CRC, uzaktan kurduğu son imajdan gelir. Bu yüzden ondan
sonra IDE'den yüklenen bir derleme kontrolden geçemez. Bu ayarı üretimde
aç, geliştirme sırasında kapalı tut.

## UART callback'leri

Kütüphane `HAL_UART_RxCpltCallback` ve `HAL_UART_ErrorCallback`
fonksiyonlarını kendisi tanımlıyor. Kodunda bunlar zaten varsa
`FOTA_UART_CALLBACKS 0` yap ve çağrıları kütüphaneye aktar:

```c
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    fota_uart_rx_cplt(huart);
    /* kendi işlemlerin */
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    fota_uart_error(huart);
}
```

## RTOS

Bütün çağrılar işleri bitene kadar bekler ve tek bir görevden çağrılmayı
bekler. O göreve 2-3 KB stack ver. İki port fonksiyonu weak tanımlı; boşta
dönmek yerine CPU'yu diğer görevlere bırakabilmeleri için ezebilirsin:

- `fota_port_idle()` her bekleme döngüsünde çalışır (varsayılan: hiçbir
  şey yapmaz)
- `fota_port_delay(ms)` güç darbeleri ve tekrar denemeleri arasındaki
  beklemeler için kullanılır, tek seferde en fazla 3 s (varsayılan:
  boşta dönerek bekleyen `HAL_Delay`)

```c
void fota_port_idle(void)
{
    osDelay(1);
}

void fota_port_delay(uint32_t ms)
{
    osDelay(ms);
}
```

## Watchdog

`FOTA_BOOT_IWDG 1` olunca bootloader, atlamadan hemen önce IWDG'yi
`FOTA_IWDG_TIMEOUT_MS` süresiyle başlatır. IWDG bir kez başladı mı
durdurulamaz. Bu yüzden uygulama onu indirme sırasında da beslemeli:

- `fota_port_idle()` içinde
- `fota_port_delay()` içinde (uzun beklemeleri parçalara böl)
- ilerleme callback'inde

Böylece takılan bir yazılım reset atar, başarısız deneme açılışı
sayılır ve geri alınır.

Süre 32 kHz'lik LSI için hesaplanıyor (`FOTA_LSI_HZ`). F1'de ve bazı L
parçalarında LSI 37-40 kHz çalışır. Sürenin tam olması gerekiyorsa
`FOTA_LSI_HZ` değerini ayarla.

## Cortex-M0 (STM32F0)

Cortex-M0'da `VTOR` yok. Uygulama, vektör tablosunu SRAM'in başına
kopyalar ve SRAM'i 0 adresine eşler:

1. Uygulamanın linker script'inde RAM'i 192 bayt (48 vektör) yukarı
   kaydır:

   ```
   RAM (xrw) : ORIGIN = 0x200000C0, LENGTH = 32K - 0xC0
   ```

2. `main()` içinde, `HAL_Init()` öncesinde ilk iş olarak:

   ```c
   uint32_t *dst = (uint32_t *)0x20000000u;
   const uint32_t *src = (const uint32_t *)FOTA_APP_ADDR;
   for (int i = 0; i < 48; i++)
       dst[i] = src[i];
   __HAL_RCC_SYSCFG_CLK_ENABLE();
   __HAL_SYSCFG_REMAPMEMORY_SRAM();
   ```

G0 ve L0, `VTOR`'u olan Cortex-M0+ çekirdekli; bunların hiçbirine gerek
yok.

## Kendi bağlantı katmanın

`FOTA_NET_NONE` hiçbir sürücü derlemez ve bağlantıyı senin sağlamana izin
verir. Örneğin dahili Ethernet'i olan bir parçada LwIP soketleri
üzerinden:

```c
#include "net/fota_net.h"

static int  my_up(void) { return FOTA_OK; }        /* bağlantı zaten açık */
static int  my_open(const char *host, uint16_t port, int tls) { ... }
static int  my_send(const uint8_t *d, uint32_t n) { ... }
static int  my_recv(uint8_t *b, uint32_t max, uint32_t timeout_ms) { ... }
static void my_close(void) { ... }
static void my_down(void) { }

static const fota_net_t my_net = { "lwip", my_up, my_open, my_send, my_recv, my_close, my_down };

const fota_net_t *fota_net(void)
{
    return &my_net;
}
```

`recv` okunan bayt sayısını döner. `timeout_ms` içinde hiçbir şey
gelmezse 0, karşı taraf bağlantıyı kapattıysa negatif bir değer döner.
`tests/sim.c` içinde POSIX soketleri üzerine bu şekilde yazılmış bir
örnek var.

## Diğer aileler ve diğer derleyiciler

Dahili flash sürücüsü (`fota/port/fota_flash_stm32.c`) HAL üzerinden F0,
F1, F2, F3, F4, F7, G0, G4, H7, L0, L1, L4 ve WB ailelerini kapsıyor.
Başka bir aile için oraya dört fonksiyon eklemek gerekiyor:

- bir adresin silme birimi
- tek birimi silme
- `PROG_SIZE` baytlık tek birimi yazma
- boş flash'ın değeri

Kod C99. GCC'nin `weak` ve `used` özniteliklerini kullanıyor; bunları
GCC, Clang ve Arm Compiler 6 tanıyor. IAR ve Arm Compiler 5'li Keil ile
test edilmedi.
