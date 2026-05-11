#pragma once
#include "types.h"

// ATA PIO mode driver for primary channel
// Sector size: 512 bytes
// Max LBA28: 128GB

#define ATA_SECTOR_SIZE   512
#define ATA_MAX_SECTORS   0x0FFFFFFF   // LBA28 limit

// ATA registers (primary channel base 0x1F0)
#define ATA_DATA        0x1F0
#define ATA_ERROR       0x1F1
#define ATA_FEATURES    0x1F1
#define ATA_SECCOUNT    0x1F2
#define ATA_LBA_LO      0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HI      0x1F5
#define ATA_DRIVE_HEAD  0x1F6
#define ATA_STATUS      0x1F7
#define ATA_COMMAND     0x1F7
#define ATA_ALT_STATUS  0x3F6
#define ATA_DEV_CTRL    0x3F6

// Status bits
#define ATA_SR_BSY  0x80
#define ATA_SR_DRDY 0x40
#define ATA_SR_DRQ  0x08
#define ATA_SR_ERR  0x01

// Commands
#define ATA_CMD_READ_PIO   0x20
#define ATA_CMD_WRITE_PIO  0x30
#define ATA_CMD_IDENTIFY   0xEC
#define ATA_CMD_FLUSH      0xE7

#ifdef __cplusplus
extern "C" {
#endif

// Init and detect drives
bool ata_init();
bool ata_drive_present(int drive);   // 0=master, 1=slave
uint32_t ata_drive_sectors(int drive);

// Read/write sectors (LBA28, drive=0/1)
// Returns true on success
bool ata_read_sectors (int drive, uint32_t lba, uint8_t count, void* buf);
bool ata_write_sectors(int drive, uint32_t lba, uint8_t count, const void* buf);
bool ata_flush(int drive);

// Higher-level byte-addressed I/O (rounds to sectors)
bool ata_read_bytes (int drive, uint32_t byte_off, void* buf, uint32_t len);
bool ata_write_bytes(int drive, uint32_t byte_off, const void* buf, uint32_t len);

const char* ata_error_str();

#ifdef __cplusplus
}
#endif
