# Changelog

## 1.0.0 - 2026-11-30

First release.

- Bootloader with resumable install, backup slot and rollback of
  firmware that does not confirm itself
- Power-cut safe boot record (two areas, append-only log)
- HTTP/1.1 client with Range requests, redirects and resume
- Drivers: SIMCom SIM800 and SIM7600 families, Quectel EC2x/EG9x/EC200U/
  EC600/EC800/BG9x, ESP-AT, WIZnet W5500
- Download and backup slots in internal flash or on W25Qxx SPI NOR
- HMAC-SHA256 image authentication; `fota_pack.py` reads the key from
  `fota_config.h`, `fota_server.py` for the bench
- STM32CubeIDE example projects: F407 + SIM7600 + W25Q, F411 + W5500
- Guides, block diagrams and a PDF manual in English and Turkish
- Automated test suite with power-cut injection and dropped connections
