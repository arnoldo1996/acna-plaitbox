#include "Export/ProjectArchive.h"

#include "Core/ZipWriter.h"

namespace acna {
namespace {

std::vector<uint8_t> toBytes(const std::string& text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

}  // namespace

bool writeProjectArchive(const std::string& path,
                         const std::vector<uint8_t>& pluginState,
                         const std::string& manifestJson,
                         const std::string& voicesJson) {
  std::vector<ZipEntry> entries;
  entries.push_back({"manifest.json", toBytes(manifestJson)});
  entries.push_back({"session.state", pluginState});
  if (!voicesJson.empty()) {
    entries.push_back({"voices.json", toBytes(voicesJson)});
  }
  return writeZip(path, entries);
}

bool readProjectArchive(const std::string& path, std::vector<uint8_t>& pluginState) {
  return readZipEntry(path, "session.state", pluginState);
}

bool readProjectManifest(const std::string& path, std::string& manifestJson) {
  std::vector<uint8_t> data;
  if (!readZipEntry(path, "manifest.json", data)) {
    return false;
  }
  manifestJson.assign(data.begin(), data.end());
  return true;
}

}  // namespace acna
