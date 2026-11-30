# Host tests: builds the library for the PC with simulated flash and modems.
#   make            build and run everything
#   make VERBOSE=1  with library log output

CC      ?= cc
CFLAGS  ?= -O1 -g
CFLAGS  += -std=c99 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -Wall -Wextra -Werror \
           -Wno-unused-parameter -I. -I../fota
ifdef VERBOSE
CFLAGS  += -DTEST_VERBOSE
endif

LIB = ../fota/fota.c ../fota/fota_boot.c ../fota/fota_crypto.c ../fota/fota_http.c \
      ../fota/fota_image.c ../fota/fota_meta.c ../fota/fota_storage.c ../fota/fota_w25q.c \
      ../fota/net/at.c ../fota/net/net_sim800.c ../fota/net/net_sim7600.c \
      ../fota/net/net_quectel.c ../fota/net/net_espat.c ../fota/net/net_w5500.c \
      ../fota/port/fota_flash_stm32.c ../fota/port/fota_port_stm32.c
SRC = $(LIB) sim.c fake_modem.c test_main.c
HDR = $(wildcard ../fota/*.h ../fota/net/*.h *.h)

BINS = build/t_posix build/t_posix_ext build/t_quectel build/t_espat build/t_sim800 \
       build/t_sim7600 build/t_w5500_compile build/t_boot_compile

all: run

build/t_posix: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_NONE -o $@ $(SRC)
build/t_posix_ext: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_NONE -DTEST_EXT -o $@ $(SRC)
build/t_quectel: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_QUECTEL -o $@ $(SRC)
build/t_espat: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_ESPAT -DTEST_EXT -o $@ $(SRC)
build/t_sim800: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_SIM800 -o $@ $(SRC)
build/t_sim7600: $(SRC) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_SIM7600 -o $@ $(SRC)
# W5500 needs the chip itself; build it to catch compile errors only
build/t_w5500_compile: $(LIB) $(HDR) | build
	$(CC) $(CFLAGS) -DFOTA_NET=FOTA_NET_W5500 -c ../fota/net/net_w5500.c -o $@
# Bootloader build: everything must compile with a modem still selected in
# the config, and the app-side and network files must come out empty
build/t_boot_compile: $(LIB) $(HDR) | build
	@for f in $(LIB); do \
	    $(CC) $(CFLAGS) -DFOTA_BOOTLOADER -DFOTA_NET=FOTA_NET_QUECTEL -c $$f -o build/boot.o || exit 1; \
	    case $$f in *fota/fota.c|*fota_http.c|*/net/*) \
	        if nm build/boot.o 2>/dev/null | grep -q ' [TDRSB] '; then echo "$$f: code left in bootloader build"; exit 1; fi;; \
	    esac; \
	done
	@echo "bootloader build: ok"
	@touch $@

build:
	mkdir -p build

images: | build
	python3 mkimg.py

run: $(BINS) images
	./run.sh

clean:
	rm -rf build

.PHONY: all run images clean
