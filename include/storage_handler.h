#ifndef _STORAGE_HANDLER_H
#define _STORAGE_HANDLER_H

#include <Arduino.h>
#include <LittleFS.h>
#include "USB.h"
#include "USBMSC.h"

// forward-decl per non dipendere dall'header in .h
class EventManager;

extern USBMSC MSC;

class StorageHandler {
public:
    StorageHandler() {}

    bool begin();
    bool isInitialized() const { return m_initialized; }

    void attachEventManager(EventManager* mgr) { m_events = mgr; }

    // Debug/util
    void setUsbDebug(bool enabled) { m_usbDebug = enabled; }
    void service();
    void dumpSector(uint32_t lba, uint32_t count = 1);
    bool selfTestMSC(uint32_t lba = 16);

    // API usate dal resto del progetto
    bool addFileToUSB(const char* filename83, const uint8_t* data, size_t size);
    bool readFileFromUSB(const char* filename83, String& outContent); // compat

    // Streaming writer
    bool startUSBFileWrite(const char* filename83, size_t totalSize);
    bool writeUSBFileChunk(const uint8_t* data, size_t len);
    bool finishUSBFileWrite(bool commit);
    bool finalizeUSBFileWrite() { return finishUSBFileWrite(true); }      // compat

    // Compat: dichiarazione, implementata nel .cpp
    bool wipeUsbPartition(uint32_t bytes = 64 * 1024);

    // Geometria FAT16 statica
    static const uint16_t SECTOR_SIZE          = 512;
    static const uint32_t VDISK_SECTORS        = 32769; // MBR+partizione ≈ 16MB
    static const uint32_t PARTITION_LBA_START  = 1;
    static const uint32_t PARTITION_SECTORS    = 32768;

    static const uint8_t  NUM_FATS             = 1;
    static const uint16_t RESERVED_SECTORS     = 1;     // solo boot
    static const uint16_t ROOT_DIR_ENTRIES     = 64;    // 64 entries => 4 settori
    static const uint16_t ROOT_DIR_SECTORS     = (ROOT_DIR_ENTRIES * 32) / SECTOR_SIZE;

    static const uint16_t SECTORS_PER_CLUSTER  = 1;
    static const uint16_t SECTORS_PER_FAT      = 64;
    static const uint8_t  MEDIA_DESCRIPTOR     = 0xF8;
    static const uint16_t SECTORS_PER_TRACK    = 63;
    static const uint16_t NUM_HEADS            = 255;

    static const uint32_t FAT_LBA_START        = PARTITION_LBA_START + RESERVED_SECTORS;
    static const uint32_t ROOT_LBA_START       = FAT_LBA_START + (NUM_FATS * SECTORS_PER_FAT);
    static const uint32_t DATA_LBA_START       = ROOT_LBA_START + ROOT_DIR_SECTORS;

private:
    // File 8.3
    struct VF {
        char     name83[12];   // 11 + '\0'
        uint32_t size;
        uint16_t firstCluster;
    };

    enum FileIndex : uint8_t {
        IDX_APP_BIN = 0,
        IDX_README,
        IDX_STATO,
        IDX_VERSION,
        IDX_COUNT
    };

    // Stato statico (definiti nel .cpp)
    static bool           m_initialized;
    static bool           m_usbDebug;
    static EventManager*  m_events;

    static VF             m_files[IDX_COUNT];
    static uint8_t        m_secBuf[SECTOR_SIZE];

    static File           m_streamFile;
    static int8_t         m_streamFileIdx;
    static size_t         m_streamTotal;
    static size_t         m_streamWritten;

    // Callbacks MSC
    static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
    static int32_t _onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);
    static bool    _onStartStop(uint8_t lun, bool start, bool load_eject);

    // Generazione settori
    static void _genMBR(uint8_t* sec);
    static void _genBoot(uint8_t* sec);
    static void _genFAT(uint32_t fatSectorIndex, uint8_t* sec);
    static void _genRoot(uint32_t dirSectorIndex, uint8_t* sec);
    static void _genData(uint32_t lba, uint8_t* sec);

    // Layout e IO ausiliari
    static uint32_t _clustersNeeded(uint32_t size);
    static void     _rebuildLayout();
    static bool     _readFileData83(const char name83[11], uint32_t offset, uint8_t* out, uint32_t len);
};

#endif