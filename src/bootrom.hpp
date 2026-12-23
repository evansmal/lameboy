#pragma once

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

#include "types.hpp"

constexpr std::size_t kBootRomSize = 0x100;
using BootRom = std::array<Byte, kBootRomSize>;

[[nodiscard]] std::expected<BootRom, std::string>
BootRomFromBytes(std::span<const Byte> bytes);

[[nodiscard]] std::expected<BootRom, std::string>
LoadBootRom(std::string_view filepath) noexcept;
