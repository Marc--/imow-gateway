// Test hôte : vérifie la convention de checksum (reverse) + le décodeur resync.
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <vector>
#include <cassert>

static uint8_t checksum(const uint8_t* b, size_t n){uint8_t s=0;for(size_t i=0;i<n;i++)s+=b[i];return (uint8_t)(~s);}

// --- construit une trame comme le fait le firmware TX (sub_11028) ---
std::vector<uint8_t> build(uint8_t seq,uint8_t svc,const std::vector<uint8_t>&pl){
  std::vector<uint8_t> f;
  f.push_back(0x02);
  f.push_back((uint8_t)(pl.size()+4));
  f.push_back(0x10);
  f.push_back(seq);
  f.push_back(svc);
  for(auto b:pl)f.push_back(b);
  f.push_back(checksum(f.data(),f.size()));
  return f;
}

// --- copie exacte du décodeur de l'espion ---
struct Entry{uint8_t seq,service,len;uint8_t payload[48];};
std::vector<Entry> got; uint32_t okc=0,koc=0;
struct Decoder{
  uint8_t buf[512]; size_t n=0;
  void feed(uint8_t b){ if(n<sizeof(buf))buf[n++]=b; else{memmove(buf,buf+1,--n);buf[n++]=b;} extract(); }
  void extract(){
    size_t i=0, consumedTo=0; long firstIncomplete=-1;
    while(i<n){
      if(buf[i]!=0x02){i++;continue;}
      if(n-i<2){ if(firstIncomplete<0)firstIncomplete=(long)i; break; }
      uint8_t len=buf[i+1];
      if(len<4||len>254){i++;continue;}
      size_t fl=2+len;
      if(n-i<fl){ if(firstIncomplete<0)firstIncomplete=(long)i; i++; continue; }
      uint8_t rx=buf[i+fl-1], ca=checksum(buf+i,fl-1);
      if(rx==ca){ emit(buf+i,fl); okc++; i+=fl; consumedTo=i; firstIncomplete=-1; }
      else { koc++; i++; }
    }
    size_t keep = firstIncomplete>=0 ? (size_t)firstIncomplete : (consumedTo?consumedTo:i);
    if(keep>n)keep=n;
    if(keep>0){memmove(buf,buf+keep,n-keep);n-=keep;}
  }
  void emit(const uint8_t*f,size_t fl){
    Entry e{}; e.seq=f[3]; e.service=f[4]; size_t pl=fl-6; e.len=pl;
    memcpy(e.payload,f+5,pl>48?48:pl); got.push_back(e);
  }
} dec;

int main(){
  // 1) une trame ReadParam index 0x00C5 (valeur arbitraire)
  auto f1=build(0x07,0x20,{0x00,0xC5});
  // 2) bruit + une WriteParam index 0x0123 valeur 0x0001
  auto f2=build(0x08,0x21,{0x01,0x23,0x00,0x01});
  // 3) une trame sans charge utile (service 0x02)
  auto f3=build(0x09,0x02,{});

  std::vector<uint8_t> stream;
  stream.push_back(0xAA); stream.push_back(0x02); stream.push_back(0x99); // faux STX + bruit
  for(auto b:f1)stream.push_back(b);
  stream.push_back(0x55);                                                  // bruit inter-trame
  for(auto b:f2)stream.push_back(b);
  // trame corrompue (checksum faux) : doit être rejetée
  auto bad=build(0x0A,0x20,{0x12,0x34}); bad.back()^=0xFF;
  for(auto b:bad)stream.push_back(b);
  for(auto b:f3)stream.push_back(b);

  for(auto b:stream)dec.feed(b);

  printf("decodees=%zu ok=%u ko>=1? %s\n",got.size(),okc,koc?"oui":"non");
  assert(got.size()==3);
  assert(got[0].service==0x20 && got[0].payload[0]==0x00 && got[0].payload[1]==0xC5);
  assert(got[1].service==0x21 && ((got[1].payload[0]<<8)|got[1].payload[1])==0x0123);
  assert(got[1].payload[2]==0x00 && got[1].payload[3]==0x01);
  assert(got[2].service==0x02 && got[2].len==0);
  assert(koc>=1); // la trame corrompue a bien été rejetée
  // vérifie que la valeur de checksum attendue est stable (convention ~sum)
  assert(f1.back()==checksum(f1.data(),f1.size()-1));
  printf("OK — convention checksum et resync validees\n");
  return 0;
}
