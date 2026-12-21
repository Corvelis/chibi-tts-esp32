#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <cstdio>
#include <sys/statvfs.h>
#define CHIBI_TEACHER
#define FULL_TEACHER
#include "tts.h"
namespace chibi {int teacherCounts[MaxTokens];}
#include "tts.cpp"
using namespace chibi;
int main(int argc,char** argv){
 std::ifstream f(argv[1],std::ios::binary);
 std::vector<char>w((std::istreambuf_iterator<char>(f)),{});
 if(w.size()!=3160960||!chibi::init(w.data()))return 1;
 std::ofstream out(argv[2],std::ios::binary);
 auto put=[&](int x){out.write((const char*)&x,4);};
 auto half=[&](float *src,int count){_Float16 buf[192];for(int i=0;i<count;i++)buf[i]=src[i];out.write((const char*)buf,2*count);};
 std::string x;int done=0,skipped=0;
 while(std::cin>>x){
  struct statvfs v{};if(statvfs(".",&v)||v.f_bavail*v.f_frsize<(10ull<<30))return 75;
  auto r=speak(("S "+x).c_str(),false,false);
  if(!r.samples){skipped++;continue;}
  int n=x.size()/2;put(n);
  int k=0;
  for(int i=0;i<n;i++){
   int id=(hex(x[i*2])*16+hex(x[i*2+1]))/4;
   int len=teacherCounts[i];put(id);put(len);half(s->enc+i*C,C);
   int m=std::min(len,id<8?4:7);
   for(int j=0;j<m;j++){
    int t=k+(m==1?0:(j*(len-1)+(m-1)/2)/(m-1));
    half(s->pitch+t,1);half(s->h+t*98,98);half(s->g+t*36,36);
   }
   k+=len;
  }
  if(!out||k*256!=r.samples)return 2;
  if(++done%100==0)std::cerr<<done<<" "<<skipped<<"\n";
 }
 std::cerr<<"done "<<done<<" "<<skipped<<"\n";
}
