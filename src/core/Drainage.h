#pragma once
#include "TerrainOps.h"

namespace wb::terrain {
struct Drainage {
    Grid filled, flow;
    std::vector<int> down,order;
};
// Parent indices precede their upstream contributors in order, including flats.
// A preserved cell is a local outlet, never raised to the surrounding rim.
bool route(const Grid &height,int w,int h,const Grid *preserve,const Grid *rain,const Grid *sources,
           float sourceFlow,const std::atomic_bool &stop,Drainage &result);
}
