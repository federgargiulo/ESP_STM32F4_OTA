// FAT12.h
#pragma once

#include <time.h>
#include <cstdint>
#include <cstddef>
#include <vector>
#include <string>

// Simple FAT12 emulator for a block array.
// This header is portable and intended to compile on Windows and POSIX.

#pragma pack(push, 1)

// BIOS Parameter Block + Boot Sector for FAT12 (minimal fields used)
struct BootSector12 {
    uint8_t  jump_instruction[3];
    char     oem_name[8];
    uint16_t bytes_per_sector;
    uint8_t  sectors_per_cluster;
    uint16_t reserved_sectors_count;
    uint8_t  file_alloc_tables_num;
    uint16_t max_root_dir_entries;
    uint16_t total_sectors_16;
    uint8_t  media_descriptor;
    uint16_t sectors_per_alloc_table;
    uint16_t sectors_per_track;
    uint16_t num_heads;
    uint32_t hidden_sectors_count;
    uint32_t total_sectors_32;

    // Extended Boot Record
    uint8_t  physical_drive_number;
    uint8_t  reserved;
    uint8_t  extended_boot_signature;
    uint32_t serial_number;
    char     volume_label[11];
    char     file_system_type[8];

    uint8_t  boot_code[448];
    uint16_t boot_signature; // 0xAA55
};
static_assert(sizeof(BootSector12) == 512, "BootSector12 must be 512 bytes");

// Directory entry (32 bytes)
struct DirEntry {
    char     name[11];
    uint8_t  attributes;
    uint8_t  nt_reserved;
    uint8_t  ctime_tenths;
    uint16_t ctime;
    uint16_t cdate;
    uint16_t adate;
    uint16_t first_cluster_hi;
    uint16_t mtime;
    uint16_t mdate;
    uint16_t first_cluster_low;
    uint32_t file_size;
};

#pragma pack(pop)

struct FileInfo {
    std::string name;     // 8.3 filename in upper case
    uint32_t size;        // file size in bytes
    uint16_t firstCluster;
    uint8_t attributes;   // FAT attributes
};

// File attribute flags
enum {
    FILE_ATTR_READ_ONLY   = 0x01,
    FILE_ATTR_HIDDEN      = 0x02,
    FILE_ATTR_SYSTEM      = 0x04,
    FILE_ATTR_VOLUME_LABEL= 0x08,
    FILE_ATTR_DIRECTORY   = 0x10,
    FILE_ATTR_ARCHIVE     = 0x20
};

// Simple FAT12 class
class FAT12 {
public:
    FAT12();

    bool begin(uint8_t* arr, uint32_t total_sectors, uint16_t sec_size, const char* root_label, uint16_t max_entries);

    // File ops
    bool writeFile(const char* filename, const uint8_t* data, uint32_t size);
    bool readFile(const char* filename, std::vector<uint8_t>& out);
    bool deleteFile(const char* filename);
    uint32_t sizeFile(const char* filename);
    std::vector<FileInfo> listFiles();

    uint8_t* getSector(uint32_t sector_num);

private:
    // Disk image
    uint8_t* disk_array = nullptr;
    uint32_t disk_sectors = 0;
    uint16_t sector_size = 512;

    // FS layout params
    uint8_t fat_tables_num = 2;
    uint16_t sectors_per_cluster = 1;

    // computed
    uint32_t boot_sector_start = 0;
    uint32_t fat_table_start = 0;
    uint32_t root_dir_start = 0;
    uint32_t data_region_start = 0;
    uint32_t root_dir_sectors = 0;
    uint32_t sectors_per_table = 0;
    uint32_t data_sectors = 0;
    uint32_t total_clusters = 0;

    uint16_t max_root_entries = 512;

    // Typed pointers
    BootSector12* boot_sector_ptr = nullptr;
    uint8_t* fat_table = nullptr; // raw pointer to FAT region
    DirEntry* root_dir = nullptr;

    // Helpers
    void calculateOffsetsAndTables();
    void format(const char* root_label);
    void createBootSector(const char* root_label);
    void createFatTable();
    void createRootDir(const char* root_label);
    bool updateRootEntry(DirEntry* entry_ptr, const char* filename, uint32_t size, uint16_t start_cluster);
    bool allocateClusterChain(uint16_t& start_cluster, uint32_t needed_clusters);
    bool findFreeCluster(uint16_t& cluster);
    DirEntry* findFileEntry(const char* filename);
    DirEntry* findFreeRootEntry();
    void clearClusterChain(uint16_t start_cluster);
    uint32_t clusterToSector(uint16_t cluster);
    void writeFatMirror();
    void encodeTimeDate(uint16_t& out_time, uint16_t& out_date, uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second);
    void getShortName(const char* filename, char short_name[11]);

    // FAT12 specific
    uint16_t getFatEntry(uint16_t cluster);
    void setFatEntry(uint16_t cluster, uint16_t value);

    static constexpr uint32_t DIR_ENTRY_SIZE = 32;
};
