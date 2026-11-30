# Çalışma mantığı

[English](how-it-works.md)

## Güncelleme imajı

`fota_pack.py`, `app.bin` dosyasını `app.fota` dosyasına çeviriyor. Bu
dosya 128 baytlık bir başlık ve arkasından hiç değiştirilmemiş binary'den
oluşuyor. Bütün alanlar little endian.

| Ofset | Boyut | Alan | |
|---|---|---|---|
| 0 | 4 | magic | `"FOTA"` |
| 4 | 2 | hdr_size | 128 |
| 6 | 2 | hdr_ver | 1 |
| 8 | 4 | fw_version | major << 24 \| minor << 16 \| patch |
| 12 | 4 | fw_size | başlıktan sonraki bayt sayısı |
| 16 | 4 | load_addr | `FOTA_APP_ADDR` ile aynı olmalı |
| 20 | 4 | hw_id | `FOTA_HW_ID` ile aynı olmalı |
| 24 | 4 | flags | bit 0: imzalı |
| 28 | 4 | build_time | unix zamanı |
| 32 | 4 | fw_crc32 | yazılımın CRC-32'si (zlib) |
| 36 | 32 | sha256 | yazılımın SHA-256'sı |
| 68 | 32 | hmac | HMAC-SHA256(anahtar, 0..67. baytlar) |
| 100 | 24 | reserved | sıfır |
| 124 | 4 | hdr_crc32 | 0..123. baytların CRC-32'si |

HMAC, yazılımın SHA-256'sını da kapsıyor. Başlıkta bir HMAC kontrolü ve
inen veri üzerinden bir SHA-256 geçişi, imajın tamamını doğrulamaya
yetiyor.

`fota_pack.py` sürümü, kart kimliğini ve yükleme adresini binary'nin
kendisinde buluyor. `fota.c`, uygulamanın içine `FOTAINFO` ile başlayan
24 baytlık bir blok koyuyor. Yeni sürüm çıkarmak için sadece
`FOTA_FW_VERSION` değerini değiştirmen yeterli; senkron tutman gereken
başka bir şey yok. Gerekirse `--version`, `--hw-id` ve `--load-addr`
seçenekleri bu değerleri ezer.

## Boot kaydı

Dahili flash'taki iki silme birimi (`FOTA_META_A`, `FOTA_META_B`)
güncelleyicinin durumunu tutuyor. Her kayıt işlemi, geçerli alana sıra
numarası ve CRC'si olan 448 baytlık bir kayıt ekliyor. Alan dolunca diğer
alan siliniyor ve kayıt oraya yazılıyor. Açılışta sıra numarası en
yüksek ve CRC'si geçerli olan kayıt seçiliyor. Kayıt yazılırken elektrik
giderse CRC'si bozuk bir kayıt kalıyor ve bir öncekiyle devam ediliyor.

Bir kayıtta şunlar var:

- durum, indirme ofseti ve kopyalama ilerlemesi
- deneme açılışı sayacı ve durum bayrakları
- indirilen, kurulu ve yedeklenen imajların başlıkları

## Durumlar

![Güncelleme durumları](img/states.tr.svg)

**İndirme** (uygulama tarafı). `fota_check()` 128 baytlık başlığı bir
HTTP Range isteğiyle çekiyor ve şunları kontrol ediyor:

- magic ve başlık CRC'si
- HMAC
- kart kimliği ve yükleme adresi
- boyut ve sürüm

Ardından `fota_download()` imajı indirme alanına akıtıyor. Her
`FOTA_SAVE_STEP` baytta ofset boot kaydına yazılıyor. Bir reset ya da
kopan bağlantıdan sonra kaydedilen ofsetten `Range: bytes=N-` ile devam
ediliyor. Son kayıttan sonra ama kesintiden önce yazılmış veriler yeniden
yazılmıyor, sadece karşılaştırılıyor. Bir blok yarım yazılmış çıkarsa,
sadece o silme birimi yeniden indiriliyor. Sonunda alanın SHA-256'sı
başlıkla karşılaştırılıyor; durum ancak bundan sonra READY oluyor.

**Kurulum** (bootloader tarafı). Bir sonraki resette bootloader şu
adımları izliyor:

1. İndirme alanını yeniden doğruluyor.
2. Yedek alanı varsa çalışan yazılımı oraya kopyalıyor.
3. Yeni yazılımı uygulama bölgesine her seferinde bir silme birimi
   olacak şekilde kopyalıyor ve her birimden sonra ilerlemeyi kaydediyor.
   Kopyalama sırasında elektrik giderse son kaydedilen birimden devam
   ediyor.
4. Kopyayı geri okuyup CRC'sini karşılaştırıyor; durum ancak bundan
   sonra TRIAL oluyor.

**Deneme**. TRIAL durumundaki her açılış bir sayacı artırıyor. Uygulama,
yeni yazılımın çalıştığından emin olunca `fota_confirm()` çağırıyor ve
durum IDLE oluyor. Sayaç bundan önce `FOTA_MAX_TRIAL_BOOTS` değerini
geçerse bootloader yedeği geri kopyalıyor. Bu RESTORING durumu ve aynı
şekilde kaldığı yerden devam edebilen bir kopyalama. Uygulama
`FOTA_STATUS_ROLLED_BACK` görüyor. Yedek alanı yoksa yeni yazılım
çalışmaya devam ediyor ve `FOTA_STATUS_UNCONFIRMED` bayrağı set ediliyor.

Bir deneme açılışı ancak bootloader çalıştığında sayılıyor. Yani reset
atmadan takılan bir yazılım hiçbir zaman geri alınmıyor. Takılmanın
reset'e dönüşmesi için `FOTA_BOOT_IWDG` ayarını aç.

**Geçerli uygulama yok**. Vektör kontrolü başarısız olursa ya da
`FOTA_BOOT_VERIFY_APP` açıkken CRC kontrolü tutmazsa, bootloader sırayla
şunları deniyor:

1. yedek alanını
2. eksiksiz ve doğrulanmış bir imaj tutuyorsa indirme alanını
3. ikisi de olmazsa `fota_boot_failed()` çağrısını

## Sunucu tarafı

Range isteklerine `206 Partial Content` ile cevap veren her HTTP/1.1
sunucusu çalışıyor: nginx, Apache, Caddy, S3 ve CDN'lerin çoğu. İstemci
düz bir `200` cevabını da kabul ediyor ve ihtiyaç duyduğu ofsete kadar
veriyi atlıyor. Bu, devam ederken fazladan veri harcatıyor ama çalışıyor.
İstemci en fazla iki yönlendirmeyi takip ediyor.

İstekler `Connection: keep-alive` ile gidiyor. Böylece modülde henüz
okunmamış veri varken sunucu soketi kapatmıyor. İstemci veriyi
`Content-Length` değerine göre okuyor ve bağlantıyı kendisi kapatıyor.
Chunked transfer encoding desteklenmiyor; sunucular statik dosyalar için
bunu kullanmıyor.

`tools/fota_server.py` masa başı denemeler için küçük bir sunucu.
`--rate` hızı sınırlıyor. `--drop N` her cevabı N bayttan sonra kesiyor;
devam etme yolunu bununla test ediyorum.

İmajı sabit bir adrese (`.../latest.fota`) koy. Yeni sürüm yayınlamak için
dosyayı değiştirmen yeterli. Cihazlar başlıktaki sürümü kendi sürümleriyle
karşılaştırıyor ve sadece daha yeniyse indiriyor. `FOTA_ALLOW_DOWNGRADE 1`
olursa farklı olan her sürüm kabul ediliyor.

## Güvenlik

- **İmzalama.** İmajlar HMAC-SHA256 ile ve `FOTA_HMAC_KEY` içindeki
  anahtarla doğrulanıyor; `fota_pack.py --config` anahtarı aynı dosyadan okuyor.
  Anahtarı bilmeyen kimse cihazın kabul edeceği bir imaj üretemez;
  bağlantı HTTP de olsa HTTPS de olsa.
- **Anahtarın yeri.** Anahtar uygulamanın flash'ında duruyor. Fiziksel
  erişimi ve debugger'ı olan biri, option byte'larda okuma koruması
  (RDP seviye 1) açık değilse anahtarı okuyabilir. Ürettiğin her şey için
  tek anahtar değil, her ürün grubu için ayrı bir anahtar kullan.
- **HMAC'in sınırı.** HMAC bir imza değil, paylaşılan bir sır. 1.0 için
  bunu seçtim çünkü bootloader'ı küçük tutuyor ve ek kütüphane
  gerektirmiyor. Cihazlardan biri açılsa bile imaj üretmek için
  kullanılamaması gerekiyorsa Ed25519 ya da ECDSA imza kontrolü
  gerekiyor. Bu, ileriki bir sürüm için listemde.
- **HTTPS.** HTTPS (ESP-AT ve Quectel) aktarımı şifreliyor ama sunucu
  sertifikasını kontrol etmiyor. Yazılımı ağdan gizliyor; güvenilir
  olmasını sağlayan HMAC.
- **Sunucudaki dosya.** Yazılım sunucuda şifreli durmuyor. Bunu bir
  binary'yi gizli tutmanın yolu olarak kullanma.
