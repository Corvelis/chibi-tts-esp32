#define CHIBI_PITCH_PREP
#include "tts.cpp"
#include <iostream>
#include <fstream>
#include <vector>
#include <cassert>
using namespace chibi;
int main(int argc,char **argv){
 std::ifstream f(argv[1],std::ios::binary);
 std::vector<char>w((std::istreambuf_iterator<char>(f)),{});
 if(w.size()!=3160960 || !init(w.data()))return 1;
 std::ifstream in(argv[2],std::ios::binary);
 std::ofstream out(argv[3],std::ios::binary);
 auto read=[&](int &x){in.read((char*)&x,4);};
 auto readf=[&](){_Float16 x;in.read((char*)&x,2);return float(x);};
 while(in.peek()!=EOF){
  int n,id[96],count[96],m[96],frames;int64_t stamp;
  float pitch[480],gain[480];int at=0;
  read(n);assert(n>0 && n<=96);
  for(int i=0;i<n;i++){
   read(id[i]);read(count[i]);
   for(int j=0;j<192;j++)s->enc[i*192+j]=readf();
   for(int t=0;t<std::min(count[i],id[i]<8?4:7);t++,at++){pitch[at]=readf();gain[at]=readf();in.ignore(266);}
  }
  assert(in.good());decode(n,id,count,m,frames,stamp);assert(frames==at);
  at=0;
  float row[222];
  for(int i=0;i<n;i++){
   int k=count[i];memcpy(row,s->enc+i*192,192*sizeof(float));
   float *x=row+192;
   for(int j=0;j<7;j++){
    int ix=at+std::min(j,m[i]-1);
    x[j]=k?(s->pitch[ix]-320)*.0125f:0;
    x[16+j]=k?12*log2f(pitch[ix]/s->pitch[ix]):0;
    x[23+j]=j<m[i]?(id[i]<8?.08f:id[i]<=12||id[i]==35?1.f:.55f):0;
   }
   x[7]=log1pf(k)-2;x[8]=m[i]*.25f;x[9]=id[i]<8;x[10]=id[i]>=8&&id[i]<=12;
   x[11]=id[i]==35;x[12]=id[i]==1;x[13]=id[i]==2;x[14]=std::min(i,12)*.125f;x[15]=std::min(n-i-1,12)*.125f;
   out.write((char*)row,sizeof row);at+=m[i];
  }
  memset(row,0,sizeof row);
  for(int i=0;i<8;i++)out.write((char*)row,sizeof row);
 }
}
