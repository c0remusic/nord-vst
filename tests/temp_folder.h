#pragma once

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

// A folder of this run's own under the system temp folder, so that two runs of one test at the
// same time do not share it. Not created here; removed with all it holds at the end of the scope.
class TempFolder {
public:
    explicit TempFolder(const std::string& name) {
        std::random_device random;
        path = std::filesystem::temp_directory_path()
               / (name + "_" + std::to_string(random()) + "_" + std::to_string(random()));
    }
    ~TempFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;

    std::filesystem::path path;
};
