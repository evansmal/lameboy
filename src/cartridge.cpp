#include "cartridge.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

// TEMPORARY STUB - replaced by implementation.
Cartridge Cartridge::FromBytes(std::vector<Byte> rom)
{
    Cartridge cartridge;
    cartridge.rom_ = std::move(rom);
    cartridge.Initialize();
    return cartridge;
}

Cartridge Cartridge::Load(const std::string &filepath)
{
    std::ifstream file(filepath, std::ifstream::binary);
    if (!file)
    {
        throw std::runtime_error("Could not open ROM: " + filepath);
    }
    std::vector<Byte> rom{std::istreambuf_iterator<char>(file), {}};
    return FromBytes(std::move(rom));
}

Cartridge Cartridge::FromRom(std::vector<Byte> rom)
{
    return FromBytes(std::move(rom));
}

void Cartridge::Initialize() {}

std::size_t Cartridge::RomBankCount() const { return 1; }
bool Cartridge::HasRam() const { return false; }

Byte Cartridge::Read(Word address)
{
    return address < rom_.size() ? rom_[address] : 0xFF;
}

void Cartridge::Write(Word, Byte) {}

Byte Cartridge::ReadRam(Word) { return 0xFF; }
void Cartridge::WriteRam(Word, Byte) {}

std::string Cartridge::GetInfo() const
{
    return "Cartridge info unavailable (stub)";
}
