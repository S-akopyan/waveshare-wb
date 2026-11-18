#pragma once
#include <stdint.h>
namespace Honeycomb {
inline uint32_t expand565(uint16_t rgb){return (rgb|(uint32_t(rgb)<<16))&0x07E0F81F;}
inline uint32_t mixPacked565(uint32_t a,uint32_t b,unsigned weight){return ((a*(32-weight)+b*weight)>>5)&0x07E0F81F;}
inline uint16_t compact565(uint32_t value){return uint16_t(value|(value>>16));}
}
