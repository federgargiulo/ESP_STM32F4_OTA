#include <Arduino.h>
#include <LittleFS.h>
#include "USB.h"
#include "USBMSC.h"
#include <algorithm>
#include <vector>
#include <EventManager.h>

#include "FAT12.h"
#include "FATUtils.h"
#include "storage_handler.h"

// USB MSC disk buffer
uint8_t *msc_disk = nullptr;
// MSC library instance
USBMSC MSC;
// FATFS library instance
FAT12 FAT;

// Used for write protection from MCU when connected to USB host
static bool write_protect = false;

// ===== static member definitions =====
bool          StorageHandler::m_initialized   = false;
bool          StorageHandler::m_usbDebug      = false;
EventManager* StorageHandler::m_events        = nullptr;

#ifdef ENABLE_DEMO_FILES
// Predefined files in the FAT12 filesystem (DOS 8.3 format) only for debug/demos
StorageHandler::VF StorageHandler::m_files[IDX_COUNT] = {
    { "app.bin", 'b', 0, 256*1024 },  // 256KB max size
    { "version.txt", 't', "VERSION=0.0\r\n", 0 },
    { "status.txt", 't', "Device Status: OK\r\n", 0 },
    { "readme.txt", 't', "ESP32-S3 Virtual FAT16 (Read-Only to Host)\r\nAPP.BIN will appear here after OTA download.\r\n", 0 },
};
#endif

// Streaming write state
String  StorageHandler::m_currentPath;
File    StorageHandler::m_streamFile;
int8_t  StorageHandler::m_streamFileIdx = -1;
size_t  StorageHandler::m_streamTotal   = 0;
size_t  StorageHandler::m_streamWritten = 0;

bool StorageHandler::begin() {
    if (m_usbDebug) Serial.printf("StorageHandler::begin - USB MSC FAT12 (%dMB)\r\n", DISK_SIZE_BYTES / (1024 * 1024));

    // Wait a bit time NTP sync
    configTime(3600, 0, "pool.ntp.org"); // GMT+1 without DST

    // Mount LittleFS filesystem
    if (!LittleFS.begin(true)) {
        Serial.println("Error: LittleFS mount failed!");
    } else {
        if (m_usbDebug) Serial.println("LittleFS mounted successfully.");
    }

    // Allocate memory for the MSC disk
    msc_disk = (uint8_t *)heap_caps_malloc(DISK_SIZE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (msc_disk == nullptr) {
      Serial.println("Error in memory allocation for MSC disk!");
      while (1);
    }
    // Zero entire disk buffer
    memset(msc_disk, 0, DISK_SIZE_BYTES);

    // Initialize FAT12 filesystem on the disk buffer
    // use a reasonable number of root entries (e.g. 64 or 128)
    if (!FAT.begin(msc_disk, DISK_SECTORS, DISK_SECTOR_SIZE, "ESP32MSC", 64))
    {
        Serial.println("FAT12 initialization failed!");
        while (1);
    } else {
        if (m_usbDebug) Serial.println("FAT12 initialized successfully.");
    }

#ifdef ENABLE_DEMO_FILES
    // Wipe existing LittleFS partition
    wipeStoragePartition();
    if (m_usbDebug) Serial.println("LittleFS partition wiped successfully.");

    // Initialize file entries
    for (int i = 0; i < IDX_COUNT; ++i) {
        const StorageHandler::VF& file = StorageHandler::m_files[i];
        String pfname = "/" + String(to83Filename(file.name83));
        
        if (LittleFS.exists(pfname))
            continue; // File already exists in LittleFS

        Serial.printf("Creating demo file: %s\r\n", pfname.c_str());

        if (file.type == 'b') {
            std::vector<uint8_t> buffer(file.size, 0xF0); // dummy data
            File lf = LittleFS.open(pfname, FILE_WRITE);
            if (lf) {
                lf.write((const uint8_t*)buffer.data(), buffer.size());
                lf.close();
                if (m_usbDebug) Serial.printf("Saved %s -> LittleFS (%u bytes).\r\n", pfname.c_str(), (unsigned)buffer.size());
            } else {
                Serial.printf("Error: cannot open %s for writing in LittleFS.\r\n", pfname.c_str());
            }
        } else {
            // Text file: write default content to LittleFS
            const char* msg = file.text;
            if (msg) {
                File lf = LittleFS.open(pfname, FILE_WRITE);
                if (lf) {
                    lf.write((const uint8_t*)msg, strlen(msg));
                    lf.close();
                    Serial.printf("Saved %s -> LittleFS (%u bytes).\r\n", pfname.c_str(), (unsigned)strlen(msg));
                } else {
                    if (m_usbDebug) Serial.printf("Error: cannot open %s for writing in LittleFS.\r\n", pfname.c_str());
                }
            }
        }
    }
#endif

    // If not write-protected, sync files from LittleFS to FAT12
    if (!write_protect) {
      // Synchronize files from LittleFS to FAT16
      syncStorageToFat();
    }

    // Initialize USB MSC
    USB.onEvent(_usbEventCallback);
    MSC.vendorID("ESP32-S3");       //max 8 chars
    MSC.productID("USBFAT");        //max 16 chars
    MSC.productRevision("1.0");     //max 4 chars
    MSC.onStartStop(_onStartStop);
    MSC.onRead(_onRead);
    MSC.onWrite(_onWrite);
    // Set media present to true to avoid SCSI sense errors
    // MSC.mediaPresent(true);
    // Start MSC with the disk buffer
    if (!MSC.begin(DISK_SIZE_BYTES / DISK_SECTOR_SIZE, DISK_SECTOR_SIZE)) {
        Serial.println("MSC.begin failed");
        return false;
    }

    if (m_usbDebug) Serial.printf("MSC initialized: %lu sectors x %uB (FAT12)\r\n",
                  (unsigned long)DISK_SIZE_BYTES / DISK_SECTOR_SIZE, (unsigned)DISK_SECTOR_SIZE);

    USB.begin();
    delay(300);

    // // Free FAT buffer
    // heap_caps_free(msc_disk);

    m_initialized = true;
    return true;
}

// Debug/Utils
void StorageHandler::dumpSector(uint32_t lba, uint32_t count) {
    if (count == 0) return;
    if (count > 4) count = 4;

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t L = lba + i;
        Serial.printf("— LBA %lu —\r\n", (unsigned long)L);
        size_t base = (size_t)L * DISK_SECTOR_SIZE;
        for (int r = 0; r < DISK_SECTOR_SIZE; r += 16) {
            Serial.printf("%04X: ", r);
            for (int c = 0; c < 16; ++c) Serial.printf("%02X ", msc_disk[base + r + c]);
            Serial.print("  ");
            for (int c = 0; c < 16; ++c) {
                char ch = msc_disk[base + r + c];
                Serial.print((ch >= 32 && ch < 127) ? ch : '.');
            }
            Serial.println();
        }
    }
}

bool StorageHandler::selfTestMSC(uint32_t lba) {
    Serial.printf("selfTestMSC LBA=%lu first 16 bytes: ", (unsigned long)lba);
    for (int i = 0; i < 16; ++i) Serial.printf("%02X ", msc_disk[lba * DISK_SECTOR_SIZE + i]);
    Serial.println();
    return true;
}

// Storage control API
bool StorageHandler::readStorageFile(const char* filename83, std::vector<uint8_t>& out) {
    // Check if file exists
    String fpath = "/" + to83Filename(filename83); // ensure valid 8.3 filename
    if (!LittleFS.exists(fpath)) return false;
    
    if (m_usbDebug) Serial.printf("Reading file: %s\r\n", fpath.c_str());

    // Open file for reading
    File file = LittleFS.open(fpath, FILE_READ);
    if (!file || file.isDirectory()) {
        Serial.printf("Error durring %s file open.\r\n", fpath.c_str());
        return false;
    }

    // Read entire file into vector
    out.clear();
    out.reserve(file.size()); // allocate the correct size
    while (file.available()) {
        out.push_back(file.read());
    }

    file.close();
    
    // if (m_usbDebug) Serial.printf("Read %u bytes from %s\r\n", (unsigned)out.size(), filename83);

    return true;
}

bool StorageHandler::writeStorageFile(const char* filename83, const uint8_t* data, size_t size) {
    // Open file for writeing
    String fpath = "/" + to83Filename(filename83); // ensure valid 8.3 filename

    if (m_usbDebug) Serial.printf("Reading file: %s\r\n", fpath.c_str());

    File file = LittleFS.open(fpath, FILE_WRITE);
    if (!file || file.isDirectory()) {
        Serial.printf("Error during %s file open.\r\n", fpath.c_str());
        return false;
    }
    // Write entire buffer to file
    size_t written = file.write(data, size);
    file.close();

    if (written != size) {
        Serial.printf("Only %u bytes on %u correctly written in %s\r\n", (unsigned)written, (unsigned)size, filename83);
        return false;
    }

    // if (m_usbDebug) Serial.printf("Wrote %u bytes to %s\r\n", (unsigned)written, filename83);

    // Sync files from LittleFS to FAT12
    return syncStorageToFat();
}

// Streaming writer
bool StorageHandler::startStorageWrite(const char* filename, size_t totalSize) {
    if (m_streamFile) {
        m_streamFile.close();
    }

    if (!filename || strlen(filename) == 0) {
        Serial.println("startStorageWrite: invalid filename");
        return false;
    }

    String fpath = "/" + to83Filename(filename); // ensure valid 8.3 filename
    m_currentPath = String(fpath);

    m_streamFile = LittleFS.open(m_currentPath, FILE_WRITE);
    if (!m_streamFile) {
        Serial.printf("startStorageWrite: failed to open %s\r\n", m_currentPath.c_str());
        return false;
    }

    m_streamTotal = totalSize;
    m_streamWritten = 0;

    if (m_usbDebug) Serial.printf("startStorageWrite: %s (expected %u bytes)\r\n", 
                  m_currentPath.c_str(), (unsigned)totalSize);
    
    if (m_events) m_events->queueEvent(EventManager::kEventUser0, 1004); // EVT_MSC_WRITE_BEGIN
    return true;
}

bool StorageHandler::writeStorageChunk(const uint8_t* data, size_t len) {
    if (!m_streamFile) {
        Serial.println("writeStorageChunk: no open file");
        return false;
    }

    size_t written = m_streamFile.write(data, len);
    m_streamWritten += written;

    if (written != len) {
        Serial.printf("writeStorageChunk: partial write (%u/%u)\r\n", 
                      (unsigned)written, (unsigned)len);
        return false;
    }

    // if (m_usbDebug) Serial.printf("writeStorageChunk: %s wrote %u bytes (%u/%u)\r\n", 
    //               m_currentPath.c_str(), (unsigned)written, (unsigned)m_streamWritten, (unsigned)m_streamTotal);

    return true;
}

bool StorageHandler::finishStorageWrite(bool commit) {
    if (!m_streamFile) {
        Serial.println("finishStorageWrite: no open file");
        return false;
    }

    m_streamFile.close();

    if (commit) {
        File f = LittleFS.open(m_currentPath, FILE_READ);
        if (!f) {
            Serial.println("finishStorageWrite: failed to reopen file for size check");
            return false;
        }
        size_t finalSize = f.size();
        f.close();

        if (m_usbDebug) Serial.printf("finishStorageWrite: %s final size=%u (expected=%u)\r\n",
                      m_currentPath.c_str(), (unsigned)finalSize, (unsigned)m_streamTotal);

        if (m_events) m_events->queueEvent(EventManager::kEventUser0, 1005); // EVT_MSC_WRITE_END
        
        // Sync files from LittleFS to FAT12
        return syncStorageToFat();
    } else {
        Serial.println("finishStorageWrite: commit=false, discarding changes");
        return false;
    }
}

// Storage control (LittleFS/FAT12)
bool StorageHandler::wipeStoragePartition() {
    if (m_usbDebug) Serial.println("Wiping local storage...");
    LittleFS.format();
    if (m_usbDebug) Serial.println("Local storage wiped.");
    return true;
}

bool StorageHandler::syncStorageToFat() {
    // Opens root directory of LittleFS
    MSC.mediaPresent(false);

    // Opens root directory of LittleFS
    File root = LittleFS.open("/");

    // Check if root opened successfully
    if (!root) {
        Serial.println("Failed to open LittleFS root.");
        return false;
    }

    // Check if root is a directory
    if (!root.isDirectory()) {
        Serial.println("LittleFS root is not a directory.");
        root.close();
        return false;
    }

    // Iterate over all files in LittleFS and copy them to FAT
    File file = root.openNextFile();
    while (file) {
        String fname = String(file.name()); if (fname.startsWith("/")) fname = fname.substring(1);
        size_t fsize = file.size();
        if (m_usbDebug) Serial.printf("Found LittleFS file: %s (%u bytes)\r\n", fname.c_str(), (unsigned)fsize);

        // Read entire file into buffer
        std::vector<uint8_t> buf;
        buf.resize(fsize ? fsize : 1);
        if (fsize) {
            size_t read = file.read(buf.data(), fsize);
            if (read != fsize) {
                Serial.printf("Warning: read %u of %u bytes from %s\r\n", (unsigned)read, (unsigned)fsize, fname.c_str());
            }
        }

        // Close current file
        file.close();

        // Write to FAT filesystem
        if (!FAT.writeFile(fname.c_str(), buf.data(), fsize)) {
            Serial.printf("Error: cannot write %s into FAT image.\r\n", fname.c_str());
        } else {
            if (m_usbDebug) Serial.printf("Copied %s -> FAT image\r\n", fname.c_str());
        }

        // Move to next file
        file = root.openNextFile();
    }

    // Close root directory
    root.close();
    MSC.mediaPresent(true);
    return true;
}

// MSC callback handlers
int32_t StorageHandler::_onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    // if (m_usbDebug) Serial.printf("MSC READ: lba: %lu, offset: %lu, bufsize: %lu\r\n", lba, offset, bufsize);
    memcpy(buffer, msc_disk + (lba * DISK_SECTOR_SIZE) + offset, bufsize);
    return bufsize;
}

int32_t StorageHandler::_onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    // if (m_usbDebug) Serial.printf("MSC WRITE: lba: %lu, offset: %lu, bufsize: %lu, 0x%02X\r\n", lba, offset, bufsize);
    FAT.checkFileOps(lba, offset, buffer, msc_disk + (lba * DISK_SECTOR_SIZE), bufsize, 
    [](FileOpType op, const char* pname, uint32_t psize, const char* nname, uint32_t nsize) {
        if (op == FileOpType::FILE_DELETE) {
            if (m_usbDebug) Serial.printf("Deleted file: %s (%lu bytes)\r\n", pname, psize);
            String path = "/" + String(pname);
            if (LittleFS.exists(path)) {
                if (!LittleFS.remove(path)) {
                    Serial.printf("Error to remove %s from LittleFS\r\n", path.c_str());
                }
            }
        }
    });
    memcpy(msc_disk + (lba * DISK_SECTOR_SIZE) + offset, buffer, bufsize);
    return bufsize;
}

bool StorageHandler::_onStartStop(uint8_t power_condition, bool start, bool load_eject) {
    // if (m_usbDebug) Serial.printf("MSC START/STOP: power: %u, start: %u, eject: %u\r\n", power_condition, start, load_eject);
    return true;
}

void StorageHandler::_usbEventCallback(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
  if (event_base == ARDUINO_USB_EVENTS) {
    arduino_usb_event_data_t *data = (arduino_usb_event_data_t *)event_data;
    switch (event_id) {
      case ARDUINO_USB_STARTED_EVENT: write_protect = true;  if (m_usbDebug) Serial.println("USB PLUGGED"); break;
      case ARDUINO_USB_STOPPED_EVENT: write_protect = false; if (m_usbDebug) Serial.println("USB UNPLUGGED"); break;
      case ARDUINO_USB_SUSPEND_EVENT: if (m_usbDebug) Serial.printf("USB SUSPENDED: remote_wakeup_en: %u\r\n", data->suspend.remote_wakeup_en); break;
      case ARDUINO_USB_RESUME_EVENT:  if (m_usbDebug) Serial.println("USB RESUMED"); break;
      default: break;
    }
  }
}
