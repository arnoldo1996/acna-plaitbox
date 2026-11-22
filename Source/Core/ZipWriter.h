#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace acna {

// Minimal store-only ZIP writer/reader. Used for the .acnap project archive so
// the core stays dependency free (no zlib, no JUCE).
struct ZipEntry {
  std::string name;
  std::vector<uint8_t> data;
};

bool writeZip(const std::string& path, const std::vector<ZipEntry>& entries);

// Reads one stored entry by name. Returns false when the file or entry is
// missing, or when the entry is compressed (our archives are always stored).
bool readZipEntry(const std::string& path, const std::string& name,
                  std::vector<uint8_t>& out);

}  // namespace acna
