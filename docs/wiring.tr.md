# Bağlantılar

[English](wiring.md)

Aşağıdaki pinler örneklerde kullandıklarım. Boştaki herhangi bir pini
kullanabilirsin; yeter ki CubeMX'te ve `fota_config.h` içinde aynı pinleri
ayarla.

Bütün AT modülleri kutudan çıktığı haliyle 115200 8N1 konuşur. SIM800
otomatik baud kullanır ve duyduğu ilk `AT` komutuna kilitlenir. CubeMX'te
USART global kesmesini aç. Kütüphane veriyi kesme modunda bayt bayt
alıyor, DMA kullanmıyor.

## Hücresel

### SIMCom SIM800 / SIM800L / SIM800C / SIM900 (2G)

`FOTA_NET_SIM800`

| SIM800L modülü | STM32 (örnek) | Not |
|---|---|---|
| VCC | 4,0 V besleme | 3,4-4,4 V, gönderim sırasında 2 A tepe akım |
| GND | GND | beslemeye kısa ve kalın kablo |
| TXD | PA3 (USART2 RX) | 2,8 V seviye, STM32 girişi doğrudan okur |
| RXD | PA2 (USART2 TX) | bölücü üzerinden: 1 k seri, 5,6 k GND'ye (yaklaşık 2,8 V) |
| RST | PB1, open drain | isteğe bağlı, `FOTA_MODEM_RESET_*`, aktif seviye 0 |

SIM800L kartlarının sorun çıkardığı yer besleme. 3,3 V LDO ya da 5 V pin
kullanırsan modül ağa kaydolurken reset atar. 4,0 V'a ayarlı bir buck
dönüştürücü ya da Li-ion pil kullan. Modülün yanına 470-1000 uF düşük
ESR'li kondansatör koy.

Küçük kırmızı SIM800L kartında PWRKEY pini yok. Bu pin toprağa bağlı ve
modül enerji gelince açılıyor. PWRKEY pini olan SIM800C/SIM900
shield'larında pini bir NPN üzerinden sür ve
`FOTA_MODEM_PWRKEY_ACTIVE_LEVEL 1` olarak bırak. Kütüphane pine 1,2 s'lik
darbe veriyor.

2G birçok ülkede kapatıldı ya da kapatılıyor. Yeni bir tasarımda SIM800
seçmeden önce operatörüne sor.

### SIMCom SIM7600 / SIM7000 / A7600 / A7670 (LTE)

`FOTA_NET_SIM7600`

| Modül pini | STM32 (örnek) | Not |
|---|---|---|
| VBAT | 3,8 V besleme | 3,4-4,2 V, 2 A tepe akım |
| TXD | PA3 (USART2 RX) | çıplak modülde 1,8 V UART |
| RXD | PA2 (USART2 TX) | çıplak modülde 1,8 V UART |
| PWRKEY | PB0, NPN üzerinden | `FOTA_MODEM_PWRKEY_*`, 600 ms darbe |
| RESET | PB1, NPN üzerinden | isteğe bağlı |

Çıplak SIM7600 ve A76xx modüllerinin I/O seviyesi 1,8 V. 3,3 V'luk bir
STM32 ile arasına seviye dönüştürücü koy (TXS0102 ya da iki BSS138
katı). "SIM7600 4G HAT" tarzı kartların çoğunda bu dönüştürücü zaten var;
çıkarmadan önce şemaya bak.

### Quectel EC21 / EC25 / EG91 / EC200U / EC600 / EC800 / BG95 / BG96 / BG77

`FOTA_NET_QUECTEL`

| Modül pini | STM32 (örnek) | Not |
|---|---|---|
| VBAT_BB, VBAT_RF | 3,8 V besleme | 3,3-4,3 V, 2 A tepe akım |
| MAIN_TXD | PA10 (USART1 RX) | 1,8 V |
| MAIN_RXD | PA9 (USART1 TX) | 1,8 V |
| PWRKEY | PB0, NPN üzerinden | 750 ms darbe |
| RESET_N | PB1, NPN üzerinden | isteğe bağlı |

SIMCom için geçerli 1,8 V kuralı burada da geçerli. Bu modüllerde https
adresleri çalışıyor. TLS, QSSL komutlarıyla kuruluyor ve sertifika
kontrolü yapılmıyor; ayrıntısı çalışma mantığı dokümanının "Güvenlik"
bölümünde.

## Wi-Fi

### Espressif ESP-AT yazılımlı ESP32 / ESP32-C3 / ESP8266

`FOTA_NET_ESPAT`

| ESP pini | STM32 (örnek) | Not |
|---|---|---|
| 3V3 | 3,3 V | 500 mA verebilmeli, modülün yanına 100 uF |
| TX (ESP32: ESP-AT v2'de GPIO17, ESP-01: TX) | PA3 (USART2 RX) | 3,3 V, doğrudan |
| RX (ESP32: GPIO16, ESP-01: RX) | PA2 (USART2 TX) | 3,3 V, doğrudan |
| EN / CH_PD | PB8 | isteğe bağlı, kütüphane yüksekte tutar |
| RST | PB9 | isteğe bağlı, açılışta 50 ms düşük darbe |

ESP32'de ESP-AT, AT portunu USB/boot UART'ından ayırır. ESP-AT v2.x'te
ESP32-WROOM'un varsayılan AT UART'ı GPIO17 (TX) / GPIO16 (RX); boot
logları GPIO1/GPIO3'ten çıkar. Yüklediğin ESP-AT sürümünün pin listesine
bak. ESP-01 kartları tek UART'larını kullanır.

Kütüphanenin `AT+CIPRECVMODE` (pasif alma) komutuna ihtiyacı var. Bu
komut AT yazılımının 1.7 sürümünde geldi. Birçok ESP-01 kartı hâlâ daha
eski AT yazılımıyla geliyor; önce güncel bir ESP-AT sürümü yükle.
`AT+CIPRECVDATA` komutunun hem 1.x hem 2.x yanıt formatı destekleniyor.

## Ethernet

### WIZnet W5500

`FOTA_NET_W5500`

| W5500 modülü | STM32 (örnek) | Not |
|---|---|---|
| 3V3 | 3,3 V | yaklaşık 130 mA |
| SCLK | PB13 (SPI2 SCK) | |
| MISO | PB14 (SPI2 MISO) | |
| MOSI | PB15 (SPI2 MOSI) | |
| SCSn | PB12, GPIO çıkış | `FOTA_W5500_CS_*`, başlangıç seviyesi yüksek |
| RSTn | PB10, GPIO çıkış | isteğe bağlı, `FOTA_W5500_RST_*` |
| INTn | kullanılmıyor | |

CubeMX ayarları:
- SPI full-duplex master, 8 bit
- CPOL low, CPHA 1 edge (mod 0), MSB first
- kısa kablolarla 20 MHz civarına kadar

Sürücünün kendi DHCP ve DNS istemcisi var; WIZnet ioLibrary gerekmiyor.
Sabit IP için `FOTA_W5500_DHCP 0` yap.

## Harici flash

### W25Qxx ve uyumlu SPI NOR

Şu üç komutu destekleyen her çip çalışır:
- JEDEC kimliği için `9F`
- 4 KB sektör silme için `20`
- 256 baytlık sayfa yazma için `02`

Bu çiplerden bazıları: W25Q16/32/64/128/256/512, GD25Q, MX25L, IS25LP,
BY25Q. 16 MB'ın üstündeki çipler 4 baytlık adres komutlarıyla sürülür.

| W25Q pini | STM32 (örnek) | Not |
|---|---|---|
| VCC | 3,3 V | |
| CLK | PA5 (SPI1 SCK) | |
| DO (IO1) | PA6 (SPI1 MISO) | |
| DI (IO0) | PA7 (SPI1 MOSI) | |
| /CS | PA4, GPIO çıkış | `FOTA_W25Q_CS_*`, başlangıç seviyesi yüksek |
| /WP (IO2) | 3,3 V | |
| /HOLD (IO3) | 3,3 V | |

CubeMX'te SPI mod 0, 8 bit, MSB first olmalı. 20 MHz'in altında başla,
çalıştıktan sonra hızı artır. W25Q ve W5500 ayrı CS pinleriyle aynı SPI
hattını paylaşabilir. Bunun için `FOTA_W25Q_SPI` ve `FOTA_W5500_SPI`
ayarlarına aynı handle'ı ver.

## Kütüphaneyi suçlamadan önce

Bir modül cevap vermediğinde ilk baktığım şeyler bunlar:

- Modül ağa kaydolurken beslemesini ölç. 3,4 V'un altına inen bir düşüş
  çoğu hücresel modülü resetler.
- TX/RX'i bir kez yer değiştir. Sonra iki hatta da lojik analizörle bak.
- `AT` komutunu önce bir USB-UART dönüştürücüden gönder. Modül orada
  cevap vermiyorsa STM32'ye de vermez.
- `#define FOTA_LOG(...) printf(__VA_ARGS__)` tanımlarsan bağlantı
  kurulumunun ve indirmenin her adımını görürsün.
