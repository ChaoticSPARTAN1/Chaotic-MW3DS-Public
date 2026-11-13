#include "visual_rng.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>
int main() {
 srand(2718); int expected[64]; for(auto& v:expected) v=rand();
 srand(2718); VisualRng weather; for(int v:expected) { for(int n=0;n<317;++n) weather.next(); assert(rand()==v); }
 VisualRng a,b; for(int n=0;n<1000;++n) assert(a.next()==b.next());
 puts("PASS: weather RNG does not consume gameplay random numbers");
}
