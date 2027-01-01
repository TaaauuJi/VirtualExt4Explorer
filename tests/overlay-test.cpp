#include "aow/overlay_store.h"
#include <filesystem>
#include <cassert>
#include <iostream>
int main() {
    OverlayStore store;
    std::string err;
    auto root = std::filesystem::absolute(L"build/overlay-test");
    std::filesystem::create_directories(root);
    assert(store.load(root.wstring(),err));
    uint64_t ino;
    assert(store.allocateInode(ino));
    OverlayMeta meta; meta.mode=0100644;
    assert(store.createEmpty(ino,meta));
    assert(store.replaceData(ino,[](FILE* f){return fwrite("old",1,3,f)==3;}));
    assert(!store.replaceData(ino,[](FILE* f){fwrite("broken",1,6,f);return false;}));
    char data[16]={}; size_t got=0;
    assert(store.readFile(ino,0,data,16,got) && got==3 && !memcmp(data,"old",3));
    assert(store.replaceData(ino,[](FILE* f){return fwrite("ok",1,2,f)==2;}));
    assert(store.readFile(ino,0,data,16,got) && got==2 && !memcmp(data,"ok",2));
    std::cout<<"Overlay replacement and rollback passed\n";
}
