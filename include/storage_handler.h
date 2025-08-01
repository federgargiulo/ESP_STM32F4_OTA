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
#define RESERVED_SECTORS 1
#define NUM_FATS 2
#define ROOT_DIR_ENTRIES 512
#define ROOT_DIR_SECTORS ((ROOT_DIR_ENTRIES * 32 + SECTOR_SIZE - 1) / SECTOR_SIZE)
#define SECTORS_PER_CLUSTER 1
#define FAT_SECTORS 9
#define DATA_START_SECTOR (RESERVED_SECTORS + NUM_FATS * FAT_SECTORS + ROOT_DIR_SECTORS)


class StorageHandler
    {
    public:
        bool begin();
        //
        void attachEventManager(EventManager* eventManager) { this->eventManager = eventManager; }
        //
    private:
        USBMSC MSC;
        //
        EventManager* eventManager;
        //
        static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
        static int32_t _onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);
        static bool _onStartStop(uint8_t lun, bool start, bool load_eject);

        void _formatStorageAsFAT16();
        bool _isValidFAT16(File);

    };


#endif