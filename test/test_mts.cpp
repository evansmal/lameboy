#include "cartridge.hpp"
#include "system.hpp"

#include <cstdlib>
#include <filesystem>
#include <print>
#include <string>
#include <utility>

void ExecuteTestCase(const std::string &test_dir, const std::string &test_name)
{
    const std::string test_filepath = test_dir + "/" + test_name;
    std::println("Loading test case: {}", test_filepath);

    if (!std::filesystem::exists(test_filepath))
    {
        std::println("Test ROM not found, skipping: {}", test_filepath);
        return;
    }

    auto cartridge = Cartridge::Load(test_filepath);
    if (!cartridge)
    {
        std::println("Failed to load test ROM: {}", cartridge.error());
        std::exit(EXIT_FAILURE);
    }

    System system(std::move(*cartridge));
    system.RunFrames(1500);
    std::print("Serial output:\n{}", system.GetBus().SerialOutput());
}

int main()
{
    ExecuteTestCase("./test/mooneye-test-suite", "acceptance/instr/daa.gb");
    return EXIT_SUCCESS;
}
