// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/beat_grid.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace aw;
void expect(double a,double b) {
    if (std::abs(a-b)>1e-8) throw std::runtime_error("beat grid mismatch");
}
int main() {
    try {
        expect(quantizedLaunchTime(.11,120,Quantization::off),.11);
        expect(quantizedLaunchTime(.11,120,Quantization::sixteenth),.125);
        expect(quantizedLaunchTime(.13,120,Quantization::eighth),.25);
        expect(quantizedLaunchTime(.26,120,Quantization::quarter),.5);
        expect(quantizedLaunchTime(.51,120,Quantization::bar),2);
        expect(quantizedLaunchTime(.5,120,Quantization::quarter),.5);
        expect(quantizedLaunchTime(0,120,Quantization::bar),0);
        expect(quantizedLaunchTime(.8,60,Quantization::quarter),1);
        expect(quantizedLaunchTime(1.001,180,Quantization::quarter),4.0/3);
        bool rejected=false;
        try { quantizedLaunchTime(.3,0,Quantization::quarter); } catch(const std::invalid_argument&) { rejected=true; }
        if (!rejected) return 1;
        std::cout<<"Beat grid tests passed\n"; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
