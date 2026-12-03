#pragma once

#include "presence_model.h"
#include <vector>

namespace dpresence {

// Rules use normalized playback paths. No filesystem access or junction traversal.
class FolderFilter {
public:
    explicit FolderFilter(const PresenceSettings& settings);
    Visibility evaluate(const std::string& path, std::string* problem = nullptr) const;
    bool valid() const { return m_valid; }
    static bool validate_list(const std::string& folders);

private:
    unsigned m_mode;
    bool m_valid;
    std::vector<std::wstring> m_included, m_excluded;
};

} // namespace dpresence
