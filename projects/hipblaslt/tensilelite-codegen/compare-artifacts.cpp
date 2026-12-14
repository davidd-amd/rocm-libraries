// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "artifact-comparison.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

namespace codegen = tensilelite::codegen;
namespace fs = std::filesystem;

std::string read_artifact(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if(!file)
        throw std::runtime_error("Cannot open artifact: " + path.string());
    auto bytes = codegen::read_artifact_bytes(file);
    if(!bytes)
        throw std::runtime_error("Cannot read artifact: " + path.string());
    return std::move(*bytes);
}

codegen::artifact_set read_directory(const fs::path& root)
{
    if(!fs::is_directory(fs::symlink_status(root)))
        throw std::runtime_error("Artifact root is not a directory: " + root.string());
    codegen::artifact_set artifacts;
    for(const auto& entry : fs::recursive_directory_iterator(root))
    {
        const auto status = entry.symlink_status();
        if(fs::is_directory(status))
            continue;
        if(!fs::is_regular_file(status))
            throw std::runtime_error("Artifact is not a regular file: " + entry.path().string());
        artifacts.emplace(entry.path().lexically_relative(root).generic_string(),
                          read_artifact(entry.path()));
    }
    return artifacts;
}

}

int main(int argc, char** argv)
{
    if(argc != 3)
    {
        std::cerr << "Usage: compare-artifacts EXPECTED_DIRECTORY ACTUAL_DIRECTORY\n";
        return 2;
    }
    try
    {
        const auto expected = read_directory(argv[1]);
        const auto actual = read_directory(argv[2]);
        if(const auto difference = codegen::first_artifact_difference(expected, actual))
        {
            std::cerr << codegen::format_artifact_difference(*difference);
            return 1;
        }
        return 0;
    }
    catch(const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
