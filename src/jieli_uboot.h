#pragma once

#include <stdbool.h>
#include <stdint.h>

// JieLi WL82 UBOOT1.00 + wl82loader (LoaderV2), read-only subset.
// See docs/PROTOCOL.md. Core 1 only.
//
// Writes are limited to whole 4 KiB sectors inside the application area
// [JL_WRITE_MIN, JL_WRITE_END). Header/SPL/isd_config below 0x4000 and the
// device data from 0x93000 up are refused here, whatever the host asks.
// Deliberately absent: block/chip erase, chip-key write. RAM writes exist only
// for the loader upload and the ROM-stage RAM-run calls below (RAM, never flash).
// Запись ограничена целыми 4 KiB секторами внутри app-области.
//
// FM1T_TARGET_SMK37=1 расширяет конец app-области до 0x9D000: у SMK-37 Pro
// приложение занимает 153 сектора (0x4000..0x9CFFF) против 143 у FM-1.
// Без этого хвост 0x93000..0x9CFFF (10 секторов) не восстанавливается.
// Ниже 0x4000 (boot head) и защищённые области не пишутся никогда.

#define JL_CHIP_KEY 0x980F

#ifndef FM1T_TARGET_SMK37
#define FM1T_TARGET_SMK37 0
#endif

#if FM1T_TARGET_SMK37
  #define JL_FLASH_ID 0xEB6014      // SMK-37 Pro (проверено на реальном устройстве)
  #define JL_WRITE_END 0x9D000      // app SMK: 0x4000..0x9CFFF
#else
  #define JL_FLASH_ID 0x856014      // FM-1
  #define JL_WRITE_END 0x93000      // app FM-1: 0x4000..0x92FFF
#endif

#define JL_FLASH_SIZE (1024u * 1024u)
#define JL_IO_SIZE 512          // loader upload and flash write chunk
#define JL_READ_MAX 4096        // largest READ_FLASH we issue (see jl_read_chunk)
#define JL_SECTOR_SIZE 0x1000
#define JL_WRITE_MIN 0x4000

// Защищённые области SMK-37 Pro: пишутся только из собственного дампа владельца
// и только осознанно. Транспорт их не пишет вообще.
#define JL_SMK_BTIF_START   0xC0000
#define JL_SMK_USRTRIM_START 0xC1000   // "trimdat" @ 0xC1224
#define JL_SMK_PROTECT_END  0xC2000
#define JL_KEYMAC_START     0xFF000

typedef struct {
    uint16_t chip_key;
    uint8_t dev_type;
    uint32_t flash_id;
} jl_info_t;

// Forget loader state (call on every new mount).
void jl_reset(void);

#define JL_LOADER_SIZE 24064    // wl82loader.bin

// True once the host has uploaded the whole loader.
bool jl_have_loader(void);

// Stores a loader chunk; chunks must arrive in order, starting at off 0.
bool jl_loader_load(uint32_t off, const uint8_t *data, uint32_t len);

// Uploads wl82loader to RAM and jumps to it, once per mount.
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
