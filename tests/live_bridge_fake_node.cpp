#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

int main()
{
    std::string command;
    if (!std::getline(std::cin, command)) return 3;

    std::string mode;
#if defined(_MSC_VER)
    char *modeValue = nullptr;
    size_t modeValueSize = 0;
    if (_dupenv_s(
            &modeValue,
            &modeValueSize,
            "JULE_FAKE_NODE_MODE") == 0 &&
        modeValue) {
        mode = modeValue;
        std::free(modeValue);
    }
#else
    const char *modeValue = std::getenv("JULE_FAKE_NODE_MODE");
    if (modeValue) mode = modeValue;
#endif
    if (mode == "retry") {
        std::cout
            << "{\"type\":\"live-retry\",\"payload\":{\"message\":\"temporary outage\",\"attempt\":1,\"retryInMs\":3000}}"
            << std::endl;
        std::getline(std::cin, command);
        return 0;
    }

    std::string counterPath;
#if defined(_MSC_VER)
    char *environmentValue = nullptr;
    size_t environmentValueSize = 0;
    if (_dupenv_s(
            &environmentValue,
            &environmentValueSize,
            "JULE_FAKE_NODE_COUNTER") != 0 ||
        !environmentValue) {
        return 4;
    }
    counterPath = environmentValue;
    std::free(environmentValue);
#else
    const char *environmentValue = std::getenv("JULE_FAKE_NODE_COUNTER");
    if (!environmentValue || *environmentValue == '\0') return 4;
    counterPath = environmentValue;
#endif

    int count = 0;
    std::ifstream input(counterPath);
    input >> count;
    input.close();

    std::ofstream output(counterPath, std::ios::trunc);
    if (!output) return 5;
    output << count + 1;
    return 17;
}
