#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "types.hpp"

struct InstructionDescription
{
    Byte opcode;
    std::string_view name;
    std::uint8_t length;
    std::uint16_t cycles;
};

#include "instructions.hpp"

constexpr unsigned int MaxOperands = 2;
using Operands = std::array<Byte, MaxOperands>;

struct Instruction
{
    Byte opcode = 0;
    Operands operands{};
};

[[nodiscard]] const InstructionDescription &GetDescription(Byte opcode);
[[nodiscard]] Instruction Decode(std::span<const Byte> buffer);
[[nodiscard]] std::string ToString(const Instruction &instruction);
