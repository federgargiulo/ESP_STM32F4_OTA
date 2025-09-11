#include "storage_handler.h"
#include <Arduino.h>
#include <string.h>


bool StorageHandler::begin()
    {
    // Initialize LittleFS
    if (!LittleFS.begin(true))
        {
        Serial.println("❌ ERROR: LittleFS init failed");
        return false;
        }
    Serial.println("✅ LittleFS initialized");

    // Open or create the backend file
    File storageFile = LittleFS.open(STORAGE_FILENAME, "r+");
    if (!storageFile || !storageFile.size()) {
        Serial.println("⚠️ Storage file not found. Creating new one...");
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

    // Check if already formatted as FAT16
    bool isFormatted = _isValidFAT16(storageFile);
    storageFile.close();
    if (!isFormatted) {
        Serial.println("⚠️  No valid FAT16 found. Formatting...");
        _formatStorageAsFAT16();
        Serial.println("✅ Formatting complete.");
        }
    else
        Serial.println("👉 Valid FAT16 volume detected. Skipping format.");

    // Setup MSC callbacks
    Serial.println("🔧 Setting up USB MSC callbacks and configuration...");
    MSC.vendorID("ESP32-S3");
    MSC.productID("FAT16-MSC");
    MSC.productRevision("1.0");
    MSC.onRead(StorageHandler::_onRead);
    MSC.onWrite(StorageHandler::_onWrite);
    MSC.mediaPresent(true);
    MSC.onStartStop(StorageHandler::_onStartStop);
    Serial.println("✅ MSC callbacks configured");

    Serial.printf("🔧 Initializing MSC with %d sectors, %d bytes per sector\n", STORAGE_SECTORS, SECTOR_SIZE);
    if (!MSC.begin(STORAGE_SECTORS, SECTOR_SIZE))
        {
        Serial.println("❌ ERROR: MSC init failed");
        return false;
        }
    Serial.println("✅ MSC initialization successful");

    Serial.println("🔧 Starting USB interface...");
    delay(500);
    USB.begin();
    delay(1000); // Give more time for USB enumeration
    Serial.println("✅ USB MSC Ready! Plug into PC to access FAT16 drive.");
    Serial.printf("📊 Storage info: %d KB (%d sectors), File: %s\n", STORAGE_SIZE_KB, STORAGE_SECTORS, STORAGE_FILENAME);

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
    storageFile.flush(); // Force sync
    storageFile.close();
    
    if (result) {
        Serial.printf("✅ File %s successfully added to USB storage (%d bytes)\n", filename83, bytesWritten);
        
        // Force USB MSC to refresh and re-announce
        Serial.println("🔄 Refreshing USB MSC interface...");
        delay(100);
        MSC.mediaPresent(false);
        delay(500);
        MSC.mediaPresent(true);
        delay(500);

        // Force LittleFS re-init to ensure data is persisted
        LittleFS.end();
        delay(200);
        LittleFS.begin();
        delay(200);

        // Aggressive refresh cycles for Windows/macOS
        for (int i = 0; i < 5; i++) {
            Serial.printf("🔄 Refresh cycle %d/5\n", i + 1);
            MSC.mediaPresent(false);
            delay(2000);
            MSC.mediaPresent(true);
            delay(2000);
        }
        
        Serial.println("✅ Multiple refresh cycles completed");
        Serial.println("🔌 macOS should now detect the USB device changes");
        }
    else {
        Serial.printf("❌ Failed to add file %s to USB storage\n", filename83);
        }
    
    return result;
    }


bool StorageHandler::readFileFromUSB(const char* filename83, String& content)
    {
    Serial.printf("📖 Reading file %s from USB storage\n", filename83);
    
    File storageFile = LittleFS.open(STORAGE_FILENAME, "r");
    if (!storageFile) {
        Serial.println("❌ Failed to open storage file for reading");
        return false;
        }
    
    uint8_t sector[SECTOR_SIZE];
    uint32_t rootDirSectors = (maxRootEntries * 32) / SECTOR_SIZE;
    
    // Search for file in root directory
    for (uint32_t s = 0; s < rootDirSectors; s++) {
        Serial.printf("🔍 Reading root dir sector %d (LBA %d) to find %s\n", s, rootDirStart + s, filename83);
        
        if (!_readBlock(storageFile, rootDirStart + s, sector)) {
            Serial.printf("❌ Failed to read root dir sector %d\n", s);
            continue;
        }
        
        for (int i = 0; i < SECTOR_SIZE; i += 32) {
            // Skip deleted entries and empty entries
            if (sector[i] == 0x00 || sector[i] == 0xE5) continue;
            
            // Compare filename (11 bytes: 8 name + 3 ext)
            if (memcmp(&sector[i], filename83, 11) == 0) {
                uint16_t firstCluster = *(uint16_t*)&sector[i + 26];
                uint32_t fileSize = *(uint32_t*)&sector[i + 28];
                
                Serial.printf("✅ Found file %s: size=%d, cluster=%d\n", filename83, fileSize, firstCluster);
                
                // Read file content
                content = "";
                content.reserve(fileSize + 1);
                
                uint32_t bytesRead = 0;
                uint16_t currentCluster = firstCluster;
                
                while (currentCluster >= 2 && currentCluster < 0xFFF8 && bytesRead < fileSize) {
                    uint32_t sectorIndex = DATA_START_SECTOR + (currentCluster - 2);
                    
                    if (!_readBlock(storageFile, sectorIndex, sector)) {
                        Serial.printf("❌ Failed to read data sector %d\n", sectorIndex);
                        break;
                    }
                    
                    // Copy data from sector
                    uint32_t bytesToCopy = min((uint32_t)SECTOR_SIZE, fileSize - bytesRead);
                    for (uint32_t b = 0; b < bytesToCopy; b++) {
                        content += (char)sector[b];
                    }
                    bytesRead += bytesToCopy;
                    
                    Serial.printf("✅ Read %d bytes from cluster %d\n", bytesToCopy, currentCluster);
                    
                    // Get next cluster from FAT
                    uint32_t fatSector = fatStart + (currentCluster * 2) / SECTOR_SIZE;
                    uint32_t fatOffset = (currentCluster * 2) % SECTOR_SIZE;
                    
                    if (!_readBlock(storageFile, fatSector, sector)) {
                        Serial.printf("❌ Failed to read FAT sector %d\n", fatSector);
                        break;
                    }
                    
                    currentCluster = *(uint16_t*)&sector[fatOffset];
                    
                    if (currentCluster >= 0xFFF8) {
                        Serial.printf("✅ End of file reached (cluster=0x%04X)\n", currentCluster);
                        break;
                    }
                }
                
                storageFile.close();
                Serial.printf("✅ File %s read successfully: '%s' (%d bytes)\n", filename83, content.c_str(), content.length());
                return true;
            }
        }
    }
    
    storageFile.close();
    Serial.printf("📖 File %s not found in USB storage\n", filename83);
    content = "";
    return false;
    }


void StorageHandler::printUSBStatus()
    {
    Serial.println("📊 === USB MSC Status Report ===");
    
    // Check storage file
    if (LittleFS.exists(STORAGE_FILENAME)) {
        File f = LittleFS.open(STORAGE_FILENAME, "r");
        if (f) {
            Serial.printf("📁 Storage file: %s (%d bytes)\n", STORAGE_FILENAME, f.size());
            f.close();
        } else {
            Serial.printf("❌ Storage file exists but can't be opened: %s\n", STORAGE_FILENAME);
        }
    } else {
        Serial.printf("❌ Storage file missing: %s\n", STORAGE_FILENAME);
    }
    
    // Print USB configuration
    Serial.printf("🔧 MSC Configuration:\n");
    Serial.printf("   Sectors: %d\n", STORAGE_SECTORS);
    Serial.printf("   Sector Size: %d bytes\n", SECTOR_SIZE);
    Serial.printf("   Total Size: %d KB\n", STORAGE_SIZE_KB);
    Serial.printf("   Data Start Sector: %d\n", DATA_START_SECTOR);
    
    Serial.println("📋 To debug USB issues:");
    Serial.println("   1. Check if ESP32 appears in Device Manager/System Info");
    Serial.println("   2. Look for 'ESP32-S3 FAT16-MSC' device");
    Serial.println("   3. Try different USB cables/ports");
    Serial.println("   4. Unplug/replug USB after file operations");
    Serial.println("===============================");
    }


void StorageHandler::forceUSBRefresh()
    {
    Serial.println("🔄 Forcing aggressive media refresh...");
    for (int i = 0; i < 5; i++) {
        Serial.printf("🔄 Extended refresh cycle %d/5\n", i + 1);
        MSC.mediaPresent(false);
        delay(2000);
        MSC.mediaPresent(true);
        delay(2000);
    }
    Serial.println("✅ Extended USB media refresh completed");
    Serial.println("🔌 Try checking /Volumes or Disk Utility now");
    Serial.println("📁 Or try: ls /Volumes");
    }



bool StorageHandler::writeFile(File storageFile, const char* filename83, const uint8_t* buf, size_t len, uint32_t* outFileSize)
    {
    Serial.printf("🔧 writeFile: Starting write of %s (%d bytes)\n", filename83, len);
    
    uint8_t sector[SECTOR_SIZE];
    uint32_t rootDirSectors = (maxRootEntries * 32) / SECTOR_SIZE;

    uint32_t firstCluster = 0;
    uint32_t lastCluster = 0;
    uint32_t fileSize = 0;
    
    Serial.printf("🔧 FAT16 params: rootDirSectors=%d, maxRootEntries=%d\n", rootDirSectors, maxRootEntries);

    // --- Step 1: find dir entry (existing or free) ---
    Serial.println("🔍 Step 1: Searching for directory entry...");
    uint32_t dirSector = 0;
    int entryOffset = -1;
    bool foundExisting = false;
    uint16_t oldFirstCluster = 0;

    for (uint32_t s = 0; s < rootDirSectors; s++)
        {
        Serial.printf("🔍 Reading root dir sector %d (LBA %d)\n", s, rootDirStart + s);
        if (!_readBlock(storageFile, rootDirStart + s, sector)) {
            Serial.printf("❌ Failed to read root dir sector %d\n", s);
            return false;
        }
        
        for (int i = 0; i < SECTOR_SIZE; i += 32)
            {
            if (sector[i] == 0x00)
                { // free entry (never used)
                if (entryOffset == -1)
                    {
                    Serial.printf("✅ Found free entry at sector %d, offset %d\n", s, i);
                    dirSector = s;
                    entryOffset = i;
                    }
                break; // rest are empty
                }
            if (sector[i] != 0xE5)
                {
                if (memcmp(&sector[i], filename83, 11) == 0)
                    {
                    Serial.printf("✅ Found existing file entry at sector %d, offset %d\n", s, i);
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
        Serial.println("❌ No free dir entry found");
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
    Serial.printf("🔧 Step 3: Writing data (%d bytes)...\n", len);
    size_t pos = 0;
    while (pos < len)
        {
        Serial.printf("🔧 Writing chunk at position %d/%d\n", pos, len);
        
        // find free cluster
        uint32_t freeCluster = 0;
        Serial.println("🔍 Searching for free cluster...");
        for (uint32_t cl = 2; cl < 0xFFF0; cl++)
            {
            uint32_t fatSector = fatStart + (cl * 2) / SECTOR_SIZE;
            uint32_t offset = (cl * 2) % SECTOR_SIZE;
            if (!_readBlock(storageFile, fatSector, sector)) {
                Serial.printf("❌ Failed to read FAT sector %d\n", fatSector);
                return false;
            }
            uint16_t val = *(uint16_t*)&sector[offset];
            if (val == 0x0000)
                {
                Serial.printf("✅ Found free cluster %d\n", cl);
                freeCluster = cl;
                *(uint16_t*)&sector[offset] = 0xFFFF; // mark end
                if (!_writeBlock(storageFile, fatSector, sector)) {
                    Serial.printf("❌ Failed to write FAT sector %d\n", fatSector);
                    return false;
                }
                break;
                }
            }
        if (freeCluster == 0)
            {
            Serial.println("❌ No free clusters found");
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

        uint32_t sectorIndex = DATA_START_SECTOR + (freeCluster - 2);
        Serial.printf("🔧 Writing data to sector %d (cluster %d)\n", sectorIndex, freeCluster);
        
        if (!_writeBlock(storageFile, sectorIndex, sector)) {
            Serial.printf("❌ Failed to write data sector %d\n", sectorIndex);
            return false;
        }
        Serial.printf("✅ Written %d bytes to cluster %d\n", chunk, freeCluster);

        if (firstCluster == 0) firstCluster = freeCluster;
        lastCluster = freeCluster;

        fileSize += chunk;
        }

    if (firstCluster == 0)
        {
        Serial.println("❌ No data written - firstCluster is 0");
        return false;
        }

    // --- Step 4: update directory entry ---
    Serial.println("🔧 Step 4: Updating directory entry...");
    if (!_readBlock(storageFile, rootDirStart + dirSector, sector)) {
        Serial.printf("❌ Failed to read directory sector %d for update\n", rootDirStart + dirSector);
        return false;
    }

    memset(&sector[entryOffset], 0, 32);
    memcpy(&sector[entryOffset], filename83, 11); // filename
    sector[entryOffset + 11] = 0x20;              // archive attr
    *(uint16_t*)&sector[entryOffset + 26] = (uint16_t)firstCluster;
    *(uint32_t*)&sector[entryOffset + 28] = fileSize;

    if (!_writeBlock(storageFile, rootDirStart + dirSector, sector)) {
        Serial.printf("❌ Failed to write directory sector %d\n", rootDirStart + dirSector);
        return false;
    }
    
    // Forza flush di tutti i dati al filesystem
    storageFile.flush();
    Serial.println("🔧 Directory entry flushed to storage");

    if (outFileSize) *outFileSize = fileSize;

    Serial.printf("✅ File %s %s (%u bytes) - firstCluster=%d\n", filename83, foundExisting ? "overwritten" : "created", fileSize, firstCluster);
    return true;
    }



// Callback for read operation
int32_t StorageHandler::_onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize)
    {
    Serial.printf("🔍 USB Read: LBA=%u, offset=%u, size=%u\n", lba, offset, bufsize);
    
    if (lba >= STORAGE_SECTORS)
        {
        Serial.printf("⚠️ Read beyond storage: LBA %u >= %u sectors\n", lba, STORAGE_SECTORS);
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    // Reopen file each time
    File f = LittleFS.open(STORAGE_FILENAME, "r");
    if (!f)
        {
        Serial.println("❌ Failed to open storage file for read");
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    uint32_t address = (lba * SECTOR_SIZE) + offset;
    if (!f.seek(address))
        {
        Serial.printf("❌ Failed to seek to address %u\n", address);
        f.close();
        memset(buffer, 0, bufsize);
        return bufsize;
        }

    size_t bytesRead = f.read((uint8_t*)buffer, bufsize);
    f.close();

    if (bytesRead < bufsize)
        memset((uint8_t*)buffer + bytesRead, 0, bufsize - bytesRead);

    Serial.printf("✅ Read %u bytes from LBA %u\n", bytesRead, lba);
    return bufsize;
    }

// Callback for write operation
int32_t StorageHandler::_onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    Serial.printf("✏️ USB Write: LBA=%u, offset=%u, size=%u\n", lba, offset, bufsize);
    
    if (lba >= STORAGE_SECTORS) {
        Serial.printf("⚠️ Write beyond storage: LBA %u >= %u sectors\n", lba, STORAGE_SECTORS);
        return -1;
        }

    File f = LittleFS.open(STORAGE_FILENAME, "r+");
    if (!f) {
        Serial.println("❌ Failed to open storage file for write");
        return -1;
        }

    uint32_t address = (lba * SECTOR_SIZE) + offset;
    if (!f.seek(address))
        {
        Serial.printf("❌ Failed to seek to address %u for write\n", address);
        f.close();
        return -1;
        }

    size_t bytesWritten = f.write(buffer, bufsize);
    f.close();

    Serial.printf("✅ Wrote %u bytes to LBA %u\n", bytesWritten, lba);
    return bytesWritten;
    }

// Start/Stop callback (required for eject/safely remove)
bool StorageHandler::_onStartStop(uint8_t lun, bool start, bool load_eject) {
    Serial.printf("🔄 USB StartStop: LUN=%u, start=%s, load_eject=%s\n", 
                  lun, start ? "true" : "false", load_eject ? "true" : "false");
    
    if (!start) {
        Serial.println("🛑 Host sent STOP command (eject) - Media will be unmounted");
        return true;
        }
    else {
        Serial.println("▶️  Host sent START command - Media will be mounted");
        if (!LittleFS.exists(STORAGE_FILENAME)) {
            Serial.println("❌ Storage file missing!");
            return false;
            }
        File f = LittleFS.open(STORAGE_FILENAME, "r");
        if (!f) {
            Serial.println("❌ Can't open storage file for validation");
            return false;
            }
        size_t fileSize = f.size();
        f.close();
        Serial.printf("✅ Storage file validated: %d bytes (%d KB)\n", fileSize, fileSize/1024);
        Serial.println("✅ Media ready for mount");
        return true;
        }
    }


void StorageHandler::_formatStorageAsFAT16()
    {
    Serial.println("🔧 Formatting FAT16 image...");

    File f = LittleFS.open(STORAGE_FILENAME, FILE_WRITE);
    if (!f) {
        Serial.println("❌ _formatStorageAsFAT16: cannot open storage file");
        return;
    }

    uint8_t sector[SECTOR_SIZE];
    memset(sector, 0, SECTOR_SIZE);

    // ----- 1) MBR at LBA 0 -----
    const uint16_t partEntryOffset = 446;
    memset(sector, 0, SECTOR_SIZE);
    sector[partEntryOffset + 0] = 0x00;
    sector[partEntryOffset + 1] = 0x00;
    sector[partEntryOffset + 2] = 0x02;
    sector[partEntryOffset + 3] = 0x00;
    sector[partEntryOffset + 4] = 0x06;
    sector[partEntryOffset + 5] = 0xFF;
    sector[partEntryOffset + 6] = 0xFF;
    sector[partEntryOffset + 7] = 0xFF;
    uint32_t lbaStart = this->partitionStart;
    sector[partEntryOffset + 8]  = (uint8_t)(lbaStart & 0xFF);
    sector[partEntryOffset + 9]  = (uint8_t)((lbaStart >> 8) & 0xFF);
    sector[partEntryOffset + 10] = (uint8_t)((lbaStart >> 16) & 0xFF);
    sector[partEntryOffset + 11] = (uint8_t)((lbaStart >> 24) & 0xFF);
    uint32_t totalSectors = STORAGE_SECTORS - this->partitionStart;
    sector[partEntryOffset + 12] = (uint8_t)(totalSectors & 0xFF);
    sector[partEntryOffset + 13] = (uint8_t)((totalSectors >> 8) & 0xFF);
    sector[partEntryOffset + 14] = (uint8_t)((totalSectors >> 16) & 0xFF);
    sector[partEntryOffset + 15] = (uint8_t)((totalSectors >> 24) & 0xFF);
    sector[510] = 0x55;
    sector[511] = 0xAA;

    f.seek(0);
    f.write(sector, SECTOR_SIZE);

    // ----- Boot sector / BPB at partitionStart LBA -----
    memset(sector, 0, SECTOR_SIZE);
    sector[0] = 0xEB;
    sector[1] = 0x3C;
    sector[2] = 0x90;
    const char* oem = "MSDOS5.0";
    memcpy(&sector[3], oem, strlen(oem));
    sector[11] = (uint8_t)(SECTOR_SIZE & 0xFF);
    sector[12] = (uint8_t)((SECTOR_SIZE >> 8) & 0xFF);
    sector[13] = SECTORS_PER_CLUSTER;
    sector[14] = (uint8_t)(RESERVED_SECTORS & 0xFF);
    sector[15] = (uint8_t)((RESERVED_SECTORS >> 8) & 0xFF);
    sector[16] = NUM_FATS;
    sector[17] = (uint8_t)(ROOT_DIR_ENTRIES & 0xFF);
    sector[18] = (uint8_t)((ROOT_DIR_ENTRIES >> 8) & 0xFF);
    uint16_t totalSectors16 = (totalSectors <= 0xFFFF) ? (uint16_t)totalSectors : 0;
    sector[19] = (uint8_t)(totalSectors16 & 0xFF);
    sector[20] = (uint8_t)((totalSectors16 >> 8) & 0xFF);
    sector[21] = 0xF8;
    sector[22] = (uint8_t)(this->sectorsPerFAT & 0xFF);
    sector[23] = (uint8_t)((this->sectorsPerFAT >> 8) & 0xFF);
    sector[28] = (uint8_t)(lbaStart & 0xFF);
    sector[29] = (uint8_t)((lbaStart >> 8) & 0xFF);
    sector[30] = (uint8_t)((lbaStart >> 16) & 0xFF);
    sector[31] = (uint8_t)((lbaStart >> 24) & 0xFF);
    if (totalSectors > 0xFFFF) {
        sector[32] = (uint8_t)(totalSectors & 0xFF);
        sector[33] = (uint8_t)((totalSectors >> 8) & 0xFF);
        sector[34] = (uint8_t)((totalSectors >> 16) & 0xFF);
        sector[35] = (uint8_t)((totalSectors >> 24) & 0xFF);
    }
    sector[510] = 0x55;
    sector[511] = 0xAA;

    f.seek((uint64_t)lbaStart * SECTOR_SIZE);
    f.write(sector, SECTOR_SIZE);

    // ----- Initialize FAT(s) -----
    memset(sector, 0, SECTOR_SIZE);
    sector[0] = 0xF8;
    sector[1] = 0xFF;
    sector[2] = 0xFF;
    sector[3] = 0xFF;
    for (uint32_t i = 0; i < this->sectorsPerFAT; ++i) {
        f.seek(((uint64_t)this->fatStart + i) * SECTOR_SIZE);
        f.write(sector, SECTOR_SIZE);
        if (NUM_FATS > 1) {
            f.seek(((uint64_t)this->fatStart + this->sectorsPerFAT + i) * SECTOR_SIZE);
            f.write(sector, SECTOR_SIZE);
        }
    }

    // ----- Clear root directory -----
    memset(sector, 0, SECTOR_SIZE);
    for (uint32_t i = 0; i < ROOT_DIR_SECTORS; ++i) {
        f.seek(((uint64_t)this->rootDirStart + i) * SECTOR_SIZE);
        f.write(sector, SECTOR_SIZE);
    }

    f.flush();
    f.close();

    Serial.println("✅ FAT16 image formatted.");
    }


// ----------------------------------------------------------------------------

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
    uint32_t fatSector = fatStart + (cluster * 2) / SECTOR_SIZE;
    uint32_t offset = (cluster * 2) % SECTOR_SIZE;
    _readBlock(storageFile, fatSector, buf);
    return *(uint16_t*)&buf[offset];
    }


void StorageHandler::_fatWrite(File storageFile, uint32_t cluster, uint32_t value)
    {
    uint8_t buf[SECTOR_SIZE];
    uint32_t fatSector = fatStart + (cluster * 2) / SECTOR_SIZE;
    uint32_t offset = (cluster * 2) % SECTOR_SIZE;
    _readBlock(storageFile, fatSector, buf);
    *(uint16_t*)&buf[offset] = (uint16_t)value;
    _writeBlock(storageFile, fatSector, buf);

    // Mirror second FAT if present
    if (NUM_FATS > 1)
        _writeBlock(storageFile, fatSector + sectorsPerFAT, buf);
    }


uint32_t StorageHandler::_findFreeCluster(File storageFile)
    {
    uint8_t buf[SECTOR_SIZE];
    for (uint32_t cl = 2; cl < 0xFFF0; cl++)
        {
        uint32_t fatSector = fatStart + (cl * 2) / SECTOR_SIZE;
        uint32_t offset = (cl * 2) % SECTOR_SIZE;
        _readBlock(storageFile, fatSector, buf);
        uint16_t val = *(uint16_t*)&buf[offset];
        if (val == 0) return cl;
        }
    return 0;
    }


bool StorageHandler::_readBlock(File storageFile, uint32_t lba, uint8_t* buffer)
    {
    if (!storageFile) return false;

    uint64_t pos = (uint64_t)lba * SECTOR_SIZE;
    if (!storageFile.seek(pos)) {
        Serial.printf("❌ _readBlock: seek failed lba=%u pos=%llu\n", (unsigned)lba, pos);
        return false;
    }

    size_t toRead = SECTOR_SIZE;
    uint8_t* p = buffer;
    while (toRead > 0) {
        int r = storageFile.read(p, toRead);
        if (r <= 0) {
            Serial.println("❌ _readBlock: read failed or EOF");
            return false;
        }
        toRead -= r;
        p += r;
    }

    return true;
    }

// write one 512-byte sector from buffer
bool StorageHandler::_writeBlock(File storageFile, uint32_t lba, const uint8_t* buffer)
    {
    if (!storageFile) return false;

    uint64_t pos = (uint64_t)lba * SECTOR_SIZE;
    if (!storageFile.seek(pos)) {
        Serial.printf("❌ _writeBlock: seek failed lba=%u pos=%llu\n", (unsigned)lba, pos);
        return false;
    }

    size_t remaining = SECTOR_SIZE;
    const uint8_t* p = buffer;
    while (remaining > 0) {
        size_t written = storageFile.write(p, remaining);
        if (written == 0) {
            Serial.println("❌ _writeBlock: write returned 0");
            return false;
        }
        remaining -= written;
        p += written;
    }

    storageFile.flush();
    return true;
    }

// Wrapper pubblico per riformattare/azzerare lo storage USB (FAT16)
bool StorageHandler::formatStorage()
    {
    Serial.println("🔧 formatStorage: erasing and reformatting FAT16 image...");
    // Assicuriamoci che LittleFS sia inizializzato (begin può essere già stato chiamato)
    if (!LittleFS.begin()) {
        // try begin with format
        LittleFS.begin(true);
    }

    // Esegui la formattazione (funzione privata che scrive MBR/Boot/FAT/rootdir)
    _formatStorageAsFAT16();

    // Forza flush/reinit del backend e refresh MSC per far vedere le modifiche all'host
    LittleFS.end();
    delay(100);
    LittleFS.begin();
    delay(100);

    MSC.mediaPresent(false);
    delay(200);
    MSC.mediaPresent(true);
    delay(500);

    Serial.println("✅ formatStorage: FAT16 image recreated and MSC refreshed.");
    return true;
    }

