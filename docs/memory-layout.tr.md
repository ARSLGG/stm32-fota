# Bellek yerleşimi

[English](memory-layout.md)

![Bellek haritası](img/memory.tr.svg)

Dahili flash'ı dört bölgeye ayırıyorum. Bunlara ek olarak bir indirme
alanı ve isteğe bağlı bir yedek alanı var; ikisi de dahili flash'ta ya da
bir W25Q çipinde olabilir.

```
 FOTA_BOOT_ADDR    bootloader
 FOTA_META_A_ADDR  boot kaydı, A alanı
 FOTA_META_B_ADDR  boot kaydı, B alanı
 FOTA_APP_ADDR     uygulama (önce vektör tablosu)
 FOTA_DL_ADDR      indirme alanı: 128 baytlık başlık + yeni yazılım
 FOTA_BAK_ADDR     yedek alanı: önceki yazılımın kopyası (isteğe bağlı)
```

`fota_init()` ve `fota_boot()` şu kuralların hepsini çalışma anında
kontrol ediyor:

- Her bölge, bulunduğu belleğin silme biriminin sınırında başlar ve
  biter. Bu birim dahili flash'ta sayfa ya da sektör, W25Q'da 4 KB.
- Aynı bellekteki bölgeler üst üste binmez.
- Bütün uygulama bölgesini dolduran bir imaj gönderebilmek için
  `FOTA_DL_SIZE >= FOTA_APP_SIZE + 128` olmalı. Daha küçük bir alan
  sadece gönderebileceğin en büyük imajı sınırlar.
- Aynı nedenle `FOTA_BAK_SIZE >= FOTA_APP_SIZE` olmalı.
- İki kayıt alanı ayrı silme birimlerindedir. Her biri 448 baytlık
  kayıtların sona eklendiği bir günlük olarak yazılır. Dolan bir alan,
  ancak diğer alan daha yeni ve geçerli bir kayıt tuttuğunda silinir.

## Ailelere göre silme birimi

| Aile | Silme birimi |
|---|---|
| F0 | 1 KB ya da 2 KB sayfa, HAL'deki `FLASH_PAGE_SIZE` |
| F1 | 128 KB'a kadar olanlarda 1 KB, 256 KB ve üstünde ve F105/F107'de 2 KB sayfa |
| F3 | 2 KB sayfa |
| F2, F4 | 16, 16, 16, 16, 64, 128, 128 ... KB sektörler; 2 MB'lık parçalarda 0x08100000'den itibaren tekrar eder |
| F72x, F73x | F4 ile aynı |
| F74x ... F77x | 32, 32, 32, 32, 128, 256 ... KB sektörler |
| H7 | HAL'deki `FLASH_SECTOR_SIZE` (H743/H750/H723'te 128 KB, H7A3/H7B0'da 8 KB) |
| G0 | 2 KB sayfa |
| G4 | 2 KB sayfa (512 KB'lık parçalarda fabrika ayarı çift bank modunu, DBANK = 1, koru) |
| L0 | 128 baytlık sayfa |
| L1 | 256 baytlık sayfa |
| L4 | 2 KB sayfa (L4+ parçalarda HAL'den gelen 4 KB ya da 8 KB) |
| WB | 4 KB sayfa |

Sektör tabanlı parçalarda (F2/F4/F7/H7) bölgeler büyük olmak zorunda;
kayıt alanları içinde bulundukları sektörden küçük olamaz. F4
örneklerinde bu yüzden bootloader'ı ve iki kayıt alanını flash'ın
başındaki üç 16 KB'lık sektöre koydum ve 3. sektörü boş bıraktım.

## Hazır yerleşimler

### STM32F407VG / F417 (1 MB), indirme W25Q'da

| Adres | Sektör | Kullanım | Boyut |
|---|---|---|---|
| 0x08000000 | 0 | bootloader | 16 KB |
| 0x08004000 | 1 | kayıt A | 16 KB |
| 0x08008000 | 2 | kayıt B | 16 KB |
| 0x0800C000 | 3 | boş | 16 KB |
| 0x08010000 | 4-11 | uygulama | 960 KB |
| W25Q 0x000000 | | indirme | 1 MB |
| W25Q 0x100000 | | yedek | 1 MB |

`fota/fota_config_template.h` içindeki yerleşim bu.

### STM32F407VG (1 MB), her şey dahili flash'ta

| Adres | Sektör | Kullanım | Boyut |
|---|---|---|---|
| 0x08000000 | 0 | bootloader | 16 KB |
| 0x08004000 | 1 | kayıt A | 16 KB |
| 0x08008000 | 2 | kayıt B | 16 KB |
| 0x08010000 | 4-7 | uygulama | 448 KB |
| 0x08080000 | 8-11 | indirme | 512 KB |

Burada yedek alanı yok. Kendini hiç onaylamayan bir yazılım çalışmaya
devam eder ve `fota_status()` `FOTA_STATUS_UNCONFIRMED` döner.

### STM32F411CE (512 KB)

`examples/cubeide/f411-w5500/fota_config.h` dosyasına bak: 192 KB uygulama,
256 KB indirme alanı.

### STM32F103RC (256 KB)

`examples/f103rc-esp-at/fota_config.h` dosyasına bak: 16 KB bootloader,
2 KB'lık kayıt alanları, 116 KB uygulama, 120 KB indirme alanı.

### STM32F103C8 (64 KB; "Blue Pill" kartların çoğundaki çip 128 KB)

| Adres | Kullanım | Boyut |
|---|---|---|
| 0x08000000 | bootloader | 16 KB |
| 0x08004000 | kayıt A | 1 KB |
| 0x08004400 | kayıt B | 1 KB |
| 0x08004800 | uygulama | 46 KB |
| W25Q 0x000000 | indirme | 64 KB |

64 KB flash'ta indirme alanının bir W25Q çipine gitmesi gerekiyor. 1 KB'lık
bir kayıt alanı iki kayıt tutar, yani her ikinci kayıtta bir sayfa
silinir. 10 000 silme döngüsüne dayanan bir flash, normal kullanımda bunu
yıllarca kaldırır. Çok sık güncelleme yapacaksan `FOTA_SAVE_STEP` değerini
büyüt.

### STM32G474RE (512 KB)

`examples/g474-quectel-w25q/fota_config.h` dosyasına bak: 24 KB
bootloader, 4 KB'lık kayıt alanları, 480 KB uygulama, indirme ve yedek
alanları W25Q64'te.

## Linker script'leri

Bootloader:

```
MEMORY
{
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 16K     /* FOTA_BOOT_ADDR, FOTA_BOOT_SIZE */
}
```

Uygulama:

```
MEMORY
{
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 960K    /* FOTA_APP_ADDR, FOTA_APP_SIZE */
}
```

Bu sayılar `fota_config.h` ile aynı olmalı. `fota_pack.py`, reset vektörü
ayarlanan uygulama bölgesinin içini göstermeyen bir binary'yi reddeder.
En sık yapılan hata, yani hâlâ 0x08000000'e linklenmiş bir uygulama,
böylece yakalanır.
