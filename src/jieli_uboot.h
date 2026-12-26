#pragma once

#include <stdbool.h>
#include <stdint.h>

// JieLi UBOOT1.00 + LoaderV2 (WL82 / BR35), minimal subset.
// See docs/PROTOCOL.md. Core 1 only.
//
// Writes are limited to whole 4 KiB sectors inside the application area
// windows of the selected chip (below). Everything else is refused here,
// whatever the host asks.
// Deliberately absent: block/chip erase, chip-key write. RAM writes exist only
// for the loader upload and the ROM-stage RAM-run calls below (RAM, never flash).

// Target chip, chosen at run time by the host (`chip wl82|br35`). The loader
// blob is always uploaded by the host (`ldr`); none is built in.
//   WL82 (FM-1, AC791N): key 980F, flash 856014 (1 MiB), wl82loader.bin,
//        writes only in [0x4000, 0x93000).
//   BR35 (BG02 badge, AC707N): key B165, flash 856015 (2 MiB), br35loader.bin,
//        writes only in the app area [0x1000, 0xF7000) and the DG01 table's
//        MODE area [0x126000, 0x1F7000) (data; stops short of RESFS/EXIF/BTIF).
//        The header sector and VM are never written.
typedef enum { JL_CHIP_WL82 = 0, JL_CHIP_BR35 = 1 } jl_chip_t;

typedef struct {
    const char *name;
    uint32_t loader_addr;
    uint32_t loader_size;
    uint32_t flash_size;        // read bound
    uint32_t w1_min, w1_end;    // writable windows, 4 KiB aligned
    uint32_t w2_min, w2_end;
    uint32_t handoff_pulse_ms;  // pulses after the ROM pull-up before the host starts
    bool autostart_loader;      // start the loader as soon as UBOOT answers INQUIRY
} jl_chip_cfg_t;

#define JL_LOADER_MAX 27648     // largest loader blob (br35loader.bin)

// Restores chip + uploaded loader kept in uninitialized RAM across the
// transporter's own watchdog reboots (rekey, park, re-host). Call once at boot.
void jl_boot_init(void);
jl_chip_t jl_chip(void);
const jl_chip_cfg_t *jl_cfg(void);
// Selects the chip; drops an uploaded loader of the other chip. Refused while
// the loader runs.
bool jl_set_chip(jl_chip_t chip);
bool jl_write_ok(uint32_t addr);

#define JL_IO_SIZE 512          // loader upload and flash write chunk
#define JL_READ_MAX 4096        // largest READ_FLASH we issue (see jl_read_chunk)
#define JL_SECTOR_SIZE 0x1000

typedef struct {
    uint16_t chip_key;
    uint8_t dev_type;
    uint32_t flash_id;
} jl_info_t;

// Forget loader state (call on every new mount).
void jl_reset(void);

// True once the host has uploaded the whole loader.
bool jl_have_loader(void);

// Stores a loader chunk; chunks must arrive in order, starting at off 0.
bool jl_loader_load(uint32_t off, const uint8_t *data, uint32_t len);

// Uploads the loader to RAM and jumps to it, once per mount.
bool jl_ensure_loader(void);

bool jl_info(jl_info_t *info);

// READ_FLASH size to use: the loader's USB buffer size (GET_USB_BUFF_SIZE),
// clamped to [JL_IO_SIZE, JL_READ_MAX] in 512-byte steps. Each Bulk-Only
// command costs at least three 1 ms frames on the PIO host (CBW, data, CSW),
// so larger reads are what make dumps faster.
uint16_t jl_read_chunk(void);

// Reads len (<= JL_READ_MAX) bytes of SPI flash at addr into buf.
// buf must be word-aligned RAM.
bool jl_flash_read(uint32_t addr, uint16_t len, uint8_t *buf);

// Erases one 4 KiB sector, writes it and reads it back. Returns false (and
// touches nothing) if addr is outside the writable area or misaligned.
bool jl_flash_write_sector(uint32_t addr, const uint8_t *data);

// LoaderV2 RUN_APP: leave UBOOT and boot the installed firmware. No write.
bool jl_run_app(void);

// Sends a harmless GET_ONLINE_DEVICE if the loader has been idle for 1 s.
// The loader resets the chip after ~3 s without a command.
void jl_keepalive(void);

uint16_t jl_crc16(const uint8_t *data, uint32_t len, uint16_t crc);

// RAM-run, ROM UBOOT1.00 stage only (refused once the loader runs). Memory
// data is ciphered/deciphered here; len <= JL_IO_SIZE. jl_rom_jump calls the
// code like a function and fails if it does not return within the host's
// transfer timeout (the ROM resets the chip after ~2 s anyway).
bool jl_loader_running(void);
bool jl_rom_mem_write(uint32_t addr, const uint8_t *data, uint16_t len);
bool jl_rom_mem_read(uint32_t addr, uint16_t len, uint8_t *out);
bool jl_rom_jump(uint32_t addr, uint16_t arg);
