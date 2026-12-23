#include "cartridge.hpp"
#include "system.hpp"
#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace
{

constexpr std::size_t kMinRomSize = 0x150;
constexpr std::size_t kMaxInstructions = 10000;

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    if (data == nullptr || size < kMinRomSize)
    {
        return 0;
    }

    std::vector<Byte> rom{data, data + size};
    auto cartridge = Cartridge::FromBytes(std::move(rom));
    if (!cartridge)
    {
        return 0;
    }

    System system(std::move(*cartridge));
    for (std::size_t i = 0; i < kMaxInstructions; ++i)
    {
        static_cast<void>(system.Step());
    }
    return 0;
}
