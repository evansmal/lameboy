#include "system.hpp"

#include <format>
#include <utility>

System::System(Cartridge cartridge)
    : System(std::move(cartridge), std::nullopt)
{
}

System::System(Cartridge cartridge, std::optional<BootRom> boot_rom)
    : bus_(std::move(cartridge), std::move(boot_rom)),
      cpu_()
{
    Reset();
}

void System::Reset() noexcept
{
    bus_.Reset();
    if (bus_.HasBootRom())
    {
        cpu_.ResetPreBoot();
    }
    else
    {
        cpu_.Reset();
    }
    instruction_count_ = 0;
}

unsigned System::Step() noexcept
{
    const unsigned cycles = cpu_.Step(bus_);
    bus_.Tick(cycles);
    ++instruction_count_;
    return cycles;
}

void System::RunFrame()
{
    PPU &ppu = bus_.GetPPU();
    ppu.ClearFrameComplete();
    while (!ppu.FrameComplete())
    {
        static_cast<void>(Step());
    }
    ppu.ClearFrameComplete();
}

void System::RunFrames(unsigned count)
{
    for (unsigned frame = 0; frame < count; ++frame)
    {
        RunFrame();
    }
}

std::vector<Byte> System::SaveState() const
{
    SystemState state;
    state.rom = bus_.GetCartridge().Identity();
    state.cpu = cpu_.CaptureState();
    state.bus = bus_.CaptureState();
    state.instruction_count = instruction_count_;
    return SerializeState(state);
}

std::expected<void, std::string> System::LoadState(std::span<const Byte> data)
{
    auto parsed = DeserializeState(data);
    if (!parsed)
    {
        return std::unexpected(parsed.error());
    }
    SystemState &state = *parsed;

    const RomIdentity current = bus_.GetCartridge().Identity();
    if (state.rom.size != current.size || state.rom.hash != current.hash ||
        state.rom.checksum_computed != current.checksum_computed ||
        state.rom.checksum_actual != current.checksum_actual ||
        state.rom.type != current.type || state.rom.title != current.title)
    {
        return std::unexpected("save state ROM does not match loaded cartridge");
    }

    if (state.bus.boot_rom_enabled && !bus_.HasBootRom())
    {
        return std::unexpected("save state requires a boot ROM loaded into the emulator");
    }

    const std::size_t currentRamSize = bus_.GetCartridge().RamSize();
    if (state.bus.cartridge.ram.size() != currentRamSize)
    {
        return std::unexpected(std::format(
            "save state cartridge RAM size {} does not match cartridge RAM size {}",
            state.bus.cartridge.ram.size(), currentRamSize));
    }

    cpu_.RestoreState(state.cpu);
    bus_.RestoreState(state.bus);
    instruction_count_ = static_cast<std::size_t>(state.instruction_count);
    return {};
}
