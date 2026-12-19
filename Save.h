#pragma once
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace gbemu {
// Close and check the new file before replacing the last good save.
template <class Writer>
void replaceSave(const std::string &path, Writer write) {
    const auto temporary = path + ".tmp";
    std::ofstream out(temporary, std::ios::binary);
    write(out);
    out.close();
    if (!out) throw std::runtime_error("Cannot write save: " + temporary);
    std::filesystem::rename(temporary, path);
}

} // namespace gbemu
