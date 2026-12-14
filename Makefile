# Sega Saturn PS5 — Menu-Only native payload
# Based on DooMC0re platform layer. No emulator core.

CC      = gcc
OBJCOPY = objcopy

CFLAGS  = -MMD -MP -Os -ffreestanding -fno-stack-protector -fno-builtin \
          -fpie -mno-red-zone -fomit-frame-pointer -fcf-protection=none \
          -fno-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables \
          -Wall -Wno-unused-function -Wno-unused-variable \
          -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
          -Isrc -DFLIP_AHEAD=0 \
          -include funcptr_fix.h

LDFLAGS = -T linker_split.ld -nostdlib -nostartfiles -static \
          -Wl,--build-id=none -Wl,--no-dynamic-linker -Wl,-z,norelro -no-pie \
          -Wl,--emit-relocs

SRC = src/menu_main.c src/platform.c src/libc_stubs.c src/usb.c src/bios_embedded.c src/saturn_ftp.c src/saturn_core.c src/saturn_http.c src/saturn_usb_storage.c src/chd_min.c src/tinflate.c src/tinfzlib.c src/tinfadler32.c src/gbc_soft.c src/gbc_config.c
OBJS = $(SRC:.c=.o)
TARGET = gbc_menu

all: $(TARGET).lua

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS)

$(TARGET).lua: $(TARGET).elf make_payload.py
	@echo "(optional) python3 bios_pack.py before make to embed BIOS"
	python3 make_payload.py

clean:
	rm -f $(OBJS) $(OBJS:.o=.d) $(TARGET).elf $(TARGET).lua \
	      $(TARGET)_code.bin $(TARGET)_data.bin

-include $(OBJS:.o=.d)

.PHONY: all clean
