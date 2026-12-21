#include "tts.h"
#include "yomi.h"
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
using namespace chibi;
static std::vector<int8_t> load(const char *name) {
    std::ifstream f(name, std::ios::binary);
    return {(std::istreambuf_iterator<char>(f)), {}};
}
int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "say full|fast|distill TEXT OUTPUT.pcm\n");
        return 2;
    }
    std::string mode(argv[1]);
    bool student = mode == "distill";
    if ((student && !CHIBI_DISTILL) || (!student && mode != "full" && mode != "fast")) return 2;
#ifdef CHIBI_MAPPED
    auto weights = load("work/tts.raw"), y = load("work/yomi-active.raw");
    if (weights.size()!=4782976 || !init(weights.data()) || !yomi::initMapped(y.data(),y.size())) return 3;
#else
    auto weights = load("work/model.bin");
    if (weights.size()!=3160960 || !init(weights.data()) || !yomi::init([](int off,void *dst,int n){
        std::ifstream f("work/yomi.bin", std::ios::binary);
        return bool(f.seekg(off).read((char *)dst,n));
    })) return 3;
#endif
    yomi::Reading r;
    if (!yomi::read(argv[2],r,student)) return 4;
    auto audio = speak(r.phones,mode!="full",student);
    if (!audio.samples) return 5;
    std::ofstream out(argv[3],std::ios::binary);
    out.write((char *)audio.pcm,2*audio.samples);
    out.close();
    double length=double(audio.samples)/Rate, seconds=(r.us+audio.elapsed)/1e6;
    printf("%s %s %.3fs in %.3fs (host RTF %.4f)\n",CHIBI_VOICE,argv[1],length,seconds,seconds/length);
    return out ? 0 : 6;
}
