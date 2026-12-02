#include "engine_core.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <numbers>
#include <vector>
namespace { bool tracking=false; std::size_t allocations=0; }
void* operator new(std::size_t size){if(tracking)++allocations;if(auto* p=std::malloc(size?size:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t size){return ::operator new(size);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
int main(){
 using clock=std::chrono::steady_clock;
 std::cout<<"rate,instances,block_mode,blocks,mean_deadline_pct,p999_deadline_pct,max_deadline_pct,ordinary_cpp_allocations\n";
 for(int rate:{44100,48000,96000})for(int count:{1,4,8,16})for(int mode:{64,256,0}){
  auto engines=std::make_unique<antivals::EngineCore[]>(count);
  for(int k=0;k<count;++k)if(!engines[k].prepare(rate))return 1;
  std::vector<float> input(rate),buffer(std::size_t(count)*1024);
  for(int i=0;i<rate;++i){double p=2*std::numbers::pi*225*i/rate;input[i]=float(.5*std::sin(p)+.15*std::sin(2*p));}
  std::vector<double> ratios;ratios.reserve(rate/16+1);
  std::array<int,5> sizes{32,64,128,512,1024};
  allocations=0;double sum=0;int pos=0;
  while(pos<rate){
   int n=std::min(rate-pos,mode?mode:sizes[ratios.size()%sizes.size()]);
   for(int k=0;k<count;++k)std::copy_n(input.data()+pos,n,buffer.data()+k*1024);
   tracking=true;auto start=clock::now();
   for(int k=0;k<count;++k)engines[k].process(buffer.data()+k*1024,n);
   auto stop=clock::now();tracking=false;
   double pct=100*std::chrono::duration<double>(stop-start).count()*rate/n;ratios.push_back(pct);sum+=pct;
   for(int k=0;k<count;++k)for(int i=0;i<n;++i)if(!std::isfinite(buffer[k*1024+i]))return 2;
   pos+=n;
  }
  std::sort(ratios.begin(),ratios.end());auto q=std::size_t(std::ceil(.999*ratios.size()))-1;
  std::cout<<rate<<','<<count<<','<<(mode?std::to_string(mode):"irregular")<<','<<ratios.size()<<','<<sum/ratios.size()<<','<<ratios[q]<<','<<ratios.back()<<','<<allocations<<'\n';
  if(allocations)return 3;
 }
}
