// Outil de test : analyse tous les PDF d'un dossier et résume leur structure.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/pdf.h"

int wmain(int argc, wchar_t** argv) {
    if (argc < 2)
        return 2;
    int total = 0, failed = 0;
    for (auto& entry : std::filesystem::recursive_directory_iterator(argv[1])) {
        if (entry.path().extension() != L".pdf" && entry.path().extension() != L".PDF")
            continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        encre::pdf::File file;
        std::string err;
        ++total;
        bool ok = file.Load(ss.str(), &err);
        if (!ok)
            ++failed;
        auto name = entry.path().filename().u8string();
        std::printf("%s pages=%zu enc=%d xs=%d rep=%d size=%d %s | %.60s\n", ok ? "OK  " : "FAIL", file.pages.size(),
                    file.encrypted, file.xrefStream, file.repaired, file.size, err.c_str(),
                    reinterpret_cast<const char*>(name.c_str()));
    }
    std::printf("total=%d failed=%d\n", total, failed);
    return 0;
}
