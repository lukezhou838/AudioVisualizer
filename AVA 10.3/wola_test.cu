#include <iostream>
#include <vector>
#include <cmath>
#include ""src/SpectralProcessor.h""
#include <cuda_runtime.h>
using namespace avrt;
int main() {
    SpectralProcessor sp;
    sp.initialize(4096, 1024, 48000, WindowFunction::Hann);
    sp.setLimiterMode(0);
    std::vector<float> in(100000);
    std::vector<float> outL(100000), outR(100000);
    for(int i=0; i<100000; ++i) in[i] = 0.707f * cosf(2.0f * 3.14159265f * 1000.0f * i / 48000.0f);
    int writeHead = 0;
    for(int i=0; i<100000-1024; i+=1024) {
        sp.pushSamples(&in[i], &in[i], 1024);
        if(sp.isFrameReady()) {
            SpectralFrame frame = sp.getFrame();
            sp.setProcessedFrame(frame);
        }
        int avail = sp.popSamples(&outL[writeHead], &outR[writeHead], 1024);
        writeHead += avail;
    }
    float peak = 0;
    for(int i=16384; i<40000; ++i) if(std::abs(outL[i])>peak) peak=std::abs(outL[i]);
    std::cout << "Peak out: " << peak << " Ratio: " << peak/0.707f << std::endl;
}
