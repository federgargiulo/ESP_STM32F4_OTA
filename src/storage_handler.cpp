#include "storage_handler.h"
#include <Arduino.h>
#include <string.h>
#include <algorithm>
#include <EventManager.h> // per queueEvent/kEventUser0

// Definizione dell'oggetto MSC (era solo dichiarato nella header)
USBMSC MSC;

// ===== static member definitions =====
bool          StorageHandler::m_initialized   = false;
bool          StorageHandler::m_usbDebug      = false;
EventManager* StorageHandler::m_events        = nullptr;

StorageHandler::VF StorageHandler::m_files[IDX_COUNT] = {
    { "APP     BIN", 0, 0 },
    { "README  TXT", 0, 0 },
    { "STATO   TXT", 0, 0 },
    { "VERSION TXT", 0, 0 }
};

uint8_t StorageHandler::m_secBuf[SECTOR_SIZE];
File    StorageHandler::m_streamFile;
int8_t  StorageHandler::m_streamFileIdx = -1;
size_t  StorageHandler::m_streamTotal   = 0;
size_t  StorageHandler::m_streamWritten = 0;
// ===== helpers =====

static inline uint32_t min_u32(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void toUpper83(const char* in11, char out11[12]) {
    for (int i = 0; i < 11; ++i) {
        char c = in11[i];
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        out11[i] = c;
    }
    out11[11] = '\0';
}
static String pathFor83(const char name83[11]) {
    String s;
    for (int i = 0; i < 11; ++i) s += (char)name83[i];
    s.replace(" ", "_");
    return "/vfs_" + s + ".bin";
}

bool StorageHandler::begin() {
    Serial.println("🔧 StorageHandler::begin() - USB MSC FAT16 statico (RO)");

    if (!LittleFS.begin(true)) {
        Serial.println("❌ ERROR: LittleFS init failed");
        return false;
    }
    Serial.println("✅ LittleFS initialized");

    // Inizializza contenuti default su LittleFS
    // README
    {
        String p = pathFor83(m_files[IDX_README].name83);
        if (!LittleFS.exists(p)) {
            String readme =
                "ESP32-S3 Virtual FAT16 (Read-Only to Host)\n"
                "APP.BIN will appear here after OTA download.\n";
            File f = LittleFS.open(p, "w");
            if (f) { f.write((const uint8_t*)readme.c_str(), readme.length()); f.close(); }
        }
        File f = LittleFS.open(p, "r");
        m_files[IDX_README].size = f ? f.size() : 0;
        if (f) f.close();
    }
    // STATO
    {
        String p = pathFor83(m_files[IDX_STATO].name83);
        String status = "Device Status: OK\n";
        File f = LittleFS.open(p, "w");
        if (f) { f.write((const uint8_t*)status.c_str(), status.length()); f.close(); }
        f = LittleFS.open(p, "r");
        m_files[IDX_STATO].size = f ? f.size() : 0;
        if (f) f.close();
    }
    // VERSION
    {
        String p = pathFor83(m_files[IDX_VERSION].name83);
        if (!LittleFS.exists(p)) {
            String ver = "VERSION=0.0\n";
            File f = LittleFS.open(p, "w");
            if (f) { f.write((const uint8_t*)ver.c_str(), ver.length()); f.close(); }
        }
        File f = LittleFS.open(p, "r");
        m_files[IDX_VERSION].size = f ? f.size() : 0;
        if (f) f.close();
    }
    // APP.BIN opzionale: evita log di errore se assente
    {
        String p = pathFor83(m_files[IDX_APP_BIN].name83);
        if (LittleFS.exists(p)) {
            File f = LittleFS.open(p, "r");
            m_files[IDX_APP_BIN].size = f ? f.size() : 0;
            if (f) f.close();
        } else {
            m_files[IDX_APP_BIN].size = 0;
        }
    }

    _rebuildLayout();

    // Configura USB MSC
    MSC.vendorID("ESP32-S3");
    MSC.productID("StaticFAT");
    MSC.productRevision("1.0");
    MSC.onRead(_onRead);
    MSC.onWrite(_onWrite);
    MSC.onStartStop(_onStartStop);
    // Se disponibile: MSC.setReadOnly(true);
    MSC.mediaPresent(true);

    if (!MSC.begin(VDISK_SECTORS, SECTOR_SIZE)) {
        Serial.println("❌ MSC.begin failed");
        return false;
    }
    Serial.printf("✅ MSC initialized: %lu sectors x %uB (FAT16)\n",
                  (unsigned long)VDISK_SECTORS, (unsigned)SECTOR_SIZE);

    USB.begin();
    delay(300);

    m_initialized = true;
    return true;
}

void StorageHandler::service() {
    // no-op
}

void StorageHandler::dumpSector(uint32_t lba, uint32_t count) {
    if (count == 0) return;
    if (count > 4) count = 4;

    for (uint32_t i = 0; i < count; ++i) {
        memset(m_secBuf, 0, SECTOR_SIZE);

        uint32_t L = lba + i;
        if (L == 0) {
            _genMBR(m_secBuf);
        } else if (L == PARTITION_LBA_START) {
            _genBoot(m_secBuf);
        } else if (L >= FAT_LBA_START && L < FAT_LBA_START + (NUM_FATS * SECTORS_PER_FAT)) {
            _genFAT(L - FAT_LBA_START, m_secBuf);
        } else if (L >= ROOT_LBA_START && L < ROOT_LBA_START + ROOT_DIR_SECTORS) {
            _genRoot(L - ROOT_LBA_START, m_secBuf);
        } else {
            _genData(L, m_secBuf);
        }

        Serial.printf("— LBA %lu —\n", (unsigned long)L);
        for (int r = 0; r < SECTOR_SIZE; r += 16) {
            Serial.printf("%04X: ", r);
            for (int c = 0; c < 16; ++c) Serial.printf("%02X ", m_secBuf[r + c]);
            Serial.print("  ");
            for (int c = 0; c < 16; ++c) {
                char ch = m_secBuf[r + c];
                Serial.print((ch >= 32 && ch < 127) ? ch : '.');
            }
            Serial.println();
        }
    }
}

bool StorageHandler::selfTestMSC(uint32_t lba) {
    memset(m_secBuf, 0, SECTOR_SIZE);
    if (lba == 0) _genMBR(m_secBuf);
    else if (lba == PARTITION_LBA_START) _genBoot(m_secBuf);
    else if (lba >= FAT_LBA_START && lba < FAT_LBA_START + (NUM_FATS * SECTORS_PER_FAT))
        _genFAT(lba - FAT_LBA_START, m_secBuf);
    else if (lba >= ROOT_LBA_START && lba < ROOT_LBA_START + ROOT_DIR_SECTORS)
        _genRoot(lba - ROOT_LBA_START, m_secBuf);
    else _genData(lba, m_secBuf);

    Serial.printf("🔧 selfTestMSC LBA=%lu first 16 bytes: ", (unsigned long)lba);
    for (int i = 0; i < 16; ++i) Serial.printf("%02X ", m_secBuf[i]);
    Serial.println();
    return true;
}

bool StorageHandler::addFileToUSB(const char* filename83, const uint8_t* data, size_t size) {
    if (!filename83 || strlen(filename83) != 11) return false;
    char name[12]; toUpper83(filename83, name);

    int idx = -1;
    for (int i = 0; i < IDX_COUNT; ++i) {
        if (strncmp(name, m_files[i].name83, 11) == 0) { idx = i; break; }
    }
    if (idx < 0) { Serial.printf("❌ addFileToUSB: '%s' non supportato\n", name); return false; }

    String p = pathFor83(name);
    File f = LittleFS.open(p, "w");
    if (!f) { Serial.printf("❌ LittleFS open(w) failed: %s\n", p.c_str()); return false; }
    size_t w = f.write(data, size);
    f.close();
    if (w != size) { Serial.printf("❌ LittleFS write short: %u/%u\n", (unsigned)w, (unsigned)size); return false; }

    m_files[idx].size = size;
    _rebuildLayout();
    Serial.printf("✅ addFileToUSB: %s size=%u\n", name, (unsigned)size);
    return true;
}

bool StorageHandler::startUSBFileWrite(const char* filename83, size_t totalSize) {
    if (m_streamFile) m_streamFile.close();
    m_streamFileIdx  = -1;
    m_streamTotal    = totalSize;
    m_streamWritten  = 0;

    if (!filename83 || strlen(filename83) != 11) return false;
    char name[12]; toUpper83(filename83, name);

    int idx = -1;
    for (int i = 0; i < IDX_COUNT; ++i) {
        if (strncmp(name, m_files[i].name83, 11) == 0) { idx = i; break; }
    }
    if (idx < 0) { Serial.printf("❌ startUSBFileWrite: '%s' non supportato\n", name); return false; }

    String p = pathFor83(name);
    m_streamFile = LittleFS.open(p, "w");
    if (!m_streamFile) { Serial.printf("❌ LittleFS open(w) failed: %s\n", p.c_str()); return false; }
    m_streamFileIdx = idx;

    Serial.printf("🚚 startUSBFileWrite: %s (%u bytes)\n", name, (unsigned)totalSize);
    if (m_events) m_events->queueEvent(EventManager::kEventUser0, 1004); // EVT_MSC_WRITE_BEGIN
    return true;
}

bool StorageHandler::writeUSBFileChunk(const uint8_t* data, size_t len) {
    if (!m_streamFile) return false;
    size_t w = m_streamFile.write(data, len);
    m_streamWritten += w;
    if (m_usbDebug && (m_streamWritten % (32*1024) < len)) {
        Serial.printf("✏️ writeUSBFileChunk: written=%u/%u\n",
                      (unsigned)m_streamWritten, (unsigned)m_streamTotal);
    }
    return w == len;
}

bool StorageHandler::finishUSBFileWrite(bool commit) {
    if (!m_streamFile) return false;
    m_streamFile.close();

    bool ok = true;
    if (commit && m_streamFileIdx >= 0) {
        String p = pathFor83(m_files[m_streamFileIdx].name83);
        File f = LittleFS.open(p, "r");
        if (f) { m_files[m_streamFileIdx].size = f.size(); f.close(); }
        _rebuildLayout();
        Serial.printf("✅ finishUSBFileWrite: %s final size=%u\n",
                      m_files[m_streamFileIdx].name83, (unsigned)m_files[m_streamFileIdx].size);
    } else {
        Serial.println("⚠️ finishUSBFileWrite: commit=false, keeping previous file");
        ok = false;
    }

    if (m_events) m_events->queueEvent(EventManager::kEventUser0, 1005); // EVT_MSC_WRITE_END
    m_streamFileIdx = -1; m_streamTotal = 0; m_streamWritten = 0;
    return ok;
}

bool StorageHandler::readFileFromUSB(const char* filename83, String& outContent) {
    outContent = "";
    if (!filename83 || strlen(filename83) != 11) return false;
    char name[12]; toUpper83(filename83, name);
    String p = pathFor83(name);
    if (!LittleFS.exists(p)) return false;
    File f = LittleFS.open(p, "r");
    if (!f) return false;
    outContent.reserve(f.size() + 1);
    while (f.available()) {
        char buf[128];
        size_t r = f.readBytes(buf, sizeof(buf));
        outContent.concat(String(buf).substring(0, r));
    }
    f.close();
    return true;
}

// ==== CALLBACKS MSC ====

int32_t StorageHandler::_onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    if (!m_initialized || bufsize == 0 || offset >= SECTOR_SIZE) return -1;
    uint8_t* out = (uint8_t*)buffer;
    memset(m_secBuf, 0, SECTOR_SIZE);

    if (lba == 0) _genMBR(m_secBuf);
    else if (lba == PARTITION_LBA_START) _genBoot(m_secBuf);
    else if (lba >= FAT_LBA_START && lba < FAT_LBA_START + (NUM_FATS * SECTORS_PER_FAT))
        _genFAT(lba - FAT_LBA_START, m_secBuf);
    else if (lba >= ROOT_LBA_START && lba < ROOT_LBA_START + ROOT_DIR_SECTORS)
        _genRoot(lba - ROOT_LBA_START, m_secBuf);
    else _genData(lba, m_secBuf);

    uint32_t n = min_u32(bufsize, SECTOR_SIZE - offset);
    memcpy(out, m_secBuf + offset, n);

    if (m_usbDebug) {
        static uint32_t cnt = 0;
        if (++cnt <= 8 || (cnt % 128) == 0) {
            Serial.printf("[MSC] R lba=%lu off=%lu len=%lu\n",
                          (unsigned long)lba, (unsigned long)offset, (unsigned long)bufsize);
        }
    }
    return (int32_t)n;
}

int32_t StorageHandler::_onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    (void)lba; (void)offset; (void)buffer;
    if (!m_initialized) return -1;
    // Host writes ignorate per stabilità (RO)
    if (m_usbDebug) {
        static uint32_t cntw = 0;
        if (++cntw <= 8 || (cntw % 128) == 0) {
            Serial.printf("[MSC] W lba=%lu off=%lu len=%lu (ignored)\n",
                          (unsigned long)lba, (unsigned long)offset, (unsigned long)bufsize);
        }
    }
    return (int32_t)bufsize;
}

bool StorageHandler::_onStartStop(uint8_t /*lun*/, bool start, bool /*load_eject*/) {
    if (m_usbDebug) Serial.printf("[MSC] StartStop: start=%d\n", start);
    return true;
}

// ==== GENERAZIONE SETTORI ====

void StorageHandler::_genMBR(uint8_t* sec) {
    memset(sec, 0, SECTOR_SIZE);
    sec[446 + 0] = 0x80;            // bootable
    sec[446 + 4] = 0x06;            // FAT16 CHS
    uint32_t lbaStart = PARTITION_LBA_START;
    memcpy(sec + 446 + 8,  &lbaStart, 4);
    uint32_t partSectors = PARTITION_SECTORS;
    memcpy(sec + 446 + 12, &partSectors, 4);
    sec[510] = 0x55; sec[511] = 0xAA;
}

void StorageHandler::_genBoot(uint8_t* sec) {
    memset(sec, 0, SECTOR_SIZE);
    sec[0] = 0xEB; sec[1] = 0x3C; sec[2] = 0x90;
    memcpy(sec + 3, "MSDOS5.0", 8);

    uint16_t bps = SECTOR_SIZE;        memcpy(sec + 11, &bps, 2);
    sec[13] = SECTORS_PER_CLUSTER;
    uint16_t rsvd = RESERVED_SECTORS;  memcpy(sec + 14, &rsvd, 2);
    sec[16] = NUM_FATS;
    uint16_t rootEnt = ROOT_DIR_ENTRIES; memcpy(sec + 17, &rootEnt, 2);
    uint16_t totSec16 = PARTITION_SECTORS; memcpy(sec + 19, &totSec16, 2);
    sec[21] = MEDIA_DESCRIPTOR;
    uint16_t spf = SECTORS_PER_FAT;    memcpy(sec + 22, &spf, 2);
    uint16_t spt = SECTORS_PER_TRACK;  memcpy(sec + 24, &spt, 2);
    uint16_t heads = NUM_HEADS;        memcpy(sec + 26, &heads, 2);
    uint32_t hidden = 0;               memcpy(sec + 28, &hidden, 4);

    sec[36] = 0x80; sec[38] = 0x29;
    sec[39] = 0x12; sec[40] = 0x34; sec[41] = 0x56; sec[42] = 0x78;
    memcpy(sec + 43, "ESP32-S3   ", 11);
    memcpy(sec + 54, "FAT16   ", 8);

    sec[510] = 0x55; sec[511] = 0xAA;
}

void StorageHandler::_genFAT(uint32_t fatSectorIndex, uint8_t* sec) {
    memset(sec, 0, SECTOR_SIZE);
    if (fatSectorIndex == 0) {
        sec[0] = MEDIA_DESCRIPTOR; sec[1] = 0xFF; sec[2] = 0xFF; sec[3] = 0xFF;
        sec[4] = 0xFF; sec[5] = 0xFF; // cluster 1 = EOC
    }
    auto putEntry = [&](uint16_t cluster, uint16_t value) {
        uint32_t entryOffset = cluster * 2;
        uint32_t sectorOfEntry = entryOffset / SECTOR_SIZE;
        if (sectorOfEntry != fatSectorIndex) return;
        uint32_t offInSector = entryOffset % SECTOR_SIZE;
        sec[offInSector + 0] = value & 0xFF;
        sec[offInSector + 1] = (value >> 8) & 0xFF;
    };

    for (int i = 0; i < IDX_COUNT; ++i) {
        if (m_files[i].firstCluster == 0) continue;
        uint16_t fc = m_files[i].firstCluster;
        uint32_t need = _clustersNeeded(m_files[i].size);
        if (need == 0) need = 1;
        for (uint32_t j = 0; j < need; ++j) {
            uint16_t cur = fc + (uint16_t)j;
            uint16_t next = (j == need - 1) ? 0xFFFF : (uint16_t)(cur + 1);
            putEntry(cur, next);
        }
    }
}

void StorageHandler::_genRoot(uint32_t dirSectorIndex, uint8_t* sec) {
    memset(sec, 0, SECTOR_SIZE);
    uint32_t entryBase = dirSectorIndex * (SECTOR_SIZE / 32);
    for (uint32_t e = 0; e < (SECTOR_SIZE / 32); ++e) {
        uint32_t idx = entryBase + e;
        if (idx >= IDX_COUNT) break;

        const VF& vf = m_files[idx];
        // Mostra anche file size=0 come entry valida, cluster 0
        uint8_t* de = sec + (e * 32);
        memcpy(de + 0, vf.name83, 11);
        de[11] = 0x20; // Archive
        // Time/Date dummy
        de[14] = 0x00; de[15] = 0x00;
        de[16] = 0x21; de[17] = 0x4E;
        de[18] = 0x21; de[19] = 0x4E;
        de[22] = 0x00; de[23] = 0x00;
        de[24] = 0x21; de[25] = 0x4E;
        uint16_t fc = vf.firstCluster; // 0 se size=0
        de[26] = fc & 0xFF; de[27] = (fc >> 8) & 0xFF;
        uint32_t sz = vf.size;
        de[28] = (sz >> 0) & 0xFF;
        de[29] = (sz >> 8) & 0xFF;
        de[30] = (sz >> 16) & 0xFF;
        de[31] = (sz >> 24) & 0xFF;
    }
}

void StorageHandler::_genData(uint32_t lba, uint8_t* sec) {
    memset(sec, 0, SECTOR_SIZE);
    if (lba < DATA_LBA_START) return;

    uint32_t dataSector = lba - DATA_LBA_START;
    uint32_t cluster = (dataSector / SECTORS_PER_CLUSTER) + 2;

    for (int i = 0; i < IDX_COUNT; ++i) {
        const VF& vf = m_files[i];
        if (vf.firstCluster == 0 && vf.size == 0) continue;
        uint32_t need = _clustersNeeded(vf.size);
        if (need == 0) need = 1;
        if (cluster >= vf.firstCluster && cluster < vf.firstCluster + need) {
            uint32_t clusterOffset = cluster - vf.firstCluster;
            uint32_t fileOffset = clusterOffset * (SECTORS_PER_CLUSTER * SECTOR_SIZE);
            String p = pathFor83(vf.name83);
            File f = LittleFS.open(p, "r");
            if (f) {
                f.seek(fileOffset, SeekSet);
                (void)f.read(sec, SECTOR_SIZE);
                f.close();
            }
            return;
        }
    }
}

uint32_t StorageHandler::_clustersNeeded(uint32_t size) {
    uint32_t bytesPerCluster = SECTORS_PER_CLUSTER * SECTOR_SIZE;
    return (size + bytesPerCluster - 1) / bytesPerCluster;
}

void StorageHandler::_rebuildLayout() {
    uint16_t nextCluster = 2;
    for (int i = 0; i < IDX_COUNT; ++i) {
        uint32_t need = _clustersNeeded(m_files[i].size);
        if (need == 0) {
            m_files[i].firstCluster = 0; // size=0 -> nessun cluster
        } else {
            m_files[i].firstCluster = nextCluster;
            nextCluster += (uint16_t)need;
        }
    }
    if (m_usbDebug) {
        Serial.println("📐 Layout clusters:");
        for (int i = 0; i < IDX_COUNT; ++i) {
            Serial.printf("  %-11.11s: size=%u, first=%u, clusters=%u\n",
                          m_files[i].name83, (unsigned)m_files[i].size,
                          m_files[i].firstCluster, (unsigned)_clustersNeeded(m_files[i].size));
        }
    }
}

bool StorageHandler::_readFileData83(const char name83[11], uint32_t offset, uint8_t* out, uint32_t len) {
    String p = pathFor83(name83);
    if (!LittleFS.exists(p)) return false;
    File f = LittleFS.open(p, "r");
    if (!f) return false;
    f.seek(offset, SeekSet);
    size_t rd = f.read(out, len);
    f.close();
    return rd == len;
}

// Compatibility method for existing code - clears virtual files
bool StorageHandler::wipeUsbPartition(uint32_t bytes) {
    (void)bytes; // Not used in static FAT16 implementation

    Serial.println("🧹 Wiping virtual USB files...");

    // Clear all virtual file contents but keep structure
    for (int i = 0; i < IDX_COUNT; ++i) {
        String p = pathFor83(m_files[i].name83);
        if (LittleFS.exists(p)) {
            LittleFS.remove(p);
        }
        m_files[i].size = 0;
        m_files[i].firstCluster = 0;
    }

    // Rebuild layout with empty files
    _rebuildLayout();

    Serial.println("✅ Virtual USB files cleared");
    return true;
}