// One line of Japanese in, one line of phone IDs and accent bits out.
#include "tts.h"
#include "yomi.h"
#include <fstream>
#include <iostream>
#include <vector>
using namespace chibi;
int main() {
    std::ifstream f("work/model.bin",std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(f)),{});
    if (data.size()!=3160960 || !init(data.data()) || !yomi::init([](int off,void *dst,int n){
        std::ifstream y("work/yomi.bin",std::ios::binary);
        return bool(y.seekg(off).read((char *)dst,n));
    })) return 1;
    std::string line;
    while (std::getline(std::cin,line)) {
        yomi::Reading r;
        if (line.size()<512 && yomi::read(line.c_str(),r,false))
            std::cout << r.phones+2;
        std::cout << '\n';
    }
}
