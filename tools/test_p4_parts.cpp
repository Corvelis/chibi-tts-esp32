// Host test for mapping reads across all three physical regions.
#include "../boards/corep4x/main/yomi_parts.h"
#include <cassert>
#include <fstream>
#include <vector>
#include <algorithm>
using namespace yomi_store;
int main() {
    std::ifstream f("work/yomi.bin", std::ios::binary);
    std::vector<uint8_t> expected((std::istreambuf_iterator<char>(f)), {});
    assert(expected.size()==6822264);
    std::vector<uint8_t> image(0x1000000,0xff), out(expected.size());
    std::copy_n(expected.data(),0x200000,image.data()+0x830000);
    std::copy_n(expected.data()+0x200000,0x300000,image.data()+0x520000);
    std::copy(expected.begin()+0x500000,expected.end(),image.begin()+0xe30000);
    auto reader=[&](Part p,uint32_t off,void *dst,uint32_t n){
        assert(n+off<=p.capacity);
        memcpy(dst,image.data()+p.address+off,n);
        return true;
    };
    assert(yomi_store::read(0,out.data(),out.size(),reader) && out==expected);
    for(int off:{0x1ffffe,0x4ffffe}){
        assert(yomi_store::read(off,out.data(),5,reader));
        assert(!memcmp(out.data(),expected.data()+off,5));
    }
    assert(!yomi_store::read(-1,out.data(),1,reader));
    assert(!yomi_store::read(0x6d0000,out.data(),1,reader));
    assert(!yomi_store::read(0,nullptr,1,reader));
}
