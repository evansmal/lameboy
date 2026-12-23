#include <cartridge.hpp>
#include <system.hpp>

#include <filesystem>
#include <iostream>
#include <string>

void ExecuteTestCase(const std::string &test_dir, const std::string &test_name)
{
    const std::string test_filepath = test_dir + "/" + test_name;
    std::cout << "Loading test case: " << test_filepath << std::endl;

    if (!std::filesystem::exists(test_filepath))
    {
        std::cout << "Test ROM not found, skipping: " << test_filepath << std::endl;
        return;
    }

    System system(Cartridge::Load(test_filepath));
    system.RunFrames(1000);
    std::cout << "Serial output:\n" << system.GetBus().SerialOutput() << std::endl;
}

int main()
{
    ExecuteTestCase("./test/mooneye-test-suite", "acceptance/instr/daa.gb");
    return EXIT_SUCCESS;
}
