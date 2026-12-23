#include "decoder.hpp"

#include "print.h"

#include <algorithm>
#include <format>
#include <stdexcept>

const InstructionDescription &GetDescription(Byte opcode)
{
    return InstructionTable.at(opcode);
}

Instruction Decode(std::span<const Byte> buffer)
{
    if (buffer.empty())
    {
        throw std::invalid_argument("Cannot decode an instruction from an empty buffer");
    }

    const Byte opcode = buffer.front();
    const InstructionDescription &description = GetDescription(opcode);
    if (description.length < 1 || buffer.size() < description.length)
    {
        throw std::out_of_range(
            std::format("Instruction {} requires {} bytes but only {} are available", ToHex(opcode),
                        description.length, buffer.size()));
    }

    Instruction instruction{.opcode = opcode};
    const std::size_t operand_count = description.length - 1;
    std::ranges::copy(buffer.subspan(1, operand_count), instruction.operands.begin());
    return instruction;
}

std::string ToString(const Instruction &instruction)
{
    const InstructionDescription &description = GetDescription(instruction.opcode);
    std::string result = std::format("[{}] {:02x}", description.name, instruction.opcode);
    for (std::size_t i = 0; i + 1 < description.length; ++i)
    {
        result += std::format(" {:02x}", instruction.operands[i]);
    }
    return result;
}
