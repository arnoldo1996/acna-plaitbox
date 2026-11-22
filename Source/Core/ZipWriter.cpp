#include "Core/ZipWriter.h"

#include <cstring>
#include <fstream>

namespace acna {
namespace {

uint32_t crcTable[256];
bool crcReady = false;

void ensureCrcTable() {
  if (crcReady) {
    return;
  }
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t value = i;
    for (int bit = 0; bit < 8; ++bit) {
      value = (value & 1u) ? (0xedb88320u ^ (value >> 1)) : (value >> 1);
    }
    crcTable[i] = value;
  }
  crcReady = true;
}

uint32_t crc32(const uint8_t* data, size_t size) {
  ensureCrcTable();
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < size; ++i) {
    crc = crcTable[(crc ^ data[i]) & 0xffu] ^ (crc >> 8);
  }
  return crc ^ 0xffffffffu;
}

void put16(std::ofstream& out, uint16_t value) {
  out.put(static_cast<char>(value & 0xff));
  out.put(static_cast<char>((value >> 8) & 0xff));
}

void put32(std::ofstream& out, uint32_t value) {
  out.put(static_cast<char>(value & 0xff));
  out.put(static_cast<char>((value >> 8) & 0xff));
  out.put(static_cast<char>((value >> 16) & 0xff));
  out.put(static_cast<char>((value >> 24) & 0xff));
}

uint16_t get16(const std::vector<uint8_t>& data, size_t offset) {
  if (offset + 2 > data.size()) {
    return 0;
  }
  return static_cast<uint16_t>(data[offset] | (data[offset + 1] << 8));
}

uint32_t get32(const std::vector<uint8_t>& data, size_t offset) {
  if (offset + 4 > data.size()) {
    return 0;
  }
  return static_cast<uint32_t>(data[offset]) |
         (static_cast<uint32_t>(data[offset + 1]) << 8) |
         (static_cast<uint32_t>(data[offset + 2]) << 16) |
         (static_cast<uint32_t>(data[offset + 3]) << 24);
}

}  // namespace

bool writeZip(const std::string& path, const std::vector<ZipEntry>& entries) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    return false;
  }

  struct CentralRecord {
    std::string name;
    uint32_t crc = 0;
    uint32_t size = 0;
    uint32_t offset = 0;
  };
  std::vector<CentralRecord> records;

  for (const auto& entry : entries) {
    CentralRecord record;
    record.name = entry.name;
    record.size = static_cast<uint32_t>(entry.data.size());
    record.crc = crc32(entry.data.data(), entry.data.size());
    record.offset = static_cast<uint32_t>(out.tellp());

    put32(out, 0x04034b50u);  // local file header
    put16(out, 20);           // version needed
    put16(out, 0);            // flags
    put16(out, 0);            // stored
    put16(out, 0);            // time
    put16(out, 0);            // date
    put32(out, record.crc);
    put32(out, record.size);
    put32(out, record.size);
    put16(out, static_cast<uint16_t>(entry.name.size()));
    put16(out, 0);  // extra
    out.write(entry.name.data(), static_cast<std::streamsize>(entry.name.size()));
    if (!entry.data.empty()) {
      out.write(reinterpret_cast<const char*>(entry.data.data()),
                static_cast<std::streamsize>(entry.data.size()));
    }
    records.push_back(std::move(record));
  }

  const uint32_t centralOffset = static_cast<uint32_t>(out.tellp());
  for (const auto& record : records) {
    put32(out, 0x02014b50u);  // central directory header
    put16(out, 20);           // version made by
    put16(out, 20);           // version needed
    put16(out, 0);            // flags
    put16(out, 0);            // stored
    put16(out, 0);            // time
    put16(out, 0);            // date
    put32(out, record.crc);
    put32(out, record.size);
    put32(out, record.size);
    put16(out, static_cast<uint16_t>(record.name.size()));
    put16(out, 0);  // extra
    put16(out, 0);  // comment
    put16(out, 0);  // disk
    put16(out, 0);  // internal attrs
    put32(out, 0);  // external attrs
    put32(out, record.offset);
    out.write(record.name.data(), static_cast<std::streamsize>(record.name.size()));
  }
  const uint32_t centralSize = static_cast<uint32_t>(out.tellp()) - centralOffset;

  put32(out, 0x06054b50u);  // end of central directory
  put16(out, 0);
  put16(out, 0);
  put16(out, static_cast<uint16_t>(records.size()));
  put16(out, static_cast<uint16_t>(records.size()));
  put32(out, centralSize);
  put32(out, centralOffset);
  put16(out, 0);

  out.flush();
  return out.good();
}

bool readZipEntry(const std::string& path, const std::string& name,
                  std::vector<uint8_t>& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    return false;
  }
  std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
  if (file.size() < 22) {
    return false;
  }

  size_t offset = 0;
  while (offset + 30 <= file.size()) {
    if (get32(file, offset) != 0x04034b50u) {
      break;
    }
    const uint16_t method = get16(file, offset + 8);
    const uint32_t size = get32(file, offset + 18);
    const uint16_t nameLength = get16(file, offset + 26);
    const uint16_t extraLength = get16(file, offset + 28);
    const size_t nameStart = offset + 30;
    const size_t dataStart = nameStart + nameLength + extraLength;

    if (nameStart + nameLength > file.size()) {
      break;
    }
    const std::string entryName(
        reinterpret_cast<const char*>(file.data() + nameStart), nameLength);

    if (dataStart + size > file.size()) {
      break;
    }
    if (entryName == name) {
      if (method != 0) {
        return false;  // compressed entries are not supported
      }
      out.assign(file.begin() + static_cast<std::ptrdiff_t>(dataStart),
                 file.begin() + static_cast<std::ptrdiff_t>(dataStart + size));
      return true;
    }
    offset = dataStart + size;
  }
  return false;
}

}  // namespace acna
