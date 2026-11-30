# Güncelleme nasıl yapılır

[English](updating.md)

Bu sayfa, kütüphane projeye eklendikten sonra sahadaki bir cihaza yeni
yazılımın nasıl gönderileceğini baştan sona anlatıyor. Kurulum adımları
[porting.tr.md](porting.tr.md) içinde, hazır projeler `examples/cubeide/`
klasöründe.

## Bir kez yapılacaklar

1. **Anahtarı oluştur.** Rastgele bir metin üret:

   ```
   python3 -c "import secrets; print(secrets.token_hex(32))"
   ```

   Çıkan metni `fota_config.h` içine `FOTA_HMAC_KEY` olarak yaz. Anahtar
   sadece orada duruyor; `fota_pack.py --config` onu aynı dosyadan
   okuyor. `fota_config.h` dosyasının yedeğini al. Anahtarı kaybedersen
   sahadaki cihazlara bir daha güncelleme gönderemezsin. Projenin deposu
   herkese açık olacaksa anahtarı ayrı bir başlık dosyasına (örneğin
   `fota_key.h`) taşı ve git dışında tut. Bu durumda `fota_config.h`
   o dosyayı include eder, `--config` da `fota_key.h` dosyasını gösterir.

2. **Sunucuyu hazırla.** Range isteklerini destekleyen herhangi bir HTTP
   sunucusu yeterli: nginx, Apache, hosting'inin web klasörü ya da S3.
   Cihazın erişeceği adresi `FOTA_UPDATE_URL` olarak yaz. Örneğin:

   ```
   http://fw.ornek.com/kart-a/latest.fota
   ```

   - Hücresel modüller sunucuya internet üzerinden bağlanır. Bu yüzden
     adresin dışarıdan erişilebilir olması gerekiyor.
   - SIM800, SIM7600 ve W5500 düz `http://` kullanır.
   - `https://` sadece ESP-AT ve Quectel'de çalışır. GitHub Releases gibi
     sadece https veren yerler de bu yüzden sadece bu iki modülle
     kullanılabilir.

3. **Bootloader'ı yükle.** Bootloader projesini derle ve ST-Link ile bir
   kez yükle. Bootloader'ı bir daha değiştirmene gerek yok. Değiştirmen
   gerekirse uzaktan değil, yine ST-Link ile yüklersin.

4. **İlk uygulamayı yükle.** Uygulama projesini derle ve ST-Link ile
   yükle. Bundan sonraki bütün sürümler uzaktan gider.

## Her yeni sürümde

1. **Sürümü artır.** `fota_config.h` içinde:

   ```c
   #define FOTA_FW_VERSION         FOTA_VERSION(1, 1, 0)
   ```

   Cihaz sadece kendi sürümünden yeni olan imajı indirir. Sürümü
   artırmayı unutursan cihaz "güncel" der ve hiçbir şey indirmez.
   Bootloader bu değeri kullanmadığı için onu yeniden derlemen
   gerekmiyor.

2. **Uygulamayı derle.** CubeIDE'de *Project > Build*. Örnek projelerde
   derleme sonrası adımı hazır. Derleme bitince `Debug/` klasöründe
   `app.bin` ve imzalı `app.fota` oluşur. Kendi projende bu adımı şöyle
   eklersin: *Properties > C/C++ Build > Settings > Build Steps >
   Post-build steps*.

   ```
   arm-none-eabi-objcopy -O binary ${ProjName}.elf ${ProjName}.bin && python3 <depo>/tools/fota_pack.py ${ProjName}.bin --config <proje>/fota_config.h -o ${ProjName}.fota
   ```

   Bu adım `Debug/` klasöründe çalışıyor. `<depo>` ve `<proje>` yerine
   kendi klasörlerini yaz, göreli yol da olur. Windows'ta `python3`
   yerine `python` yaz. Elle yapmak istersen:

   ```
   python3 tools/fota_pack.py Debug/app.bin --config fota_config.h -o latest.fota
   ```

   `fota_pack.py` çıktıda sürümü, kart kimliğini ve boyutu yazar.
   Yüklemeden önce bir bak.

3. **Sunucuya yükle.** `app.fota` dosyasını `FOTA_UPDATE_URL` içindeki
   ada (`latest.fota`) kopyala: FTP, `scp`, hosting panelinin dosya
   yöneticisi, hangisi kolaysa. Eski dosyanın üzerine yazmak yeterli.

   ```
   scp Debug/app.fota kullanici@sunucu:/var/www/fw/kart-a/latest.fota
   ```

4. **Cihazlar kendisi alır.** Bir sonraki kontrolde her cihaz:
   1. başlığı okur, yeni sürümü görür
   2. imajı indirir ve doğrular
   3. reset atar
   4. bootloader yeni yazılımı kurar
   5. yeni yazılım açılır ve `fota_confirm()` çağırır

   Bağlantı koparsa ya da elektrik giderse bir sonraki denemede kaldığı
   yerden devam eder.

## Cihaz ne zaman kontrol eder

Bunu uygulama belirler. `fota_update()` çağrısını nereye koyarsan
kontrol o zaman yapılır. Yaygın üç yol var.

Belirli aralıklarla:

```c
if (HAL_GetTick() - last_check > 6u * 60u * 60u * 1000u) {   /* 6 saatte bir */
    last_check = HAL_GetTick();
    fota_update(FOTA_UPDATE_URL, NULL);
}
```

Açılışta bir kez:

```c
fota_init();
fota_update(FOTA_UPDATE_URL, NULL);
```

Komutla (SMS, MQTT, Modbus yazmacı, buton):

```c
if (update_requested) {
    update_requested = 0;
    fota_update(FOTA_UPDATE_URL, on_progress);
}
```

Modemi başka bir iş için de kullanıyorsan (MQTT, SMS), güncellemeyi o işi
kapattığın bir anda başlat. Kütüphane modemi kendi başına açar ve
bağlantıyı kendisi kurar.

## Güncellemenin olduğunu nasıl anlarsın

- `fota_status()` yeni yazılımın ilk açılışında `FOTA_STATUS_UPDATED`
  döner. Yeni yazılım açılmadıysa ve eskisi geri yüklendiyse
  `FOTA_STATUS_ROLLED_BACK` döner. Bunu sunucuna, ekrana ya da loga
  yaz, sonra `fota_clear_status()` çağır.
- `fota_running_version()` çalışan sürümü verir. Cihazın gönderdiği
  verinin içine koyarsan hangi cihazda hangi sürümün çalıştığını
  sunucudan görürsün.
- `FOTA_LOG` açıksa indirmenin ve kurulumun her adımı UART'tan okunur.

## Önce masada dene

Sahaya göndermeden önce aynı kartı masada güncelle:

1. Bilgisayarında sunucuyu başlat:

   ```
   python3 tools/fota_server.py --dir Debug --port 8080
   ```

2. Adresi ayarla:
   - Wi-Fi ve Ethernet kartları aynı ağdaysa:
     `FOTA_UPDATE_URL "http://<bilgisayarın-ip-adresi>:8080/app.fota"`
   - Hücresel kartlar bilgisayarına internetten ulaşamaz. Onları
     gerçek sunucuyla dene.

3. Kesinti senaryolarını sına:
   - Kopan bağlantı için sunucuyu `--drop 30000` ile başlat.
   - Elektrik kesintisi için indirme ya da kurulum sırasında kartın
     fişini çek.

## Hata kodları

| Kod | Anlamı | İlk bakılacak yer |
|---|---|---|
| `FOTA_E_LINK` | modül ağa bağlanamadı | besleme, anten, SIM, APN, Wi-Fi şifresi |
| `FOTA_E_CONNECT` | sunucuya bağlanılamadı | adres, port, sunucunun dışarıdan erişimi |
| `FOTA_E_DNS` | alan adı çözülemedi | adres yazımı, DNS ayarı (W5500) |
| `FOTA_E_HTTP` | 404 ya da beklenmeyen cevap | dosya adı ve yolu, sunucunun Range desteği |
| `FOTA_E_AUTH` | imza tutmadı | imaj, cihazdakiyle aynı `fota_config.h` ile mi paketlendi |
| `FOTA_E_HWID` | imaj başka bir kart için | doğru projenin dosyası mı yüklendi |
| `FOTA_E_SIZE` | imaj sığmıyor | `FOTA_APP_SIZE`, `FOTA_DL_SIZE` |
| `FOTA_E_IMAGE` | başlık ya da içerik bozuk | dosya tam yüklendi mi, FTP'de binary mod |
| `FOTA_E_CLOSED`, `FOTA_E_TIMEOUT` | indirme yarıda kaldı | bir sonraki çağrıda kaldığı yerden devam eder |
| `FOTA_UP_TO_DATE` | hata değil, sunucudaki sürüm yeni değil | `FOTA_FW_VERSION` artırıldı mı |
