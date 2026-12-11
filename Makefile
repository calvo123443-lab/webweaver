# Requires devkitPro + devkitARM (gbafix comes with it). Run:  make
.RECIPEPREFIX := >
TARGET  := webweaver
ARCH    := -mthumb -mthumb-interwork -mcpu=arm7tdmi -mtune=arm7tdmi
CFLAGS  := -O2 -Wall -fno-strict-aliasing $(ARCH)
LDFLAGS := -specs=gba.specs $(ARCH)

all: $(TARGET).gba

$(TARGET).elf: main.c
> arm-none-eabi-gcc $(CFLAGS) $(LDFLAGS) main.c -o $@

$(TARGET).gba: $(TARGET).elf
> arm-none-eabi-objcopy -O binary $< $@
> gbafix $@

clean:
> rm -f $(TARGET).elf $(TARGET).gba
.PHONY: all clean
