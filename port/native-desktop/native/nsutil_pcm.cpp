#include "pcm.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace {
template <typename T> T clip_truncate(double x, double lo, double hi) {
    if (std::isnan(x)) x = 0.0;
    if (x <= lo) return static_cast<T>(lo);
    if (x >= hi) return static_cast<T>(hi);
    return static_cast<T>(std::trunc(x));
}
int validate(const void *out, const void *in, size_t n) {
    return n == 0 || (out && in) ? 0 : -1;
}
int32_t read_s24(const uint8_t *p) {
    const uint32_t bits = (uint32_t(p[0]) << 8) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 24);
    int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}
void write_s24(uint8_t *p, int32_t value) {
    const uint32_t bits = static_cast<uint32_t>(value);
    p[0] = uint8_t(bits >> 8); p[1] = uint8_t(bits >> 16); p[2] = uint8_t(bits >> 24);
}
template <typename T> T load(const uint8_t *p) { T v; std::memcpy(&v, p, sizeof(v)); return v; }
}

extern "C" {
int nsutil_pcm_FloatToInt_Interleaved_Gain(void *pcm, const float *input, int bps, size_t n, float gain) {
    if (validate(pcm, input, n)) return -1;
    auto *dst = static_cast<uint8_t *>(pcm);
    const double g = static_cast<double>(gain);
    switch (bps) {
    case 8:
        for (size_t i=0;i<n;++i) dst[i]=clip_truncate<uint8_t>(double(input[i])*g*128.0+128.0,0,255);
        return 0;
    case 16:
        for (size_t i=0;i<n;++i) { int16_t v=clip_truncate<int16_t>(double(input[i])*g*32768.0,-32768,32767); std::memcpy(dst+i*2,&v,2); }
        return 0;
    case 24:
        for (size_t i=0;i<n;++i) write_s24(dst+i*3,clip_truncate<int32_t>(double(input[i])*g*2147483648.0,-2147483648.0,2147483647.0));
        return 0;
    case 32:
        for (size_t i=0;i<n;++i) { int32_t v=clip_truncate<int32_t>(double(input[i])*g*2147483648.0,-2147483648.0,2147483647.0); std::memcpy(dst+i*4,&v,4); }
        return 0;
    default: return 0;
    }
}
int nsutil_pcm_FloatToInt_Interleaved(void *pcm,const float *input,int bps,size_t n) {
    return nsutil_pcm_FloatToInt_Interleaved_Gain(pcm,input,bps,n,1.0f);
}
int nsutil_pcm_IntToFloat_Interleaved(float *out,const void *pcm,int bps,size_t n) {
    if (validate(out,pcm,n)) return -1;
    const auto *src=static_cast<const uint8_t *>(pcm);
    switch (bps) {
    case 8: for(size_t i=0;i<n;++i) out[i]=float(int(src[i])-128)*(1.0f/256.0f); return 0;
    case 16: for(size_t i=0;i<n;++i) out[i]=float(load<int16_t>(src+i*2))*(1.0f/32768.0f); return 0;
    case 24: for(size_t i=0;i<n;++i) out[i]=float(read_s24(src+i*3))*(1.0f/2147483648.0f); return 0;
    case 32: for(size_t i=0;i<n;++i) out[i]=float(load<int32_t>(src+i*4))*(1.0f/2147483648.0f); return 0;
    default: return 0;
    }
}
int nsutil_pcm_IntToFloat_Interleaved_Gain(float *out,const void *pcm,int bps,size_t n,float gain) {
    if (validate(out,pcm,n)) return -1;
    const auto *src=static_cast<const uint8_t *>(pcm);
    switch (bps) {
    case 8: for(size_t i=0;i<n;++i) out[i]=float(int(src[i])-128)*(gain/256.0f); return 0;
    case 16: for(size_t i=0;i<n;++i) out[i]=float(load<int16_t>(src+i*2))*(gain/32768.0f); return 0;
    case 24: for(size_t i=0;i<n;++i) out[i]=float(read_s24(src+i*3))*(gain/2147483648.0f); return 0;
    case 32: for(size_t i=0;i<n;++i) out[i]=float(load<int32_t>(src+i*4))*(gain/2147483648.0f); return 0;
    default: return 0;
    }
}
int nsutil_pcm_S8ToS16_Interleaved(int16_t *out,const int8_t *pcm,size_t n) {
    if (n==0) return 0; if (!out || !pcm) return -1;
    for(size_t i=0;i<n;++i) out[i]=int16_t(int16_t(pcm[i])*256);
    return 0;
}
int nsutil_pcm_U8ToS16_Interleaved(int16_t *out,const uint8_t *pcm,size_t n) {
    if (n==0) return 0; if (!out || !pcm) return -1;
    for(size_t i=0;i<n;++i) out[i]=int16_t((int(pcm[i])-128)*256);
    return 0;
}
}
