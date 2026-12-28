/* GPL-2.0. Read only the host's checkpoint store, never a package-supplied save. */
#include "../quake/store_read.hpp"
extern "C" int UIQ_Checkpoint(const char *home, const char *slot, int mode, q1_party_t *out) {
    try {
        Header header{};
        readFile(location(home,slot,mode),mode,header);
        if (!out || header.party.transition) return 0;
        *out=header.party;
        return 1;
    } catch (const std::exception &) { return 0; }
}
extern "C" int UIQ_Slots(const char *home, int mode, char slots[][33], int capacity) {
    try {
        int count=0;
        auto dir=location(home,"continue",mode).parent_path();
        std::vector<std::string> names;
        for (auto &item:fs::directory_iterator(dir)) {
            if (item.is_symlink() || !item.is_regular_file()) continue;
            auto leaf=item.path().filename().string();
            if (leaf.size()<=9 || leaf.compare(0,5,"save_") || leaf.compare(leaf.size()-4,4,".qsv")) continue;
            auto name=leaf.substr(5,leaf.size()-9);
            if (name!="relay" && slug(name.c_str(),33) && names.size()<4096) names.push_back(name);
        }
        std::sort(names.begin(),names.end());
        for (auto &s:names) {
            if (count>=capacity) break;
            std::memcpy(slots[count++],s.c_str(),s.size()+1);
        }
        return count;
    } catch (const std::exception &) { return 0; }
}
