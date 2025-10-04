#ifndef _STORAGE_HANDLER_H
#define _STORAGE_HANDLER_H

#include <Arduino.h>
#include <LittleFS.h>

// #define ENABLE_DEMO_FILES  // Format LittleFS with demo files on each boot (for debug)

class EventManager;

// extern USBMSC MSC;

class StorageHandler {
public:
    StorageHandler() {}

    bool begin();
    bool isInitialized() const { return m_initialized; }

    // ???
    void attachEventManager(EventManager* mgr) { m_events = mgr; }
    void service() { /* no-op */ };

    // Debug/Utils
    void setUsbDebug(bool enabled) { m_usbDebug = enabled; }
    void dumpSector(uint32_t lba, uint32_t count = 1);
    bool selfTestMSC(uint32_t lba = 16);

    // Storage control API
    bool writeStorageFile(const char* filename83, const uint8_t* data, size_t size);
    bool readStorageFile(const char* filename83, std::vector<uint8_t>& out);
    
    // Streaming writer
    bool startStorageWrite(const char* filename83, size_t totalSize);
    bool writeStorageChunk(const uint8_t* data, size_t len);
    bool finishStorageWrite(bool commit);
    bool finalizeStorageWrite() { return finishStorageWrite(true); }

    // Storage control (LittleFS/FAT12)
    bool wipeStoragePartition();
    bool syncStorageToFat();

private:
    // FAT12 Configuration
    static const uint16_t DISK_SECTOR_SIZE= 512;                                // FAT works with 512 byte blocks
    static const uint32_t DISK_SIZE_BYTES = (uint32_t)(1 * 1024 * 1024);        // 1MB disk size
    static const uint16_t DISK_SECTORS = (DISK_SIZE_BYTES / DISK_SECTOR_SIZE);

#ifdef ENABLE_DEMO_FILES
    // File 8.3
    struct VF {
        const char      name83[12];   // 11 + '\0'
        const char      type;         // 'b'inary or 't'ext
        const char      *text;        // text content (if type=='t')
        const uint32_t  size;
    };

    enum FileIndex : uint8_t {
        IDX_APP_BIN = 0,
        IDX_VERSION,
        IDX_STATUS,
        IDX_README,
        IDX_COUNT
    };
#endif

    // Stato statico (definiti nel .cpp)
    static bool           m_initialized;
    static bool           m_usbDebug;
    static EventManager*  m_events;

#ifdef ENABLE_DEMO_FILES
    static VF             m_files[IDX_COUNT];
#endif

    static String         m_currentPath;
    static File           m_streamFile;
    static int8_t         m_streamFileIdx;
    static size_t         m_streamTotal;
    static size_t         m_streamWritten;

    // Callbacks MSC
    static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
    static int32_t _onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);
    static bool    _onStartStop(uint8_t lun, bool start, bool load_eject);
    static void    _usbEventCallback(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data);
};

#endif