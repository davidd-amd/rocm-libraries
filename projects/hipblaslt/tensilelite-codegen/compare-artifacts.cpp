// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "artifact-comparison.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {

namespace codegen = tensilelite::codegen;
namespace fs = std::filesystem;

std::string read_artifact(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if(!file)
        throw std::runtime_error("Cannot open artifact: " + path.string());
    std::string bytes;
    std::array<char, 4096> buffer;
    while(file.read(buffer.data(), buffer.size()))
        bytes.append(buffer.data(), buffer.size());
    if(file.bad() || !file.eof())
        throw std::runtime_error("Cannot read artifact: " + path.string());
    bytes.append(buffer.data(), static_cast<std::size_t>(file.gcount()));
    return bytes;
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

void print_byte(std::optional<unsigned char> byte)
{
    if(byte)
        std::cerr << "0x" << std::hex << std::setfill('0') << std::setw(2) << unsigned(*byte)
                  << std::dec;
    else
        std::cerr << "EOF";
}

void print_difference(const codegen::artifact_difference& diff)
{
    using kind = codegen::artifact_difference_kind;
    if(diff.kind == kind::missing)
        std::cerr << "missing artifact " << std::quoted(diff.name);
    else if(diff.kind == kind::added)
        std::cerr << "added artifact " << std::quoted(diff.name);
    else
    {
        std::cerr << "changed artifact " << std::quoted(diff.name) << " at byte " << diff.offset
                  << ": expected ";
        print_byte(diff.expected_byte);
        std::cerr << ", actual ";
        print_byte(diff.actual_byte);
    }
    std::cerr << '\n';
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
            print_difference(*difference);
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
