#ifndef _STORAGE_H
#define _STORAGE_H

#include "USB.h"
#include "USBMSC.h"
#include <LittleFS.h>
#include <EventManager.h>
#include "custom_event_codes.h"



#define SECTOR_SIZE 512
#define STORAGE_SIZE_KB 1024  // 1MB
#define STORAGE_SECTORS (STORAGE_SIZE_KB * 2)
#define STORAGE_FILENAME "/flash_storage.dat"

#define PARTITION_START 1            // LBA where partition begins in the MBR (we write partition at LBA=1)
#define RESERVED_SECTORS 1           // reserved sectors inside the partition (BPB)
#define NUM_FATS 2
#define ROOT_DIR_ENTRIES 512
#define ROOT_DIR_SECTORS ((ROOT_DIR_ENTRIES * 32 + SECTOR_SIZE - 1) / SECTOR_SIZE)
#define SECTORS_PER_CLUSTER 1
#define FAT_SECTORS 9

// DATA_START_SECTOR is absolute LBA where cluster #2 begins
#define DATA_START_SECTOR (PARTITION_START + RESERVED_SECTORS + (NUM_FATS * FAT_SECTORS) + ROOT_DIR_SECTORS)


class StorageHandler
    {
    public:
        bool begin();
        bool writeFile(File storageFile, const char* filename83, const uint8_t* buf, size_t len, uint32_t* outFileSize);
        bool addFileToUSB(const char* filename83, const uint8_t* data, size_t size);
        bool readFileFromUSB(const char* filename83, String& content);
        void printUSBStatus();
        void forceUSBRefresh();
        // Nuovo: formatta/azzera l'immagine FAT16 (usa l'implementazione privata)
        bool formatStorage();
        //
        void attachEventManager(EventManager* eventManager) { this->eventManager = eventManager; }
        //
    private:
        USBMSC MSC;
        //
        // BPB layout info (absolute LBAs)
        const uint32_t partitionStart = PARTITION_START;                 // LBA where partition begins (MBR entry)
        const uint32_t fatStart = PARTITION_START + RESERVED_SECTORS;   // absolute LBA where FAT begins
        const uint32_t sectorsPerFAT = FAT_SECTORS;   // 9 sectors per FAT
        const uint32_t rootDirStart = PARTITION_START + RESERVED_SECTORS + NUM_FATS * FAT_SECTORS;   // where root dir starts (absolute LBA)
        const uint32_t dataStart = DATA_START_SECTOR;   // where cluster #2 maps (absolute LBA)        
        const uint32_t maxRootEntries = ROOT_DIR_ENTRIES;   // 512 entries
        //
        EventManager* eventManager;
        //
        File* storageFile;
        //
        static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
        static int32_t _onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);
        static bool _onStartStop(uint8_t lun, bool start, bool load_eject);
        //
        void _formatStorageAsFAT16();
        bool _isValidFAT16(File);
        //
        uint32_t _fatRead(File storageFile, uint32_t cluster);
        void _fatWrite(File storageFile, uint32_t cluster, uint32_t value);
        uint32_t _findFreeCluster(File storageFile);
        //
        bool _readBlock(File storageFile, uint32_t lba, uint8_t* buffer);
        bool _writeBlock(File storageFile, uint32_t lba, const uint8_t* buffer);



    };


#endif