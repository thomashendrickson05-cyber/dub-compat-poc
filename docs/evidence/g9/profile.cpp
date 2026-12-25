#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <cstdint>
struct alignas(16) Info {size_t size;uintptr_t pc;};
static std::atomic<long> live[1<<24],counted[1<<24];
static void* track(size_t n,uintptr_t pc){
 auto p=(Info*)malloc(sizeof(Info)+n);if(!p)throw std::bad_alloc();
 if(pc>=1<<24)pc=0;
 *p={n,pc};live[pc]+=n;counted[pc]++;return p+1;
}
void* operator new(size_t n){return track(n,(uintptr_t)__builtin_return_address(0));}
void* operator new[](size_t n){return track(n,(uintptr_t)__builtin_return_address(0));}
void operator delete(void* p) noexcept{if(p){auto a=(Info*)p-1;live[a->pc]-=a->size;counted[a->pc]--;free(a);}}
void operator delete[](void* p) noexcept{::operator delete(p);}
void operator delete(void* p,size_t) noexcept{::operator delete(p);}
void operator delete[](void* p,size_t) noexcept{::operator delete(p);}
void dump(){for(int i=0;i<1<<24;i++)if(live[i])fprintf(stderr,"%ld %ld %x\n",live[i].load(),counted[i].load(),i);}
