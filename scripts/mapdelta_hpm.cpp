// Standalone bridge: use the runtime's SOMA converter, not a second implementation.
//
//   converter <map.hpm> current|pristine        print the HPL2 tree the game loads
//   converter <map.hpm> editor                  print the pristine tree the editor loads
//   converter <map.hpm> write <edited> <outdir> write an edited "editor" tree back into
//                                               copies of the pristine files; prints the
//                                               name of each file written to outdir
#include "resources/HpmMapAdapter.h"
#include <tinyxml2.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>

using namespace tinyxml2;
typedef std::map<std::string, const XMLElement*> tObjects;

static std::string source(const std::string& path, bool pristine)
{
    if(pristine)
        for(const char* suffix : {".mapdelta-orig", ".redux_bak"})
            if(std::ifstream(path + suffix).good()) return path + suffix;
    return path;
}

// Objects of an editor tree by GUID.
static tObjects objects(const XMLDocument& doc)
{
    tObjects out;
    const XMLElement* contents = doc.RootElement()->FirstChildElement("MapData")->FirstChildElement("MapContents");
    for(const char* category : {"StaticObjects", "Primitives", "Decals", "Entities"}) {
        const XMLElement* list = contents->FirstChildElement(category);
        for(const XMLElement* o = list ? list->FirstChildElement() : NULL; o; o = o->NextSiblingElement())
            if(o->Attribute("GUID")) out[o->Attribute("GUID")] = o;
    }
    return out;
}

static bool bookkeeping(const char* name)
{
    for(const char* skip : {"ID", "GUID", "FileIndex", "MaterialIndex"})
        if(!std::strcmp(name, skip)) return true;
    return false;
}

static XMLElement* variable(XMLElement* block, const char* name)
{
    for(XMLElement* v = block ? block->FirstChildElement("Var") : NULL; v; v = v->NextSiblingElement("Var"))
        if(v->Attribute("Name", name)) return v;
    return NULL;
}

// ApplyHplMapToHpm only updates attributes and variables the original already
// has, because the editor writes many it never changed. A delta names what it
// changed, so make room for the new ones and drop the removed ones here.
static void carryStructure(XMLElement* original, XMLElement* before, const XMLElement* after)
{
    for(const XMLAttribute* a = after->FirstAttribute(); a; a = a->Next())
        if(!bookkeeping(a->Name()) && !before->Attribute(a->Name()) && !original->Attribute(a->Name()))
            original->SetAttribute(a->Name(), a->Value());
    for(const XMLAttribute* a = before->FirstAttribute(); a; a = a->Next())
        if(!bookkeeping(a->Name()) && !after->Attribute(a->Name()))
            original->DeleteAttribute(a->Name());

    XMLElement* oldVars = before->FirstChildElement("UserVariables");
    const XMLElement* newVars = after->FirstChildElement("UserVariables");
    XMLElement* vars = original->FirstChildElement("UserVariables");
    for(const XMLElement* v = newVars ? newVars->FirstChildElement("Var") : NULL; v; v = v->NextSiblingElement("Var")) {
        const char* name = v->Attribute("Name");
        if(!name || variable(vars, name)) continue;
        if(!vars) {
            vars = original->GetDocument()->NewElement("UserVariables");
            original->InsertEndChild(vars);
        }
        vars->InsertEndChild(v->DeepClone(original->GetDocument()));
    }
    for(XMLElement* v = oldVars ? oldVars->FirstChildElement("Var") : NULL; v; v = v->NextSiblingElement("Var")) {
        const char* name = v->Attribute("Name");
        XMLElement* stale = name ? variable(vars, name) : NULL;
        if(stale && !variable(const_cast<XMLElement*>(newVars), name)) vars->DeleteChild(stale);
    }
}

int main(int argc, char** argv)
{
    if(argc < 3) return 2;
    const std::string mode = argv[2];
    const bool write = mode == "write", editor = write || mode == "editor";
    if(argc != (write ? 5 : 3)) return 2;
    const bool pristine = editor || mode == "pristine";

    XMLDocument main, out;
    if(main.LoadFile(source(argv[1], pristine).c_str()) != XML_SUCCESS) return 1;
    std::vector<std::unique_ptr<XMLDocument>> docs;
    std::vector<std::pair<std::string, const XMLDocument*>> tracks;
    std::vector<std::pair<std::string, XMLDocument*>> all; // missing tracks too, empty
    for(const auto& name : hpl::HpmTrackNames()) {
        std::string path = source(std::string(argv[1]) + "_" + name, pristine);
        const bool exists = std::ifstream(path).good();
        if(!exists && !write) continue;
        docs.emplace_back(new XMLDocument);
        all.emplace_back(name, docs.back().get());
        if(!exists) continue;
        if(docs.back()->LoadFile(path.c_str()) != XML_SUCCESS) {
            std::cerr << "Cannot parse track: " << path << '\n'; return 1;
        }
        tracks.emplace_back(name, docs.back().get());
    }

    // What the level editor leaves out of its tree, and so must not write back.
    hpl::cHpmConvertOptions options;
    options.mbIncludeDetailMeshes = options.mbIncludeTerrain = !editor;
    options.mbIncludeDirLight = options.mbIncludeExposureAreas = !editor;
    if(!hpl::ConvertHpmToHplMap(&main, tracks, out, NULL, &options)) return 1;
    if(!write) {
        XMLPrinter printer;
        out.Print(&printer);
        std::cout << printer.CStr();
        return 0;
    }

    XMLDocument edited;
    if(edited.LoadFile(argv[3]) != XML_SUCCESS) { std::cerr << "Cannot parse " << argv[3] << '\n'; return 1; }
    const tObjects before = objects(out), after = objects(edited);
    std::set<std::string> loaded;
    for(const auto& o : before) loaded.insert(o.first);
    std::set<std::string> found;
    for(const auto& track : tracks) {
        int section = 0;
        XMLElement* root = const_cast<XMLElement*>(track.second->RootElement());
        for(XMLElement* s = root ? root->FirstChildElement("Section") : NULL; s; s = s->NextSiblingElement("Section"), ++section) {
            const char* name = s->Attribute("Name");
            int ordinal = 0;
            XMLElement* list = s->FirstChildElement("Objects");
            for(XMLElement* o = list ? list->FirstChildElement() : NULL; o; o = o->NextSiblingElement(), ++ordinal) {
                const std::string key = hpl::HpmObjectKey(track.first, section, name ? name : "", ordinal);
                const auto b = before.find(key), a = after.find(key);
                if(b != before.end() && a != after.end())
                    carryStructure(o, const_cast<XMLElement*>(b->second), a->second);
            }
        }
    }

    hpl::cHpmApplyStats stats;
    if(!hpl::ApplyHplMapToHpm(edited.RootElement(), &main, all, loaded, &stats)) return 1;
    if(stats.mlUnroutable) {
        std::cerr << stats.mlUnroutable << " added object(s) have no map track to go in\n"; return 1;
    }
    const std::string file = std::string(argv[1]).substr(std::string(argv[1]).find_last_of('/') + 1);
    auto save = [&](XMLDocument& doc, const std::string& name) {
        if(doc.SaveFile((std::string(argv[4]) + "/" + name).c_str()) != XML_SUCCESS) return false;
        std::cout << name << '\n';
        return true;
    };
    if(stats.mbMainChanged && !save(main, file)) return 1;
    // Every track with content: carryStructure edits are not in msChangedTracks,
    // so the caller compares content instead of trusting that set alone.
    for(const auto& track : all)
        if(track.second->RootElement() && track.first != "Terrain" && track.first != "DetailMeshes"
           && !save(*track.second, file + "_" + track.first)) return 1;
}
