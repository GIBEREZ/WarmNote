#pragma once

#include <filesystem>
#include <string>

namespace BackEnd
{
    inline std::string Utf8(const std::filesystem::path& path)
    {
        const auto value = path.u8string();
        return {reinterpret_cast<const char*>(value.data()), value.size()};
    }
}
