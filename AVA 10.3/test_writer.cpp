#include "WavWriter.h"
#include <vector>
#include <cmath>
#include <iostream>
int main() {
    avrt::WavWriter writer;
    writer.open("test_out.wav", 48000, 2);
    int numFrames = 48000;
    std::vector<float> data(numFrames * 2);
    for (int i=0; i<numFrames; ++i) {
        float val = 0.7071f * std::sin(2.0f * 3.1415926535f * 1000.0f * i / 48000.0f);
        data[i*2] = val;
        data[i*2+1] = val;
    }
    writer.write(data.data(), numFrames);
    writer.close();
    std::cout << "Done\n";
    return 0;
}
