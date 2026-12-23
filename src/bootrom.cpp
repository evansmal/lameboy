#include "bootrom.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

std::expected<BootRom, std::string> BootRomFromBytes(std::span<const Byte> bytes)
{
    if (bytes.size() != kBootRomSize)
    {
        return std::unexpected(std::format(
            "Boot ROM must be exactly {} bytes, got {} bytes",
            kBootRomSize, bytes.size()));
    }

    BootRom bootRom{};
    std::ranges::copy(bytes, bootRom.begin());
    return bootRom;
}

std::expected<BootRom, std::string> LoadBootRom(std::string_view filepath) noexcept
{
    try
    {
        std::ifstream file{std::string{filepath}, std::ios::binary};
        if (!file)
        {
            return std::unexpected(std::format("Could not open boot ROM: {}", filepath));
        }

        const std::vector<Byte> bytes{std::istreambuf_iterator<char>(file),
                                      std::istreambuf_iterator<char>()};
        if (file.bad())
        {
            return std::unexpected(std::format("Could not read boot ROM: {}", filepath));
        }
        return BootRomFromBytes(bytes);
    }
    catch (const std::exception &error)
    {
        return std::unexpected(
            std::format("Failed to load boot ROM {}: {}", filepath, error.what()));
    }
    catch (...)
    {
        return std::unexpected(
            std::format("Failed to load boot ROM {}: unknown error", filepath));
    }
}
