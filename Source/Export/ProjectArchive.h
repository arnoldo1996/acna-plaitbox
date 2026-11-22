#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace acna {

// The .acnap project archive: a store-only ZIP containing manifest.json, the
// complete plugin state and a readable voices.json summary. Future versions can
// add captured assets without changing the container format.
bool writeProjectArchive(const std::string& path,
                         const std::vector<uint8_t>& pluginState,
                         const std::string& manifestJson,
                         const std::string& voicesJson);

bool readProjectArchive(const std::string& path, std::vector<uint8_t>& pluginState);

// Reads the manifest without touching the state (for inspection and listing).
bool readProjectManifest(const std::string& path, std::string& manifestJson);

}  // namespace acna
