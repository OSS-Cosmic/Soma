// Standalone bridge: use the runtime's SOMA converter, not a second implementation.
#include "resources/HpmMapAdapter.h"
#include <tinyxml2.h>
#include <fstream>
#include <iostream>
#include <memory>

static std::string source(const std::string& path, bool pristine)
{
    if(pristine)
        for(const char* suffix : {".mapdelta-orig", ".redux_bak"})
            if(std::ifstream(path + suffix).good()) return path + suffix;
    return path;
}

int main(int argc, char** argv)
{
    if(argc != 3) return 2;
    bool pristine = std::string(argv[2]) == "pristine";
    tinyxml2::XMLDocument main, out;
    if(main.LoadFile(source(argv[1], pristine).c_str()) != tinyxml2::XML_SUCCESS) return 1;
    std::vector<std::unique_ptr<tinyxml2::XMLDocument>> docs;
    std::vector<std::pair<std::string, const tinyxml2::XMLDocument*>> tracks;
    for(const auto& name : hpl::HpmTrackNames()) {
        std::string path = source(std::string(argv[1]) + "_" + name, pristine);
        if(!std::ifstream(path).good()) continue;
        docs.emplace_back(new tinyxml2::XMLDocument);
        if(docs.back()->LoadFile(path.c_str()) != tinyxml2::XML_SUCCESS) {
            std::cerr << "Cannot parse track: " << path << '\n'; return 1;
        }
        tracks.emplace_back(name, docs.back().get());
    }
    if(!hpl::ConvertHpmToHplMap(&main, tracks, out)) return 1;
    tinyxml2::XMLPrinter printer;
    out.Print(&printer);
    std::cout << printer.CStr();
}
