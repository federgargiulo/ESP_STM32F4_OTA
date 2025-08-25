#include "storage_handler.h"


bool StorageHandler::begin()
    {
    // this->eventManager->queueEvent(EventManager::kEventUser0, STORAGE_INIT_START);
    // Initialize LittleFS
    if (!LittleFS.begin(true))
        {
        Serial.println("❌ ERROR: LittleFS init failed");
        return false;
        }
    Serial.println("✅ LittleFS initialized");

    // Open or create the backend file

    // --- forced removal of storage file
    // if (LittleFS.exists(STORAGE_FILENAME)) {
    //     LittleFS.remove(STORAGE_FILENAME);
    //     Serial.println("🗑️ Old storage file removed");
    //     }

    // storageFile = LittleFS.open(STORAGE_FILENAME, "r+");
    File storageFile = LittleFS.open(STORAGE_FILENAME, "r+");
    if (!storageFile || !storageFile.size()) {
        Serial.println("⚠️ Storage file not found. Creating new one...");
        // if (LittleFS.exists(STORAGE_FILENAME)) {
        //     LittleFS.remove(STORAGE_FILENAME);
        //     Serial.println("🗑️ Old storage file removed");
        //     }
        storageFile = LittleFS.open(STORAGE_FILENAME, "w");
        if (storageFile) {
            // Pre-allocate 1MB
            Serial.printf("seeking at %d\n", STORAGE_SECTORS * SECTOR_SIZE - 1);
            storageFile.seek(STORAGE_SECTORS * SECTOR_SIZE - 1);
            storageFile.write(0x00);
            storageFile.close();
            // Reopen for R/W
            storageFile = LittleFS.open(STORAGE_FILENAME, "r+");
            }
        }

    if (!storageFile)
        {
        Serial.println("❌ ERROR: Failed to create/open storage file");
        return false;
        }

    Serial.printf("👉 Storage file size: %d bytes\n", storageFile.size());

    // Check if already formatted as FAT16 (check sector 0 + partition)
    uint8_t testBuf[512];
    storageFile.seek(0);
    storageFile.read(testBuf, 512);

    // Check if already formatted
    bool isFormatted = _isValidFAT16(storageFile);
    // bool isFormatted = false;
    storageFile.close();
    if (!isFormatted) {
        Serial.println("⚠️  No valid FAT16 found. Formatting...");
        _formatStorageAsFAT16();
        Serial.println("✅ Formatting complete.");
        }
    else
        Serial.println("👉 Valid FAT16 volume detected. Skipping format.");


    // ---- FAT16 file creation test
    // String testBuffer = "this is just a test! Hello world!!";
    // uint32_t bytesWritten = 0;
    // writeFile(storageFile, "HELLO   TXT", (uint8_t*)testBuffer.c_str(), testBuffer.length(), &bytesWritten);
    // Serial.printf("@@@ written test file with size %d on storage\n", bytesWritten);
    // ----

    // Setup MSC callbacks
    MSC.vendorID("ESP32-S3");
    MSC.productID("FAT16-MSC");
    MSC.productRevision("1.0");
    MSC.onRead(StorageHandler::_onRead);
    MSC.onWrite(StorageHandler::_onWrite);
    MSC.mediaPresent(true);
    MSC.onStartStop(StorageHandler::_onStartStop);

    if (!MSC.begin(STORAGE_SECTORS, SECTOR_SIZE))
        {
        Serial.println("❌ ERROR: MSC init failed");
        // storageFile.close();
        return false;
        }

    Serial.println("🔧 USB MSC starting...");
    delay(500);
    USB.begin();
    Serial.println("✅ USB MSC Ready! Plug into PC to access FAT16 drive.");
    Serial.printf("Size: %d KB (%d sectors)\n", STORAGE_SIZE_KB, STORAGE_SECTORS);

    return true;
    }


bool StorageHandler::addFileToUSB(const char* filename83, const uint8_t* data, size_t size)
    {
    Serial.printf("📁 Adding file %s to USB storage (%d bytes)\n", filename83, size);
    
    File storageFile = LittleFS.open(STORAGE_FILENAME, "r+");
    if (!storageFile) {
        Serial.println("❌ Failed to open storage file for writing");
        return false;
        }
    
    uint32_t bytesWritten;
    bool result = writeFile(storageFile, filename83, data, size, &bytesWritten);
    storageFile.close();
    
    if (result) {
        Serial.printf("✅ File %s successfully added to USB storage (%d bytes)\n", filename83, bytesWritten);
        }
    else {
        Serial.printf("❌ Failed to add file %s to USB storage\n", filename83);
        }
    
    return result;
    }


bool StorageHandler::readFileFromUSB(const char* filename83, String& content)
    {
    Serial.printf("📖 Reading file %s from USB storage\n", filename83);
    
    // For now, simplified implementation - we know VERSION.TXT is small
    // A complete implementation would parse the FAT16 directory structure
    // But for version tracking, we can use a simpler approach
    
    File storageFile = LittleFS.open(STORAGE_FILENAME, "r");
    if (!storageFile) {
        Serial.println("❌ Failed to open storage file for reading");
        return false;
        }
    
    // This is a simplified search - in a complete FAT16 implementation
    // we would parse the directory entries properly
    // For now, return false - version will be considered "empty"
    storageFile.close();
    
    content = ""; // Version not found = first time
    Serial.println("📖 File not found in USB storage (or first time)");
    return false; // This forces re-download, which is safe behavior
    }



bool StorageHandler::writeFile(File storageFile, const char* filename83, const uint8_t* buf, size_t len, uint32_t* outFileSize)
    {
    // File storageFile = LittleFS.open(STORAGE_FILENAME, "w");
    //
    uint8_t sector[SECTOR_SIZE];
    // uint32_t fatStart = 1;                   // adjust for your BPB
    // uint32_t rootDirStart = /* root dir LBA */;
    uint32_t rootDirSectors = (maxRootEntries * 32) / SECTOR_SIZE;
    // uint32_t dataStart = /* LBA where cluster 2 begins */;

    uint32_t firstCluster = 0;
    uint32_t lastCluster = 0;
    uint32_t fileSize = 0;

    // --- Step 1: find dir entry (existing or free) ---
    uint32_t dirSector = 0;
    int entryOffset = -1;
    bool foundExisting = false;
    uint16_t oldFirstCluster = 0;

    for (uint32_t s = 0; s < rootDirSectors; s++)
        {
        _readBlock(storageFile, rootDirStart + s, sector);
        for (int i = 0; i < SECTOR_SIZE; i += 32)
            {
            if (sector[i] == 0x00)
                { // free entry (never used)
                if (entryOffset == -1)
                    {
                    dirSector = s;
                    entryOffset = i;
                    }
                break; // rest are empty
                }
            if (sector[i] != 0xE5)
                {
                if (memcmp(&sector[i], filename83, 11) == 0)
                    {
                    dirSector = s;
                    entryOffset = i;
                    foundExisting = true;
                    oldFirstCluster = *(uint16_t*)&sector[i + 26];
                    break;
                    }
                }
            }
        if (entryOffset != -1) break;
        }

    if (entryOffset == -1) {
        Serial.println("No free dir entry");
        // storageFile.close();
        return false;
        }

    // --- Step 2: cleanup old clusters if overwriting ---
    if (foundExisting && oldFirstCluster >= 2)
        {
        uint16_t cl = oldFirstCluster;
        while (cl < 0xFFF8)
            {
            uint32_t fatSector = fatStart + (cl * 2) / SECTOR_SIZE;
            uint32_t offset = (cl * 2) % SECTOR_SIZE;
            _readBlock(storageFile, fatSector, sector);
            uint16_t next = *(uint16_t*)&sector[offset];
            *(uint16_t*)&sector[offset] = 0x0000; // free
            _writeBlock(storageFile, fatSector, sector);
            if (next < 2 || next >= 0xFFF8) break;
            cl = next;
            }
        }

    // --- Step 3: write new data ---
    size_t pos = 0;
    while (pos < len)
        {
        // find free cluster
        uint32_t freeCluster = 0;
        for (uint32_t cl = 2; cl < 0xFFF0; cl++)
            {
            uint32_t fatSector = fatStart + (cl * 2) / SECTOR_SIZE;
            uint32_t offset = (cl * 2) % SECTOR_SIZE;
            _readBlock(storageFile, fatSector, sector);
            uint16_t val = *(uint16_t*)&sector[offset];
            if (val == 0x0000)
                {
                freeCluster = cl;
                *(uint16_t*)&sector[offset] = 0xFFFF; // mark end
                _writeBlock(storageFile, fatSector, sector);
                break;
                }
            }
        if (freeCluster == 0)
            {
            Serial.println("No free clusters");
            return false;
            }

        // link previous cluster if needed
        if (lastCluster != 0)
            {
            uint32_t fatSector = fatStart + (lastCluster * 2) / SECTOR_SIZE;
            uint32_t offset = (lastCluster * 2) % SECTOR_SIZE;
            _readBlock(storageFile, fatSector, sector);
            *(uint16_t*)&sector[offset] = freeCluster;
            _writeBlock(storageFile, fatSector, sector);
            }

        // copy up to 512B
        size_t chunk = (len - pos > SECTOR_SIZE) ? SECTOR_SIZE : (len - pos);
        memset(sector, 0, SECTOR_SIZE);
        memcpy(sector, buf + pos, chunk);
        pos += chunk;

        // write data block (cluster = 1 sector here)
        // uint32_t sectorIndex = dataStart + (freeCluster - 2);
        uint32_t sectorIndex = DATA_START_SECTOR + (freeCluster - 2);
        _writeBlock(storageFile, sectorIndex, sector);

        if (firstCluster == 0) firstCluster = freeCluster;
        lastCluster = freeCluster;

        fileSize += chunk;
        }

    if (firstCluster == 0)
        {
        Serial.println("No data written");
        return false;
        }

    // --- Step 4: update directory entry ---
    _readBlock(storageFile, rootDirStart + dirSector, sector);

    memset(&sector[entryOffset], 0, 32);
    memcpy(&sector[entryOffset], filename83, 11); // filename
    sector[entryOffset + 11] = 0x20;              // archive attr
    *(uint16_t*)&sector[entryOffset + 26] = (uint16_t)firstCluster;
    *(uint32_t*)&sector[entryOffset + 28] = fileSize;

    _writeBlock(storageFile, rootDirStart + dirSector, sector);

    if (outFileSize) *outFileSize = fileSize;

    // storageFile.close();

    Serial.printf("File %s %s (%u bytes)\n", filename83, foundExisting ? "overwritten" : "created", fileSize);
    return true;
    }



// Callback for read operation
int32_t StorageHandler::_onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize)
    {
    if (lba >= STORAGE_SECTORS)
        {
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    // Reopen file each time
    File f = LittleFS.open(STORAGE_FILENAME, "r");
    if (!f)
        {
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    uint32_t address = (lba * SECTOR_SIZE) + offset;
    if (!f.seek(address))
        {
        f.close();
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    size_t bytesRead = f.read((uint8_t*)buffer, bufsize);
    f.close();

    if (bytesRead < bufsize)
        memset((uint8_t*)buffer + bytesRead, 0, bufsize - bytesRead);

    return bufsize;
    }

// Callback for write operation
int32_t StorageHandler::_onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    if (lba >= STORAGE_SECTORS)
        return -1;

    // Open in write mode (r+ or w)
    File f = LittleFS.open(STORAGE_FILENAME, "r+");
    if (!f)
        return -1;

    uint32_t address = (lba * SECTOR_SIZE) + offset;
    if (!f.seek(address))
        {
        f.close();
        return -1;
        }

    size_t bytesWritten = f.write(buffer, bufsize);
    f.close();

    return bytesWritten;
    }

// Start/Stop callback (required for eject/safely remove)
bool StorageHandler::_onStartStop(uint8_t lun, bool start, bool load_eject) {
    if (!start) {
        // Host wants to unmount/eject
        Serial.println("🛑 Host sent STOP command (eject)");
        // No need to close file — we open/close per access
        // Just acknowledge
        return true;
        }
    else {
        // Host wants to mount/start
        Serial.println("▶️  Host sent START command");

        // Optional: validate file exists
        if (!LittleFS.exists(STORAGE_FILENAME)) {
            Serial.println("❌ Storage file missing!");
            return false;
            }

        // You could pre-validate MBR here if needed
        File f = LittleFS.open(STORAGE_FILENAME, "r");
        if (!f) {
            Serial.println("❌ Can't open file");
            return false;
            }
        f.close();

        return true; // Allow mount
        }
    }


void StorageHandler::_formatStorageAsFAT16() {
    constexpr size_t numDataSectors = STORAGE_SECTORS - DATA_START_SECTOR;
    constexpr uint16_t numClusters = numDataSectors / 1;  // 1 sector/cluster

    uint8_t sector[SECTOR_SIZE];
    File f = LittleFS.open(STORAGE_FILENAME, "w");
    if (!f) {
        Serial.println("❌ Can't open file for formatting");
        return;
        }

    Serial.println("🔧 Formatting FAT16 with MBR");

    // --- 1. MBR (LBA 0) ---
    memset(sector, 0, SECTOR_SIZE);

    // Partition entry at offset 446
    sector[446 + 0x00] = 0x00; // Bootable = 0x80 for active, 0x00 otherwise
    sector[446 + 0x01] = 0x01; // CHS begin - Head
    sector[446 + 0x02] = 0x01; // CHS begin - Sector
    sector[446 + 0x03] = 0x00; // CHS begin - Cylinder
    sector[446 + 0x04] = 0x06; // Partition type = FAT16 (0x06)
    sector[446 + 0x05] = 0x10; // CHS end - Head (dummy)
    sector[446 + 0x06] = 0xFF; // CHS end - Sector (dummy)
    sector[446 + 0x07] = 0xFF; // CHS end - Cylinder (dummy)
    sector[446 + 0x08] = 0x01; // LBA Start
    sector[446 + 0x09] = 0x00;
    sector[446 + 0x0A] = 0x00;
    sector[446 + 0x0B] = 0x00;
    uint32_t partition_size = STORAGE_SECTORS - 1;
    sector[446 + 0x0C] = partition_size & 0xFF;
    sector[446 + 0x0D] = (partition_size >> 8) & 0xFF;
    sector[446 + 0x0E] = (partition_size >> 16) & 0xFF;
    sector[446 + 0x0F] = (partition_size >> 24) & 0xFF;

    // Boot signature
    sector[510] = 0x55;
    sector[511] = 0xAA;
    f.write(sector, SECTOR_SIZE);

    // --- 2. Boot Sector (LBA 1) ---
    memset(sector, 0, SECTOR_SIZE);
    sector[0] = 0xEB; sector[1] = 0x3C; sector[2] = 0x90;
    memcpy(&sector[3], "ESPMSCFAT", 8);
    sector[11] = 0x00; sector[12] = 0x02;  // 512 bytes/sector
    sector[13] = 0x01;                    // sectors per cluster
    sector[14] = RESERVED_SECTORS & 0xFF; sector[15] = RESERVED_SECTORS >> 8;
    sector[16] = 2;                       // FAT count
    sector[17] = ROOT_DIR_ENTRIES & 0xFF; sector[18] = ROOT_DIR_ENTRIES >> 8;
    sector[19] = 0; sector[20] = 0;       // Total sectors (16-bit) = 0, use 32-bit
    sector[21] = 0xF8;                    // Media descriptor
    sector[22] = FAT_SECTORS & 0xFF; sector[23] = FAT_SECTORS >> 8;
    sector[24] = 0x3F; sector[25] = 0x00; // sectors/track (dummy)
    sector[26] = 0xFF; sector[27] = 0x00; // heads (dummy)
    sector[28] = 0x01; sector[29] = 0x00; sector[30] = 0x00; sector[31] = 0x00; // hidden sectors
    sector[32] = STORAGE_SECTORS & 0xFF;
    sector[33] = (STORAGE_SECTORS >> 8) & 0xFF;
    sector[34] = (STORAGE_SECTORS >> 16) & 0xFF;
    sector[35] = (STORAGE_SECTORS >> 24) & 0xFF;
    sector[36] = 0x80;  // Drive number
    sector[38] = 0x29;  // Extended boot signature
    sector[39] = 0x12; sector[40] = 0x34; sector[41] = 0x56; sector[42] = 0x78; // Volume ID
    memcpy(&sector[43], "ESP32 FAT16 ", 11);
    memcpy(&sector[54], "FAT16   ", 8);
    sector[510] = 0x55; sector[511] = 0xAA;
    f.seek(1 * SECTOR_SIZE);
    f.write(sector, SECTOR_SIZE);

    // --- 3. Empty FAT tables (2 copies) ---
    memset(sector, 0, SECTOR_SIZE);
    sector[0] = 0xF8; sector[1] = 0xFF; sector[2] = 0xFF; sector[3] = 0xFF;

    for (int i = 0; i < FAT_SECTORS; ++i) {
        f.seek((1 + RESERVED_SECTORS + i) * SECTOR_SIZE);
        f.write(sector, SECTOR_SIZE);  // FAT1
        f.seek((1 + RESERVED_SECTORS + FAT_SECTORS + i) * SECTOR_SIZE);
        f.write(sector, SECTOR_SIZE);  // FAT2
        }

    // --- 4. Empty Root Directory ---
    memset(sector, 0, SECTOR_SIZE);
    for (int i = 0; i < ROOT_DIR_SECTORS; ++i) {
        f.seek((1 + RESERVED_SECTORS + FAT_SECTORS * 2 + i) * SECTOR_SIZE);
        f.write(sector, SECTOR_SIZE);
        }

    // --- 5. Optional: Add a dummy file entry in root dir ---
    /*
    f.seek((1 + RESERVED_SECTORS + FAT_SECTORS * 2) * 512);
    memcpy(sector, "HELLO   TXT", 11);
    sector[11] = 0x20; // File attr
    sector[28] = 0x0C; // File size = 12
    f.write(sector, 512);
    */

    f.close();
    Serial.println("✅ FAT16: Partitioned, formatted, and ready.");
    }


bool StorageHandler::_isValidFAT16(File storageFile)
    {
    if (!storageFile) return false;
    uint8_t buf[512];
    storageFile.seek(0);
    storageFile.read(buf, 512);
    return (buf[510] == 0x55 && buf[511] == 0xAA) &&     // MBR sig
        (buf[446 + 4] == 0x06) &&                      // FAT16 type
        (buf[446 + 8] == 0x01);                        // starts at LBA 1
    }


uint32_t StorageHandler::_fatRead(File storageFile, uint32_t cluster)
    {
    uint8_t buf[SECTOR_SIZE];
    uint32_t fatSector = fatStart + (cluster * 4) / SECTOR_SIZE;
    uint32_t offset = (cluster * 4) % SECTOR_SIZE;
    _readBlock(storageFile, fatSector, buf);
    return *(uint32_t*)&buf[offset];
    }


void StorageHandler::_fatWrite(File storageFile, uint32_t cluster, uint32_t value)
    {
    uint8_t buf[SECTOR_SIZE];
    uint32_t fatSector = fatStart + (cluster * 4) / SECTOR_SIZE;
    uint32_t offset = (cluster * 4) % SECTOR_SIZE;
    _readBlock(storageFile, fatSector, buf);
    *(uint32_t*)&buf[offset] = value;
    _writeBlock(storageFile, fatSector, buf);

    // Mirror second FAT if present
    if (sectorsPerFAT > 1)
        _writeBlock(storageFile, fatSector + sectorsPerFAT, buf);
    }


uint32_t StorageHandler::_findFreeCluster(File storageFile)
    {
    uint8_t buf[SECTOR_SIZE];
    for (uint32_t cl = 2; cl < 0xFFF0; cl++)
        {
        uint32_t fatSector = fatStart + (cl * 4) / SECTOR_SIZE;
        uint32_t offset = (cl * 4) % SECTOR_SIZE;
        _readBlock(storageFile, fatSector, buf);
        uint32_t val = *(uint32_t*)&buf[offset];
        if (val == 0) return cl;
        }
    return 0;
    }


bool StorageHandler::_readBlock(File storageFile, uint32_t lba, uint8_t* buffer)
    {
    if (!storageFile) return false;
    size_t offset = lba * 512;

    if (!storageFile.seek(offset, SeekSet)) return false;
    size_t r = storageFile.read(buffer, 512);

    return (r == 512);
    }

// write one 512-byte sector from buffer
bool StorageHandler::_writeBlock(File storageFile, uint32_t lba, const uint8_t* buffer)
    {
    if (!storageFile) return false;
    size_t offset = lba * 512;

    if (!storageFile.seek(offset, SeekSet)) return false;
    size_t w = storageFile.write(buffer, 512);
    storageFile.flush();  // ensure data is persisted

    return (w == 512);
    }

