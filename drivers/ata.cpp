// ============================================================
// Lagrange OS - ATA PIO Driver (fast timeout, no boot delay)
// ============================================================
#include "../include/ata.h"
#include "../include/kstring.h"
#include "../include/timer.h"

static bool     present[2] = {false,false};
static uint32_t nsectors[2]= {0,0};
static char     lasterr[64]= "";

const char* ata_error_str() { return lasterr; }
static void set_err(const char* e){ strncpy(lasterr,e,63); }

// Fast poll - tight loop, no timer dependency
static bool wait_bsy(uint32_t iters=500000){
    while(iters--){ if(!(inb(ATA_STATUS)&ATA_SR_BSY)) return true; __asm__ volatile("pause"); }
    set_err("BSY timeout"); return false;
}
static bool wait_drq(uint32_t iters=200000){
    while(iters--){
        uint8_t s=inb(ATA_STATUS);
        if(s&ATA_SR_ERR){set_err("ATA error");return false;}
        if(s&ATA_SR_DRQ) return true;
        __asm__ volatile("pause");
    }
    set_err("DRQ timeout"); return false;
}
static void delay400(){ inb(ATA_ALT_STATUS);inb(ATA_ALT_STATUS);inb(ATA_ALT_STATUS);inb(ATA_ALT_STATUS); }

static bool identify(int d){
    // Quick check: if status=0xFF no drive
    outb(ATA_DRIVE_HEAD, d==0?0xA0:0xB0);
    delay400();
    if(inb(ATA_STATUS)==0xFF) return false;

    outb(ATA_SECCOUNT,0); outb(ATA_LBA_LO,0); outb(ATA_LBA_MID,0); outb(ATA_LBA_HI,0);
    outb(ATA_COMMAND, ATA_CMD_IDENTIFY);
    delay400();

    uint8_t s=inb(ATA_STATUS);
    if(!s) return false;
    if(!wait_bsy(200000)) return false;
    if(inb(ATA_LBA_MID)||inb(ATA_LBA_HI)) return false; // ATAPI
    if(!wait_drq(200000)) return false;

    uint16_t id[256];
    for(int i=0;i<256;i++) id[i]=inw(ATA_DATA);
    uint32_t lba=((uint32_t)id[61]<<16)|id[60];
    nsectors[d] = lba ? lba : 0x3FFFFFF;
    return true;
}

bool ata_init(){
    // Reset controller
    outb(ATA_DEV_CTRL,0x04);
    for(volatile int i=0;i<10000;i++) __asm__ volatile("pause");
    outb(ATA_DEV_CTRL,0x00);
    for(volatile int i=0;i<10000;i++) __asm__ volatile("pause");

    present[0]=identify(0);
    present[1]=identify(1);
    return present[0]||present[1];
}

bool ata_drive_present(int d)    { return d>=0&&d<2&&present[d]; }
uint32_t ata_drive_sectors(int d){ return (d>=0&&d<2)?nsectors[d]:0; }

bool ata_read_sectors(int d,uint32_t lba,uint8_t cnt,void* buf){
    if(!present[d]){set_err("not present");return false;}
    if(!wait_bsy()) return false;
    outb(ATA_DRIVE_HEAD,0xE0|(d<<4)|((lba>>24)&0xF));
    delay400();
    outb(ATA_FEATURES,0); outb(ATA_SECCOUNT,cnt);
    outb(ATA_LBA_LO,(uint8_t)lba); outb(ATA_LBA_MID,(uint8_t)(lba>>8)); outb(ATA_LBA_HI,(uint8_t)(lba>>16));
    outb(ATA_COMMAND,ATA_CMD_READ_PIO);
    uint16_t* p=(uint16_t*)buf;
    for(int s=0;s<cnt;s++){
        if(!wait_bsy()) return false;
        if(!wait_drq()) return false;
        for(int i=0;i<256;i++) p[s*256+i]=inw(ATA_DATA);
    }
    return true;
}

bool ata_write_sectors(int d,uint32_t lba,uint8_t cnt,const void* buf){
    if(!present[d]){set_err("not present");return false;}
    if(!wait_bsy()) return false;
    outb(ATA_DRIVE_HEAD,0xE0|(d<<4)|((lba>>24)&0xF));
    delay400();
    outb(ATA_FEATURES,0); outb(ATA_SECCOUNT,cnt);
    outb(ATA_LBA_LO,(uint8_t)lba); outb(ATA_LBA_MID,(uint8_t)(lba>>8)); outb(ATA_LBA_HI,(uint8_t)(lba>>16));
    outb(ATA_COMMAND,ATA_CMD_WRITE_PIO);
    const uint16_t* p=(const uint16_t*)buf;
    for(int s=0;s<cnt;s++){
        if(!wait_bsy()) return false;
        if(!wait_drq()) return false;
        for(int i=0;i<256;i++) outw(ATA_DATA,p[s*256+i]);
    }
    return ata_flush(d);
}

bool ata_flush(int d){
    outb(ATA_DRIVE_HEAD,d==0?0xA0:0xB0);
    outb(ATA_COMMAND,ATA_CMD_FLUSH);
    return wait_bsy();
}

bool ata_read_bytes(int d,uint32_t off,void* buf,uint32_t len){
    if(!len) return true;
    uint8_t* dst=(uint8_t*)buf;
    uint32_t lba=off/512, soff=off%512;
    uint8_t tmp[512];
    while(len>0){
        if(!ata_read_sectors(d,lba,1,tmp)) return false;
        uint32_t cp=512-soff; if(cp>len)cp=len;
        memcpy(dst,tmp+soff,cp);
        dst+=cp; len-=cp; lba++; soff=0;
    }
    return true;
}

bool ata_write_bytes(int d,uint32_t off,const void* buf,uint32_t len){
    if(!len) return true;
    const uint8_t* src=(const uint8_t*)buf;
    uint32_t lba=off/512, soff=off%512;
    uint8_t tmp[512];
    while(len>0){
        if(soff||len<512){ if(!ata_read_sectors(d,lba,1,tmp)) return false; }
        uint32_t cp=512-soff; if(cp>len)cp=len;
        memcpy(tmp+soff,src,cp);
        if(!ata_write_sectors(d,lba,1,tmp)) return false;
        src+=cp; len-=cp; lba++; soff=0;
    }
    return true;
}
